#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lh
{
// Contrôle « Release » d'une note (vélocité de relâchement) -> durée du relâchement des sons intégrés.
// 50 % = normal, 100 % = 8x plus long, 0 % = 8x plus court.
// 0 et 1 pile = note-off sans information (clavier, arrêt de lecture) : relâchement normal.
inline float releaseScale (float offVelocity)
{
    if (offVelocity <= 0.0f || offVelocity >= 1.0f) return 1.0f;
    return std::exp2 ((offVelocity - 64.0f / 127.0f) * 6.0f);
}

struct SeqNote
{
    int pitch;
    double start, len;
    int vel;
    float pan = 0.0f, rel = 0.5f, fine = 0.0f;
    double skip = 0.0;          // temps déjà écoulés dans la note à son départ (clip audio coupé à gauche)
};

// Départ au milieu d'un son (LH Sampler seulement) : 4 contrôleurs libres juste avant la note, en 1/8 ms
constexpr int skipController = 102;

// Copie figée des notes d'une piste, lue par le thread audio.
struct NoteSnapshot
{
    std::vector<SeqNote> notes;
    double loopBeats = 16.0;
    bool sampler = false;       // piste jouée par le LH Sampler : un son long se lance aussi en son milieu
};

// Transforme les notes partagées en MIDI, en boucle, calé sur la position (ppq) de FL.
class NoteSequencer
{
public:
    void reset()
    {
        active.fill (0);
        wasPlaying = false;
        lastSnap = nullptr;
    }

    void process (const NoteSnapshot* snap, bool playing, double ppq0, double bpm,
                  double sampleRate, int numSamples, juce::MidiBuffer& out)
    {
        if (! playing || snap == nullptr || bpm <= 0.0 || sampleRate <= 0.0)
        {
            if (wasPlaying) allOff (out, 0);
            wasPlaying = false;
            lastSnap = snap;
            return;
        }

        const double beatsPerSample = bpm / (60.0 * sampleRate);
        const double a = ppq0;
        const double b = ppq0 + numSamples * beatsPerSample;
        const double L = juce::jmax (0.25, snap->loopBeats);

        // Saut de position (boucle de FL, clic dans la timeline…) : on coupe tout.
        if (wasPlaying && std::abs (ppq0 - expectedPpq) > 1.0e-3)
            allOff (out, 0);

        // Notes modifiées : on relâche les hauteurs qui ne sont plus couvertes par une note.
        if (wasPlaying && snap != lastSnap)
        {
            const double pos = std::fmod (std::fmod (a, L) + L, L);
            for (int p = 0; p < 128; ++p)
            {
                if (active[(size_t) p] <= 0) continue;
                bool covered = false;
                for (auto& n : snap->notes)
                {
                    if (n.pitch != p || n.start >= L) continue;
                    double rel = std::fmod (pos - n.start + L, L);
                    if (rel < n.len) { covered = true; break; }
                }
                if (! covered)
                {
                    out.addEvent (juce::MidiMessage::noteOff (1, p), 0);
                    active[(size_t) p] = 0;
                }
            }
        }

        auto sampleOf = [&] (double t)
        {
            return juce::jlimit (0, numSamples - 1, (int) ((t - a) / beatsPerSample));
        };

        // On collecte les événements du bloc, triés par temps (note-off avant note-on à temps égal)
        events.clear();
        // Lecture lancée (ou sautée) au milieu d'un son long : il part de cet endroit, comme un clip audio de FL
        if (snap->sampler && (! wasPlaying || std::abs (ppq0 - expectedPpq) > 1.0e-3))
        {
            const double pos = std::fmod (std::fmod (a, L) + L, L);
            for (auto& n : snap->notes)
                if (n.start < L && n.len >= 1.0 && pos > n.start + 1.0e-6 && pos < n.start + juce::jmin (n.len, L - 1.0e-4) - 1.0e-6)
                    events.push_back ({ a, true, n.pitch, n.vel, n.pan, n.rel, n.fine, n.skip + pos - n.start });
        }
        for (auto& n : snap->notes)
        {
            if (n.start >= L) continue;
            const double len = juce::jmin (n.len, L - 1.0e-4);
            const double tOff = n.start + len;
            for (double k = std::ceil ((a - n.start) / L - 1.0e-9); n.start + k * L < b; k += 1.0)
                events.push_back ({ n.start + k * L, true, n.pitch, n.vel, n.pan, n.rel, n.fine, n.skip });
            for (double k = std::ceil ((a - tOff) / L - 1.0e-9); tOff + k * L < b; k += 1.0)
                events.push_back ({ tOff + k * L, false, n.pitch, 0, n.pan, n.rel, n.fine, 0.0 });
        }

        std::sort (events.begin(), events.end(), [] (const Ev& x, const Ev& y)
        {
            return x.time != y.time ? x.time < y.time : (! x.on && y.on);
        });

        for (auto& e : events)
        {
            auto& c = active[(size_t) e.pitch];
            const int smp = sampleOf (e.time);
            if (e.on)
            {
                // Pan et pitch fin de la note, envoyés juste avant elle
                out.addEvent (juce::MidiMessage::controllerEvent (1, 10, juce::jlimit (0, 127, (int) std::lround (64.0f + e.pan * 63.0f))), smp);
                out.addEvent (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, (int) std::lround (8192.0f + e.fine / 200.0f * 8191.0f))), smp);
                if (snap->sampler && e.skip > 1.0e-6)
                {
                    const auto v = (juce::int64) std::llround (juce::jmin (2.0e7, e.skip * 60000.0 / bpm) * 8.0);
                    for (int i = 0; i < 4; ++i)
                        out.addEvent (juce::MidiMessage::controllerEvent (1, skipController + i, (int) ((v >> (7 * i)) & 127)), smp);
                }
                out.addEvent (juce::MidiMessage::noteOn (1, e.pitch, (juce::uint8) e.vel), smp);
                ++c;
            }
            else if (c > 0)
            {
                --c;
                out.addEvent (juce::MidiMessage::noteOff (1, e.pitch, (juce::uint8) juce::jlimit (1, 126, (int) std::lround (e.rel * 127.0f))), smp);
            }
        }

        expectedPpq = b;
        wasPlaying = true;
        lastSnap = snap;
    }

    void allOff (juce::MidiBuffer& out, int sample)
    {
        for (int p = 0; p < 128; ++p)
            if (active[(size_t) p] > 0)
                out.addEvent (juce::MidiMessage::noteOff (1, p), sample);
        out.addEvent (juce::MidiMessage::allNotesOff (1), sample);
        active.fill (0);
    }

private:
    struct Ev { double time; bool on; int pitch; int vel; float pan, rel, fine; double skip; };
    std::vector<Ev> events; // réservé à l'avance pour ne pas allouer dans le thread audio

public:
    NoteSequencer() { events.reserve (4096); }

private:
    std::array<int, 128> active {};
    bool wasPlaying = false;
    double expectedPpq = 0.0;
    const NoteSnapshot* lastSnap = nullptr;
};
} // namespace lh
