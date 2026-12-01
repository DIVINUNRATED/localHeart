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
} // namespace lh
