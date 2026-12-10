#include "Workspace.h"

using namespace theme;

//==============================================================================
PanelWindow::PanelWindow (const juce::String& i, const juce::String& t, juce::Component& c)
    : id (i), title (t), content (c)
{
    addAndMakeVisible (content);
    setInterceptsMouseClicks (true, true);
}

void PanelWindow::setMaximised (bool m)
{
    if (m == maximised || getParentComponent() == nullptr) return;
    if (m) { normalBounds = getBounds(); setBounds (getParentComponent()->getLocalBounds()); }
    else setBounds (normalBounds);
    maximised = m;
    if (onMoved) onMoved();
}

void PanelWindow::setNormalBounds (juce::Rectangle<int> r)
{
    if (maximised) normalBounds = r;
    else setBounds (r);
}

void PanelWindow::resized()
{
    auto r = getLocalBounds().reduced (1);
    auto tb = r.removeFromTop (titleH);
    if (titleExtras != nullptr)
    {
        tb.removeFromRight (titleH);                       // croix
        const int w = juce::jmin (titleExtrasWidth, tb.getWidth() - 140);
        titleExtras->setBounds (tb.removeFromRight (juce::jmax (0, w)).reduced (0, 2));
    }
    content.setBounds (r);
}

void PanelWindow::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (panel);
    g.fillRect (r);
    auto tb = r.removeFromTop (titleH + 1);
    g.setColour (active ? panel2.interpolatedWith (text, 0.10f) : panel2);
    g.fillRect (tb);
    g.setColour (active ? dim : faint);
    g.drawHorizontalLine (tb.getBottom() - 1, 0.0f, (float) getWidth());
    g.setColour (active ? text : dim);
    g.setFont (caps (14.0f));
    g.drawText (title.toUpperCase(), tb.reduced (12, 0), juce::Justification::centredLeft);

    // Croix
    auto cb = closeBox().reduced (8);
    g.setColour (closeHover ? warn : dim);
    g.drawLine ((float) cb.getX(), (float) cb.getY(), (float) cb.getRight(), (float) cb.getBottom(), 1.6f);
    g.drawLine ((float) cb.getRight(), (float) cb.getY(), (float) cb.getX(), (float) cb.getBottom(), 1.6f);
}

void PanelWindow::paintOverChildren (juce::Graphics& g)
{
    g.setColour (active ? dim : faint);
    g.drawRect (getLocalBounds(), 1);
    // Poignée de redimensionnement (coin bas-droit)
    g.setColour (faint);
    for (int i = 1; i <= 3; ++i)
        g.drawLine ((float) getWidth() - 3.0f - i * 4.0f, (float) getHeight() - 2.0f, (float) getWidth() - 2.0f, (float) getHeight() - 3.0f - i * 4.0f, 1.0f);
}

int PanelWindow::edgeAt (juce::Point<int> p) const
{
    if (maximised) return p.y < titleH ? move : none;
    const int m = 6;
    int e = none;
    if (p.x < m) e |= left;
    if (p.x >= getWidth() - m) e |= right;
    if (p.y >= getHeight() - m) e |= bottom;
    if (p.y < 3) e |= top;
    if (p.x >= getWidth() - 16 && p.y >= getHeight() - 16) e = right | bottom;
    if (e == none && p.y < titleH && ! closeBox().contains (p)) e = move;
    return e;
}

void PanelWindow::mouseMove (const juce::MouseEvent& e)
{
    const int ed = edgeAt (e.getPosition());
    using MC = juce::MouseCursor;
    MC c = MC::NormalCursor;
    if ((ed & (left | right)) && (ed & (top | bottom))) c = ((ed & left) != 0) == ((ed & top) != 0) ? MC::TopLeftCornerResizeCursor : MC::TopRightCornerResizeCursor;
    else if (ed & (left | right)) c = MC::LeftRightResizeCursor;
    else if (ed & (top | bottom)) c = MC::UpDownResizeCursor;
    setMouseCursor (c);
    const bool h = closeBox().contains (e.getPosition());
    if (h != closeHover) { closeHover = h; repaint (closeBox()); }
}

void PanelWindow::mouseExit (const juce::MouseEvent&)
{
    if (closeHover) { closeHover = false; repaint (closeBox()); }
}

void PanelWindow::mouseDown (const juce::MouseEvent& e)
{
    if (onActivated) onActivated();
    if (closeBox().contains (e.getPosition()))
    {
        if (onClose) onClose();
        return;
    }
    dragEdges = edgeAt (e.getPosition());
    dragStart = getBounds();
}

