#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "Workspace.h"
#include "RollPanel.h"
#include "Playlist.h"
#include "Icons.h"

//==============================================================================
// Les souris des autres, partout dans localHeart (avant : seulement dans le piano roll, sur la même piste).
// Posé tout au-dessus du contenu ; ne prend jamais un clic.
//
// Envoyé : la fenêtre survolée (w), la place dedans (x, y : 0..1) et dans tout localHeart (rx, ry : 0..1).
// Piano roll : aussi temps et hauteur (b, p) ; playlist : temps et piste (pb, pl). Chacun a son zoom et son
// défilement : ce sont eux qui placent la flèche. Hors de la vue, elle reste au bord, du bon côté.
class RemoteCursors : public juce::Component
{
public:
    RemoteCursors (LocalHeartProcessor& p, juce::Component& r, Workspace& ws, RollPanel& rp, PlaylistView& pl)
        : proc (p), root (r), workspace (ws), rollPanel (rp), playlist (pl)
    {
        setInterceptsMouseClicks (false, false);
        setWantsKeyboardFocus (false);
        setAlwaysOnTop (true);
        root.addMouseListener (this, true);
    }
    ~RemoteCursors() override { root.removeMouseListener (this); }

    std::function<juce::Colour (const juce::String& userId)> colourForUser;

    struct Shown
    {
        juce::Point<float> pos;
        juce::String label, where;      // where : fenêtre chez l'autre
        juce::Colour colour;
        bool faded = false;             // sa fenêtre n'est pas ouverte chez moi
        bool operator== (const Shown& o) const
        {
            return pos == o.pos && label == o.label && where == o.where && colour == o.colour && faded == o.faded;
        }
    };
    const std::map<juce::String, Shown>& getShown() const { return shown; }

    /** 30 fois/s : envoie ma souris si elle a bougé, fait avancer celles des autres. */
    void tick()
    {
        sendMine();

        auto& s = proc.getSession();
        std::map<juce::String, Shown> now;
        if (s.getStatus() == lh::Session::Status::online && ! s.isLocked())
            for (auto& [id, u] : s.getUsers())
            {
                if (id == s.getMyId() || ! u.hasCursor || u.locked) continue;
                auto c = place (u);
                c.colour = colourForUser ? colourForUser (id) : u.colour;
                // Glisse jusqu'à la nouvelle place (le réseau n'envoie que des points)
                if (auto it = shown.find (id); it != shown.end() && it->second.where == c.where
                    && it->second.pos.getDistanceFrom (c.pos) > 0.5f)
                    c.pos = it->second.pos + (c.pos - it->second.pos) * 0.55f;
                now[id] = c;
            }
        if (now == shown) return;
        for (auto* m : { &shown, &now })
            for (auto& [id, c] : *m)
            {
                auto a = shown.find (id), b = now.find (id);
                if (a == shown.end() || b == now.end() || ! (a->second == b->second)) repaint (areaOf (c));
            }
        shown = std::move (now);
    }

