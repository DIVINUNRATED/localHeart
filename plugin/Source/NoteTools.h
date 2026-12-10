#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <array>
#include "Session.h"
#include "Theme.h"

//==============================================================================
// Outils du piano roll (comme ceux de FL) : arpégiateur (Alt+A), randomiseur (Alt+R),
// strum (Alt+S), niveaux (Alt+X), quantize (Ctrl+Q), et gammes.
// Les fonctions sont pures : elles prennent des notes et rendent les notes à écrire / effacer.
namespace lh::tools
{
//------------------------------------------------------------------------------
// Gammes
struct ScaleDef { const char* name; std::array<int, 12> on; };
inline const std::vector<ScaleDef>& scales()
{
    static const std::vector<ScaleDef> s {
        { "Chromatique",         { 1,1,1,1,1,1,1,1,1,1,1,1 } },
        { "Majeure",             { 1,0,1,0,1,1,0,1,0,1,0,1 } },
        { "Mineure naturelle",   { 1,0,1,1,0,1,0,1,1,0,1,0 } },
        { "Mineure harmonique",  { 1,0,1,1,0,1,0,1,1,0,0,1 } },
        { "Dorien",              { 1,0,1,1,0,1,0,1,0,1,1,0 } },
        { "Phrygien",            { 1,1,0,1,0,1,0,1,1,0,1,0 } },
        { "Mixolydien",          { 1,0,1,0,1,1,0,1,0,1,1,0 } },
        { "Pentatonique majeure",{ 1,0,1,0,1,0,0,1,0,1,0,0 } },
        { "Pentatonique mineure",{ 1,0,0,1,0,1,0,1,0,0,1,0 } },
        { "Blues",               { 1,0,0,1,0,1,1,1,0,0,1,0 } },
    };
    return s;
}
inline const char* keyName (int k)
{
    static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return n[((k % 12) + 12) % 12];
}
inline bool inScale (int pitch, int root, int scale)
{
    const auto& s = scales()[(size_t) juce::jlimit (0, (int) scales().size() - 1, scale)];
    return s.on[(size_t) (((pitch - root) % 12 + 12) % 12)] != 0;
}
inline int snapToScale (int pitch, int root, int scale)
{
    for (int d = 0; d < 12; ++d)
    {
        if (inScale (pitch - d, root, scale)) return juce::jlimit (0, 127, pitch - d);
        if (inScale (pitch + d, root, scale)) return juce::jlimit (0, 127, pitch + d);
    }
    return pitch;
}

//------------------------------------------------------------------------------
// Groupes de notes qui démarrent ensemble (accords)
inline std::vector<std::vector<Note>> chords (std::vector<Note> notes)
{
    std::sort (notes.begin(), notes.end(), [] (auto& a, auto& b) { return a.start < b.start || (a.start == b.start && a.pitch < b.pitch); });
    std::vector<std::vector<Note>> out;
    for (auto& n : notes)
    {
        if (out.empty() || std::abs (out.back().front().start - n.start) > 1.0e-4) out.push_back ({});
        out.back().push_back (n);
    }
    return out;
}

struct Result { std::vector<Note> write; std::vector<juce::String> remove; };

/** Quantize : début (et longueur si lengthsToo) calés sur la grille ; strength 0..1 */
inline Result quantize (const std::vector<Note>& notes, double grid, double strength, bool lengthsToo)
{
    Result r;
    for (auto n : notes)
    {
        const double target = std::round (n.start / grid) * grid;
        n.start = juce::jmax (0.0, n.start + (target - n.start) * strength);
        if (lengthsToo) n.len = juce::jmax (grid, std::round (n.len / grid) * grid);
        r.write.push_back (n);
    }
    return r;
}

/** Arpégiateur : chaque accord est remplacé par ses notes jouées l'une après l'autre.
    dir : 0 montant, 1 descendant, 2 aller-retour, 3 au hasard ; step en temps ; gate 0..1 ; octaves 1..4 */
inline Result arpeggiate (const std::vector<Note>& notes, int dir, double step, double gate, int octaves, juce::Random& rnd,
                          std::function<juce::String()> newId)
{
    Result r;
    for (auto& ch : chords (notes))
    {
        std::vector<int> pitches;
        for (int o = 0; o < octaves; ++o)
            for (auto& n : ch) if (n.pitch + 12 * o <= 127) pitches.push_back (n.pitch + 12 * o);
        std::sort (pitches.begin(), pitches.end());
        pitches.erase (std::unique (pitches.begin(), pitches.end()), pitches.end());
        if (pitches.empty()) continue;
        std::vector<int> seq = pitches;
        if (dir == 1) std::reverse (seq.begin(), seq.end());
        if (dir == 2 && pitches.size() > 2) for (int i = (int) pitches.size() - 2; i > 0; --i) seq.push_back (pitches[(size_t) i]);
        double end = 0.0;
        for (auto& n : ch) { end = juce::jmax (end, n.start + n.len); r.remove.push_back (n.id); }
        const auto& ref = ch.front();
        int i = 0;
        for (double t = ref.start; t < end - 1.0e-6; t += step, ++i)
        {
            Note a = ref;
            a.id = newId();
            a.pitch = dir == 3 ? seq[(size_t) rnd.nextInt ((int) seq.size())] : seq[(size_t) (i % (int) seq.size())];
            a.start = t;
            a.len = juce::jmax (1.0 / 64.0, juce::jmin (step * gate, end - t));
            a.rep = 0;
            r.write.push_back (a);
        }
    }
    return r;
}

/** Strum : décale les notes de chaque accord. spread en temps, tension -1..1 (courbe), dir 0 montant, 1 descendant, 2 alterné */
inline Result strum (const std::vector<Note>& notes, double spread, double tension, int dir)
{
    Result r;
    int k = 0;
    for (auto& ch : chords (notes))
    {
        auto c = ch;
        const bool down = dir == 1 || (dir == 2 && (k++ % 2) == 1);
        std::sort (c.begin(), c.end(), [down] (auto& a, auto& b) { return down ? a.pitch > b.pitch : a.pitch < b.pitch; });
        const int n = (int) c.size();
        for (int i = 0; i < n; ++i)
        {
            auto note = c[(size_t) i];
            double f = n > 1 ? (double) i / (n - 1) : 0.0;
            f = tension >= 0.0 ? std::pow (f, 1.0 + tension * 3.0) : 1.0 - std::pow (1.0 - f, 1.0 - tension * 3.0);
            const double off = spread * f;
            const double end = note.start + note.len;
            note.start += off;
            note.len = juce::jmax (1.0 / 64.0, end - note.start);
            r.write.push_back (note);
        }
    }
    return r;
}

/** Randomiseur : bouge les notes existantes, ou en crée si count > 0.
    vel 0..1, timing 0..1 (fraction de la grille), pitch en demi-tons, len 0..1 */
inline Result randomize (const std::vector<Note>& notes, double vel, double timing, int pitch, double len, double grid,
                         int count, double lengthBeats, int root, int scale, juce::Random& rnd, const juce::String& by,
                         std::function<juce::String()> newId)
{
    Result r;
    for (auto n : notes)
    {
        n.vel = juce::jlimit (1, 127, n.vel + (int) std::round ((rnd.nextDouble() * 2.0 - 1.0) * vel * 64.0));
        n.start = juce::jmax (0.0, n.start + (rnd.nextDouble() * 2.0 - 1.0) * timing * grid);
        if (pitch > 0) n.pitch = snapToScale (juce::jlimit (0, 127, n.pitch + rnd.nextInt (pitch * 2 + 1) - pitch), root, scale);
        n.len = juce::jmax (1.0 / 64.0, n.len * (1.0 + (rnd.nextDouble() * 2.0 - 1.0) * len));
        r.write.push_back (n);
    }
    const int slots = juce::jmax (1, (int) std::round (lengthBeats / grid));
    for (int i = 0; i < count; ++i)
    {
        Note n;
        n.id = newId();
        n.by = by;
        n.start = rnd.nextInt (slots) * grid;
        n.len = grid * (1 + rnd.nextInt (2));
        n.pitch = snapToScale (root + 60 + rnd.nextInt (25) - 12, root, scale);
        n.vel = 70 + rnd.nextInt (50);
        r.write.push_back (n);
    }
    return r;
}

/** Niveaux (Alt+X) : valeur = valeur × scale + offset, sur vélocité / pan / release / pitch fin. prop 0..3 */
inline Result scaleLevels (const std::vector<Note>& notes, int prop, double scale, double offset)
{
    Result r;
    for (auto n : notes)
    {
        switch (prop)
        {
            case 0: n.vel = juce::jlimit (1, 127, (int) std::round (n.vel * scale + offset * 127.0)); break;
            case 1: n.pan = (float) juce::jlimit (-1.0, 1.0, n.pan * scale + offset); break;
            case 2: n.rel = (float) juce::jlimit (0.0, 1.0, n.rel * scale + offset); break;
            default: n.fine = (float) juce::jlimit (-100.0, 100.0, n.fine * scale + offset * 100.0); break;
        }
        r.write.push_back (n);
    }
    return r;
}

/** Transposer (en restant dans la gamme si scale > 0) */
inline Result transpose (const std::vector<Note>& notes, int semis)
{
    Result r;
    for (auto n : notes) { n.pitch = juce::jlimit (0, 127, n.pitch + semis); r.write.push_back (n); }
    return r;
}

/** Accords : ajoute des notes au-dessus de chaque note (type 0 majeur, 1 mineur, 2 sus4, 3 7e, 4 m7, 5 maj7, 6 puissance) */
inline Result chordify (const std::vector<Note>& notes, int type, std::function<juce::String()> newId)
{
    static const std::vector<std::vector<int>> iv { { 4, 7 }, { 3, 7 }, { 5, 7 }, { 4, 7, 10 }, { 3, 7, 10 }, { 4, 7, 11 }, { 7, 12 } };
    Result r;
    for (auto& n : notes)
        for (int d : iv[(size_t) juce::jlimit (0, (int) iv.size() - 1, type)])
        {
            if (n.pitch + d > 127) continue;
            auto a = n;
            a.id = newId();
            a.pitch = n.pitch + d;
            r.write.push_back (a);
        }
    return r;
}
} // namespace lh::tools