void PanelWindow::mouseDrag (const juce::MouseEvent& e)
{
    if (dragEdges == none || getParentComponent() == nullptr) return;
    const auto d = e.getOffsetFromDragStart();
    auto r = dragStart;
    const auto parent = getParentComponent()->getLocalBounds();
    const int minW = 260, minH = 140;
    if (dragEdges == move)
    {
        if (maximised) return;
        r = r.translated (d.x, d.y);
        r.setPosition (juce::jlimit (parent.getX() - r.getWidth() + 80, parent.getRight() - 80, r.getX()),
                       juce::jlimit (parent.getY(), parent.getBottom() - titleH, r.getY()));
    }
    else
    {
        if (dragEdges & left)   r.setLeft (juce::jmin (r.getRight() - minW, juce::jmax (parent.getX(), dragStart.getX() + d.x)));
        if (dragEdges & right)  r.setRight (juce::jmax (r.getX() + minW, juce::jmin (parent.getRight(), dragStart.getRight() + d.x)));
        if (dragEdges & top)    r.setTop (juce::jmin (r.getBottom() - minH, juce::jmax (parent.getY(), dragStart.getY() + d.y)));
        if (dragEdges & bottom) r.setBottom (juce::jmax (r.getY() + minH, juce::jmin (parent.getBottom(), dragStart.getBottom() + d.y)));
    }
    setBounds (r);
}

void PanelWindow::mouseUp (const juce::MouseEvent&)
{
    if (dragEdges != none && getBounds() != dragStart && onMoved) onMoved();
    dragEdges = none;
}

void PanelWindow::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < titleH && ! closeBox().contains (e.getPosition()))
        setMaximised (! maximised);
}

//==============================================================================
Workspace::Workspace()
{
    setOpaque (true);
}

Workspace::~Workspace() = default;

void Workspace::addPanel (PanelWindow& w, juce::Rectangle<float> def, bool openDef)
{
    panels.push_back ({ &w, def, openDef });
    addChildComponent (w);
    w.onActivated = [this, &w] { bringToFront (w); };
    w.onClose = [this, id = w.id] { show (id, false); };
    w.onMoved = [this] { saveLayout(); };
}

PanelWindow* Workspace::find (const juce::String& id) const
{
    for (auto& p : panels) if (p.w->id == id) return p.w;
    return nullptr;
}

bool Workspace::isOpen (const juce::String& id) const
{
    auto* w = find (id);
    return w != nullptr && w->isVisible();
}

void Workspace::show (const juce::String& id, bool on)
{
    auto* w = find (id);
    if (w == nullptr) return;
    if (on)
    {
        if (w->getWidth() < 50)
            for (auto& p : panels) if (p.w == w) { w->setBounds (toPixels (p.def)); clampInside (*w); }
        w->setVisible (true);
        bringToFront (*w);
    }
    else
    {
        w->setVisible (false);
    }
    saveLayout();
    if (onPanelsChanged) onPanelsChanged();
}

void Workspace::bringToFront (PanelWindow& w)
{
    w.toFront (false);
    for (auto& p : panels) p.w->setActive (p.w == &w);
}

juce::Rectangle<int> Workspace::toPixels (juce::Rectangle<float> f) const
{
    const float W = (float) juce::jmax (1, getWidth()), H = (float) juce::jmax (1, getHeight());
    return juce::Rectangle<float> (f.getX() * W, f.getY() * H, f.getWidth() * W, f.getHeight() * H).toNearestInt();
}

void Workspace::clampInside (PanelWindow& w)
{
    if (w.isMaximised()) { w.setBounds (getLocalBounds()); return; }
    auto r = w.getBounds();
    r.setWidth (juce::jmin (r.getWidth(), getWidth()));
    r.setHeight (juce::jmin (r.getHeight(), getHeight()));
    r.setX (juce::jlimit (0, juce::jmax (0, getWidth() - r.getWidth()), r.getX()));
    r.setY (juce::jlimit (0, juce::jmax (0, getHeight() - r.getHeight()), r.getY()));
    w.setBounds (r);
}

juce::var Workspace::layoutToVar() const
{
    const float W = (float) juce::jmax (1, getWidth()), H = (float) juce::jmax (1, getHeight());
    auto* o = new juce::DynamicObject();
    for (int z = 0; z < getNumChildComponents(); ++z)
        if (auto* w = dynamic_cast<PanelWindow*> (getChildComponent (z)))
        {
            const auto r = w->getNormalBounds();
            o->setProperty (w->id, juce::Array<juce::var> { r.getX() / W, r.getY() / H, r.getWidth() / W, r.getHeight() / H,
                                                           w->isVisible() ? 1 : 0, z, w->isMaximised() ? 1 : 0 });
        }
    return juce::var (o);
}