    void paint (juce::Graphics& g) override
    {
        for (auto& [id, c] : shown)
        {
            if (! g.clipRegionIntersects (areaOf (c))) continue;
            const float alpha = c.faded ? 0.6f : 1.0f;
            juce::Path arrow;
            arrow.startNewSubPath (c.pos);
            arrow.lineTo (c.pos.translated (0.0f, 16.0f));
            arrow.lineTo (c.pos.translated (4.5f, 12.0f));
            arrow.lineTo (c.pos.translated (11.0f, 12.0f));
            arrow.closeSubPath();
            g.setColour (c.colour.withMultipliedAlpha (alpha));
            g.fillPath (arrow);
            g.setColour (juce::Colours::black.withAlpha (alpha));
            g.strokePath (arrow, juce::PathStrokeType (1.0f));

            const auto tag = tagOf (c);
            g.setColour (c.colour.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (tag, 8.5f);
            g.setColour (juce::Colours::black.withAlpha (alpha));
            g.drawRoundedRectangle (tag, 8.5f, 1.0f);
            g.setColour (c.colour.getPerceivedBrightness() > 0.45f ? juce::Colours::black : juce::Colours::white);
            g.setFont (theme::caps (12.0f));
            g.drawText (c.label, tag, juce::Justification::centred);
        }
    }

    // Écoute toute l'interface (root.addMouseListener)
    void mouseMove (const juce::MouseEvent& e) override { moved (e); }
    void mouseDrag (const juce::MouseEvent& e) override { moved (e); }
    void mouseExit (const juce::MouseEvent&) override   { maybeGone = true; }   // sortie d'un bouton… ou de localHeart

private:
    void moved (const juce::MouseEvent& e)
    {
        maybeGone = false;
        PanelWindow* w = nullptr;
        for (auto* c = e.eventComponent; c != nullptr && w == nullptr; c = c->getParentComponent()) w = dynamic_cast<PanelWindow*> (c);
        mineWindow = w != nullptr ? w->id : juce::String();
        mine = e.getEventRelativeTo (&root).position;
        visible = dirty = true;
    }

    static double fraction (float v, int size) { return juce::jlimit (0.0, 1.0, (double) v / juce::jmax (1, size)); }

    void sendMine()
    {
        auto& s = proc.getSession();
        if (maybeGone)
        {
            maybeGone = false;
            auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse();
            if (visible && (under == nullptr || (under != &root && ! root.isParentOf (under)))) { visible = false; dirty = true; }
        }
        if (! dirty) return;
        dirty = false;
        const auto track = proc.getTrackId();
        if (! visible) { s.setPresence ("Piste " + track, track, {}); return; }

        auto* o = new juce::DynamicObject();
        juce::var cur (o);
        auto put = [o] (const char* k, double v) { o->setProperty (k, v); };
        juce::String focus ("localHeart");
        // Anciennes versions : elles ne lisent que b et p. Hors du piano roll, une place très loin à gauche = rien.
        double b = -1.0e5, p = 0.0;
        if (auto* w = workspace.find (mineWindow))
        {
            const auto in = w->getLocalPoint (&root, mine);
            o->setProperty ("w", mineWindow);
            put ("x", fraction (in.x, w->getWidth()));
            put ("y", fraction (in.y, w->getHeight()));
            focus = w->title;
            if (mineWindow == "piano")
            {
                static const char* toolNames[] = { u8"Sélection", "Piano roll", "Coupe", "Chop", u8"Étire" };
                focus = icons::u8 (toolNames[(int) rollPanel.roll.tool]);
                if (rollPanel.viewport.getLocalBounds().toFloat().contains (rollPanel.viewport.getLocalPoint (&root, mine)))
                {
                    const auto r = rollPanel.roll.getLocalPoint (&root, mine);
                    b = juce::jmax (0.0, rollPanel.roll.xToBeat (r.x));
                    p = 127.0 - r.y / rollPanel.roll.rowH;
                }
            }
            else if (mineWindow == "playlist")
            {
                const auto r = playlist.getLocalPoint (&root, mine);
                const auto grid = playlist.gridArea();
                if (grid.toFloat().contains (r))
                {
                    put ("pb", playlist.scrollBeats + (r.x - grid.getX()) / playlist.pxPerBeat);
                    put ("pl", (r.y - grid.getY() + playlist.scrollY) / playlist.laneH);
                }
            }
        }
        put ("b", b);
        put ("p", p);
        put ("rx", fraction (mine.x, root.getWidth()));
        put ("ry", fraction (mine.y, root.getHeight()));
        s.setPresence (focus + icons::u8 (" \xc2\xb7 ") + track, track, cur);
    }

    juce::Point<float> clampTo (juce::Component& c, juce::Rectangle<int> area, juce::Point<float> p) const
    {
        const auto r = root.getLocalArea (&c, area).toFloat();
        return { juce::jlimit (r.getX(), juce::jmax (r.getX(), r.getRight() - 12.0f), p.x),
                 juce::jlimit (r.getY(), juce::jmax (r.getY(), r.getBottom() - 16.0f), p.y) };
    }

    Shown place (const lh::User& u) const
    {
        Shown c;
        c.label = u.name;
        const auto get = [&u] (const char* k) { return (double) u.cursor.getProperty (k, 0.0); };
        const bool old = ! u.cursor.hasProperty ("rx");                  // version d'avant : piano roll seulement
        c.where = old ? juce::String ("piano") : u.cursor.getProperty ("w", "").toString();
        const bool sameTrack = u.track == proc.getTrackId();
        auto* w = workspace.find (c.where);
        if (c.where == "piano" && ! sameTrack) c.label << icons::u8 (" \xc2\xb7 ") << u.track;

        if (w == nullptr || ! workspace.isOpen (c.where))
        {
            // Barres du haut / du bas, ou fenêtre fermée chez moi : même endroit de l'écran
            c.faded = w != nullptr;
            if (w != nullptr) c.label = u.name + icons::u8 (" \xc2\xb7 ") + w->title;
            c.pos = old ? juce::Point<float> (root.getWidth() * 0.5f, root.getHeight() * 0.5f)
                        : clampTo (root, root.getLocalBounds(), { (float) get ("rx") * root.getWidth(), (float) get ("ry") * root.getHeight() });
            return c;
        }
        if (c.where == "piano" && (old || (sameTrack && get ("b") >= 0.0)))
        {
            auto& roll = rollPanel.roll;
            const auto p = root.getLocalPoint (&roll, juce::Point<float> ((float) roll.beatToX (get ("b")), (float) ((127.0 - get ("p")) * roll.rowH)));
            c.pos = clampTo (rollPanel.viewport, rollPanel.viewport.getLocalBounds(), p);
            return c;
        }
        if (c.where == "playlist" && u.cursor.hasProperty ("pb"))
        {
            const auto grid = playlist.gridArea();
            const auto p = root.getLocalPoint (&playlist, juce::Point<float> (
                (float) (grid.getX() + (get ("pb") - playlist.scrollBeats) * playlist.pxPerBeat),
                (float) (grid.getY() + get ("pl") * playlist.laneH - playlist.scrollY)));
            c.pos = clampTo (playlist, grid, p);
            return c;
        }
        c.pos = clampTo (*w, w->getLocalBounds(), root.getLocalPoint (w, juce::Point<float> ((float) get ("x") * w->getWidth(), (float) get ("y") * w->getHeight())));
        return c;
    }

    juce::Rectangle<float> tagOf (const Shown& c) const
    {
        const float tw = (float) juce::GlyphArrangement::getStringWidthInt (theme::caps (12.0f), c.label) + 14.0f;
        juce::Rectangle<float> tag (c.pos.x + 10.0f, c.pos.y + 15.0f, tw, 17.0f);
        // Près du bord droit ou du bas : l'étiquette passe de l'autre côté de la flèche
        if (tag.getRight() > (float) getWidth()) tag.setX (juce::jmax (0.0f, c.pos.x - tw - 4.0f));
        if (tag.getBottom() > (float) getHeight()) tag.setY (c.pos.y - 19.0f);
        return tag;
    }
    juce::Rectangle<int> areaOf (const Shown& c) const
    {
        return tagOf (c).getUnion ({ c.pos.x, c.pos.y, 12.0f, 17.0f }).expanded (3.0f).getSmallestIntegerContainer();
    }

    LocalHeartProcessor& proc;
    juce::Component& root;
    Workspace& workspace;
    RollPanel& rollPanel;
    PlaylistView& playlist;
    std::map<juce::String, Shown> shown;
    juce::Point<float> mine;
    juce::String mineWindow;
    bool visible = false, dirty = false, maybeGone = false;
};