//==============================================================================
// Petite fenêtre de réglages d'un outil : curseurs / listes + « Appliquer ».
// Chaque changement montre le résultat tout de suite (aperçu = on applique, Annuler revient en arrière).
class ToolDialog : public juce::Component
{
public:
    struct Param
    {
        juce::String name;
        double min = 0, max = 1, value = 0, step = 0;
        juce::StringArray choices;       // non vide = liste
        std::function<juce::String (double)> format;
    };

    ToolDialog (const juce::String& titleText, std::vector<Param> ps, std::function<void (const std::vector<double>&)> applyFn,
                std::function<void()> cancelFn)
        : title (titleText), params (std::move (ps)), apply (std::move (applyFn)), cancel (std::move (cancelFn))
    {
        for (auto& p : params)
        {
            auto* l = labels.add (new juce::Label ({}, p.name));
            l->setFont (theme::caps (12.0f));
            l->setColour (juce::Label::textColourId, theme::dim);
            addAndMakeVisible (l);
            if (! p.choices.isEmpty())
            {
                auto* c = combos.add (new juce::ComboBox());
                c->addItemList (p.choices, 1);
                c->setSelectedItemIndex ((int) p.value, juce::dontSendNotification);
                c->onChange = [this] { preview(); };
                addAndMakeVisible (c);
                sliders.add (nullptr);
            }
            else
            {
                auto* s = sliders.add (new juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight));
                s->setRange (p.min, p.max, p.step);
                s->setValue (p.value, juce::dontSendNotification);
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
                if (p.format) s->textFromValueFunction = p.format;
                s->updateText();
                s->onDragEnd = [this] { preview(); };
                s->onValueChange = [this, s] { if (! s->isMouseButtonDown()) preview(); };
                addAndMakeVisible (s);
                combos.add (nullptr);
            }
        }
        ok.setButtonText ("Appliquer");
        no.setButtonText ("Annuler");
        ok.onClick = [this] { if (! applied) preview(); done = true; close(); };
        no.onClick = [this] { if (applied && cancel) cancel(); applied = false; done = true; close(); };
        addAndMakeVisible (ok);
        addAndMakeVisible (no);
        setSize (340, 44 + (int) params.size() * 30 + 44);
    }

    ~ToolDialog() override
    {
        if (! done && applied && cancel) cancel();     // fermé en cliquant ailleurs : on annule
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        g.setColour (theme::text);
        g.setFont (theme::caps (14.0f));
        g.drawText (title, getLocalBounds().removeFromTop (34).reduced (12, 0), juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 0);
        r.removeFromTop (38);
        for (int i = 0; i < (int) params.size(); ++i)
        {
            auto row = r.removeFromTop (30);
            labels[i]->setBounds (row.removeFromLeft (110));
            if (sliders[i] != nullptr) sliders[i]->setBounds (row.reduced (0, 3));
            if (combos[i] != nullptr) combos[i]->setBounds (row.reduced (0, 3));
        }
        auto b = r.removeFromBottom (40).reduced (0, 6);
        no.setBounds (b.removeFromRight (90));
        b.removeFromRight (8);
        ok.setBounds (b.removeFromRight (110));
    }

    std::vector<double> values() const
    {
        std::vector<double> v;
        for (int i = 0; i < (int) params.size(); ++i)
            v.push_back (combos[i] != nullptr ? (double) combos[i]->getSelectedItemIndex() : sliders[i]->getValue());
        return v;
    }

    void preview()
    {
        if (applied && cancel) cancel();
        if (apply) apply (values());
        applied = true;
    }

private:
    void close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }

    juce::String title;
    std::vector<Param> params;
    std::function<void (const std::vector<double>&)> apply;
    std::function<void()> cancel;
    juce::OwnedArray<juce::Label> labels;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::ComboBox> combos;
    juce::TextButton ok, no;
    bool applied = false, done = false;
};