void Workspace::applyLayout (const juce::var& v)
{
    std::vector<std::pair<int, PanelWindow*>> order;
    // Disposition enregistrée avant l'arrivée du Browser : on lui fait de la place à gauche
    const bool makeRoom = v.isObject() && v.getDynamicObject() != nullptr && ! v.getDynamicObject()->hasProperty ("browser") && find ("browser") != nullptr;
    for (auto& p : panels)
    {
        auto* a = v.getProperty (p.w->id, juce::var()).getArray();
        juce::Rectangle<float> f = p.def;
        bool open = p.openDef, max = false;
        int z = 0;
        if (a != nullptr && a->size() >= 5)
        {
            f = { (float) (double) (*a)[0], (float) (double) (*a)[1], (float) (double) (*a)[2], (float) (double) (*a)[3] };
            if (makeRoom) f = { 0.17f + f.getX() * 0.83f, f.getY(), f.getWidth() * 0.83f, f.getHeight() };
            open = (int) (*a)[4] != 0;
            z = a->size() > 5 ? (int) (*a)[5] : 0;
            max = a->size() > 6 && (int) (*a)[6] != 0;
        }
        if (p.w->isMaximised()) p.w->setMaximised (false);
        p.w->setBounds (toPixels (f));
        clampInside (*p.w);
        if (max) p.w->setMaximised (true);
        p.w->setVisible (open);
        order.push_back ({ z, p.w });
    }
    std::sort (order.begin(), order.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    PanelWindow* top = nullptr;
    for (auto& [z, w] : order) { w->toFront (false); if (w->isVisible()) top = w; }
    if (top != nullptr) bringToFront (*top);
    if (onPanelsChanged) onPanelsChanged();
}

void Workspace::saveLayout()
{
    if (! loaded || getWidth() < 100) return;
    ui->setQuiet ("layout", juce::JSON::toString (layoutToVar(), true));
}

void Workspace::resized()
{
    if (getWidth() < 100 || getHeight() < 100) return;
    if (! loaded)
    {
        loaded = true;
        // Disposition choisie pour le démarrage (Paramètres > Fenêtres), sinon celle de la dernière fois
        auto start = juce::JSON::parse (ui->getString ("layouts")).getProperty (ui->getString ("startupLayout"), juce::var());
        applyLayout (start.isObject() ? start : juce::JSON::parse (ui->windowLayout()));
    }
    else if (lastSize != getLocalBounds() && ! lastSize.isEmpty())
    {
        // La fenêtre du plugin a changé de taille : chaque fenêtre garde ses proportions
        const float sx = (float) getWidth() / lastSize.getWidth(), sy = (float) getHeight() / lastSize.getHeight();
        for (auto& p : panels)
        {
            if (p.w->isMaximised()) { p.w->setBounds (getLocalBounds()); continue; }
            auto r = p.w->getBounds().toFloat();
            p.w->setBounds (juce::Rectangle<float> (r.getX() * sx, r.getY() * sy, r.getWidth() * sx, r.getHeight() * sy).toNearestInt());
            clampInside (*p.w);
        }
    }
    lastSize = getLocalBounds();
}

void Workspace::resetLayout()
{
    applyLayout ({});
    saveLayout();
}

juce::StringArray Workspace::savedLayouts() const
{
    auto v = juce::JSON::parse (ui->getString ("layouts"));
    juce::StringArray names;
    if (auto* o = v.getDynamicObject())
        for (auto& p : o->getProperties()) names.add (p.name.toString());
    return names;
}

void Workspace::saveLayoutAs (const juce::String& name)
{
    auto v = juce::JSON::parse (ui->getString ("layouts"));
    if (! v.isObject()) v = juce::var (new juce::DynamicObject());
    v.getDynamicObject()->setProperty (name, layoutToVar());
    ui->setQuiet ("layouts", juce::JSON::toString (v, true));
}

void Workspace::loadLayoutNamed (const juce::String& name)
{
    auto v = juce::JSON::parse (ui->getString ("layouts")).getProperty (name, juce::var());
    if (v.isObject()) { applyLayout (v); saveLayout(); }
}

void Workspace::deleteLayoutNamed (const juce::String& name)
{
    auto v = juce::JSON::parse (ui->getString ("layouts"));
    if (auto* o = v.getDynamicObject()) o->removeProperty (name);
    ui->setQuiet ("layouts", juce::JSON::toString (v, true));
}

void Workspace::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    if (paintBackground) paintBackground (g);
}
