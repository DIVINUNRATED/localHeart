#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "Session.h"

namespace lh
{
/** Lit un fichier .mid et le convertit en notes (en temps). Toutes les pistes sont fusionnées. */
inline bool importMidiFile (const juce::File& file, MidiItem& out, juce::String& error)
{
    juce::FileInputStream in (file);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in))
    {
        error = "Fichier MIDI illisible";
        return false;
    }

    const int tpq = mf.getTimeFormat();
    if (tpq <= 0)
    {
        error = "Format MIDI non pris en charge (SMPTE)";
        return false;
    }

    out = MidiItem();
    out.id = "midi-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()).substring (0, 10);
    out.name = file.getFileNameWithoutExtension();

    double maxEnd = 0.0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*mf.getTrack (t));
        seq.updateMatchedPairs();
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            auto* ev = seq.getEventPointer (i);
            if (! ev->message.isNoteOn()) continue;
            const double on = ev->message.getTimeStamp();
            const double off = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() : on + tpq / 4.0;
            Note n;
            n.pitch = ev->message.getNoteNumber();
            n.vel = juce::jlimit (1, 127, (int) ev->message.getVelocity());
            n.start = on / tpq;
            n.len = juce::jmax (1.0 / 64.0, (off - on) / tpq);
            out.notes.push_back (n);
            maxEnd = juce::jmax (maxEnd, n.start + n.len);
            if (out.notes.size() >= 5000) break;
        }
    }

    if (out.notes.empty())
    {
        error = "Aucune note dans ce fichier";
        return false;
    }

    std::sort (out.notes.begin(), out.notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
    out.beats = juce::jlimit (4.0, 128.0, std::ceil (maxEnd / 4.0 - 1.0e-6) * 4.0);
    return true;
}

/** Écrit des pistes dans un .mid (une piste MIDI par piste localHeart, à son nom), pour les glisser dans FL. */
inline bool exportMidiFile (const juce::File& file, const std::vector<Track>& tracks)
{
    const int tpq = 960;
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (tpq);
    for (auto& t : tracks)
    {
        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, t.id), 0.0);
        for (auto& [id, n] : t.notes)
        {
            if (n.start >= t.loopBeats) continue;
            const int pitch = juce::jlimit (0, 127, n.pitch + (int) std::round (t.chPitch));
            const int count = n.rep + 1;
            const double step = juce::jmin (n.len, t.loopBeats - n.start) / count;
            for (int i = 0; i < count; ++i)
            {
                const double on = n.start + i * step, off = on + (count > 1 ? step * 0.85 : step);
                seq.addEvent (juce::MidiMessage::noteOn (1, pitch, (juce::uint8) n.vel), std::round (on * tpq));
                seq.addEvent (juce::MidiMessage::noteOff (1, pitch), juce::jmax (std::round (on * tpq) + 1.0, std::round (off * tpq)));
            }
        }
        seq.sort();
        seq.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax (seq.getEndTime(), t.loopBeats * tpq));
        mf.addTrack (seq);
    }
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out, 1);
}
} // namespace lh
