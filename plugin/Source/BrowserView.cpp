#include "BrowserView.h"
#include "Icons.h"
#include "DragTypes.h"
#include "BuiltinFx.h"
#include "SampleStore.h"

using namespace theme;
using icons::u8;

namespace
{
const char* const categories[] = { "PROJET EN COURS", "FAVORIS", "PLUGINS", "INSTRUMENTS", "EFFETS", "SAMPLES",
                                   "DRUMKITS", "AUDIO", "MIDI", "PRESETS", "PROJETS" };

juce::String pluginKey (const juce::PluginDescription& d)
{
    return "plug:" + juce::JSON::toString (lh::PluginLibrary::describe (d), true);
}
} // namespace

//==============================================================================
class BrowserView::Item : public juce::TreeViewItem
{
public:
    enum class Type { root, category, folder, file, plugin, pattern, track, group, info };

    Item (BrowserView& o, Type t, const juce::String& l) : owner (o), type (t), label (l) {}

    BrowserView& owner;
    Type type;
    juce::String label, right, key;
    juce::File file;
    juce::PluginDescription plugin;
    int kind = -1;
    bool filled = false;
    std::function<void (Item&)> filler;

    bool mightContainSubItems() override
    {
        return type == Type::root || type == Type::category || type == Type::group || (type == Type::folder && ! filled) || getNumSubItems() > 0;
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        if (isNowOpen && ! filled)
        {
            filled = true;
            if (filler) filler (*this);
            else if (type == Type::category) owner.fillCategory (*this);
            else if (type == Type::folder) owner.fillFolder (*this);
        }
    }

    void refill()
    {
        clearSubItems();
        filled = false;
        if (isOpen()) itemOpennessChanged (true);
    }

    int getItemHeight() const override { return type == Type::category ? 24 : 20; }

    juce::String getUniqueName() const override { return label + "|" + key; }

    void paintItem (juce::Graphics& g, int w, int h) override
    {
        auto r = juce::Rectangle<int> (0, 0, w, h);
        if (isSelected())
        {
            g.setColour (text.withAlpha (0.16f));
            g.fillRect (r);
        }
        const bool playing = type == Type::file && owner.proc.isPreviewing() && owner.proc.getPreviewFile() == file;
        juce::String glyph;
        juce::Colour c = text;
        switch (type)
        {
            case Type::category: glyph = ""; break;
            case Type::folder: case Type::group: glyph = u8 ("▪"); c = dim; break;
            case Type::file:
            {
                const int k = lh::BrowserIndex::kindOf (file);
                glyph = playing ? u8 ("▶") : k == lh::BrowserIndex::midi ? u8 ("♫") : k == lh::BrowserIndex::projects ? u8 ("◆")
                      : k == lh::BrowserIndex::presets ? u8 ("◇") : u8 ("♪");
                break;
            }
            case Type::plugin: glyph = plugin.isInstrument ? u8 ("♬") : u8 ("≈"); break;
            case Type::pattern: glyph = u8 ("▤"); break;
            case Type::track: glyph = u8 ("♩"); break;
            case Type::root: case Type::info: c = faint; break;
        }
        if (type == Type::category)
        {
            g.setColour (panel2);
            g.fillRect (r.reduced (0, 1));
            g.setColour (text);
            g.setFont (caps (12.5f));
            g.drawText (label, r.reduced (6, 0), juce::Justification::centredLeft);
            return;
        }
        g.setFont (font (12.0f));
        if (glyph.isNotEmpty())
        {
            g.setColour (playing ? warn : c);
            g.drawText (glyph, r.removeFromLeft (16), juce::Justification::centred);
        }
        if (key.isNotEmpty() && owner.index->isFavourite (key))
        {
            g.setColour (warn);
            g.drawText (u8 ("★"), r.removeFromRight (14), juce::Justification::centred);
        }
        if (right.isNotEmpty())
        {
            g.setColour (faint);
            g.setFont (font (10.5f));
            g.drawText (right, r.removeFromRight (juce::jmin (90, w / 3)), juce::Justification::centredRight);
            g.setFont (font (12.0f));
        }
        g.setColour (type == Type::info ? faint : (playing ? warn : (type == Type::folder || type == Type::group ? dim : text)));
        g.drawFittedText (label, r.withTrimmedLeft (2), juce::Justification::centredLeft, 1, 0.8f);
    }

    void itemClicked (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { owner.itemMenu (*this); return; }
        if (type == Type::file && juce::isPositiveAndBelow (lh::BrowserIndex::kindOf (file), 2))    // samples, audio : écouter
        {
            owner.proc.previewFile (file);
            owner.repaint();
        }
        if ((type == Type::category || type == Type::folder || type == Type::group) && ! e.mods.isPopupMenu()) setOpen (! isOpen());
    }

    void itemDoubleClicked (const juce::MouseEvent&) override
    {
        switch (type)
        {
            case Type::file:    owner.activateFile (file); break;
            case Type::plugin:  owner.activatePlugin (plugin); break;
            case Type::pattern:
                owner.proc.getSession().setCurrentPattern (key);
                if (owner.onShowWindow) owner.onShowWindow ("piano");
                break;
            case Type::track:
                owner.proc.openTrack (label);
                if (owner.onShowWindow) owner.onShowWindow ("instrument");
                break;
            default: break;
        }
    }

    juce::var getDragSourceDescription() override
    {
        switch (type)
        {
            case Type::file:    return lh::dnd::file (file);
            case Type::plugin:  return lh::dnd::plugin (plugin);
            case Type::pattern: return lh::dnd::pattern (key);
            default:            return {};
        }
    }

    juce::String getTooltip() override
    {
        switch (type)
        {
            case Type::file:
            {
                const int k = lh::BrowserIndex::kindOf (file);
                juce::String t = file.getFullPathName() + "\n";
                if (k == lh::BrowserIndex::samples) t << u8 ("Clic : écouter. Double-clic ou glisser sur le channel rack : nouvelle piste sampler");
                else if (k == lh::BrowserIndex::audio) t << u8 ("Clic : écouter. Double-clic ou glisser dans la playlist : clip audio");
                else if (k == lh::BrowserIndex::midi) t << u8 ("Double-clic ou glisser sur le piano roll / la playlist : importer les notes");
                else if (k == lh::BrowserIndex::projects) t << u8 ("Double-clic ou glisser sur localHeart : ouvrir le projet");
                else t << u8 ("Glisser sur un effet du mixer : charger ce preset");
                return t;
            }
            case Type::plugin:
                return plugin.name + " (" + plugin.manufacturerName + ", " + plugin.pluginFormatName + ")\n"
                       + (plugin.isInstrument ? u8 ("Double-clic ou glisser sur le channel rack : nouvelle piste avec cet instrument")
                                              : u8 ("Double-clic : sur l'insert choisi du mixer. Glisser sur un emplacement du mixer"));
            case Type::pattern: return u8 ("Glisser dans la playlist pour le poser. Double-clic : l'ouvrir dans le piano roll");
            default: return {};
        }
    }
};

//==============================================================================
BrowserView::BrowserView (LocalHeartProcessor& p) : proc (p)
{
    search.setTextToShowWhenEmpty (u8 ("Rechercher…"), dim);
    search.onTextChange = [this] { startTimer (250); };
    search.onEscapeKey = [this] { search.clear(); setSearch ({}); };
    addAndMakeVisible (search);
    addBtn.setTooltip (u8 ("Ajouter un dossier au Browser"));
    addBtn.onClick = [this] { addFolder(); };
    addAndMakeVisible (addBtn);
    menuBtn.setButtonText (u8 ("…"));
    menuBtn.setTooltip (u8 ("Dossiers, nouveau scan"));
    menuBtn.onClick = [this] { showMainMenu(); };
    addAndMakeVisible (menuBtn);

    tree.setRootItemVisible (false);
    tree.setDefaultOpenness (false);
    tree.setIndentSize (14);
    tree.setMultiSelectEnabled (false);
    styleTree();
    addAndMakeVisible (tree);
    lastPluginCount = proc.getLibrary().getNumKnown();
    rebuild();
    index->addChangeListener (this);
    proc.getSession().addChangeListener (this);
    proc.getLibrary().addChangeListener (this);
    startTimer (500);
}

BrowserView::~BrowserView()
{
    index->removeChangeListener (this);
    proc.getSession().removeChangeListener (this);
    proc.getLibrary().removeChangeListener (this);
    tree.setRootItem (nullptr);
}

void BrowserView::styleTree()
{
    tree.setColour (juce::TreeView::backgroundColourId, panel);
    tree.setColour (juce::TreeView::linesColourId, lineSoft);
    tree.setColour (juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack);
    tree.setColour (juce::TreeView::dragAndDropIndicatorColourId, warn);
    search.setColour (juce::TextEditor::backgroundColourId, panel2);
    search.setColour (juce::TextEditor::textColourId, text);
    search.setColour (juce::TextEditor::outlineColourId, lineSoft);
    search.setColour (juce::TextEditor::focusedOutlineColourId, line);
    search.setFont (font (13.0f));
}

void BrowserView::lookAndFeelChanged()
{
    styleTree();
    repaint();
}

void BrowserView::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (30).reduced (4, 3);
    menuBtn.setBounds (top.removeFromRight (28));
    top.removeFromRight (3);
    addBtn.setBounds (top.removeFromRight (28));
    top.removeFromRight (4);
    search.setBounds (top);
    statusArea = r.removeFromBottom (18);
    tree.setBounds (r);
}

void BrowserView::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    g.setColour (lineSoft);
    g.drawHorizontalLine (statusArea.getY(), 0.0f, (float) getWidth());
    g.setFont (font (10.5f));
    juce::String st;
    if (proc.isPreviewing()) st = u8 ("▶ ") + proc.getPreviewFile().getFileName() + u8 ("  (clic : arrêter)");
    else if (index->isScanning()) st = u8 ("Recherche des fichiers…");
    else st = juce::String (index->getNumFiles()) + " fichiers, " + juce::String (proc.getLibrary().getNumKnown()) + " plugins";
    g.setColour (proc.isPreviewing() ? warn : faint);
    g.drawFittedText (st, statusArea.reduced (6, 0), juce::Justification::centredLeft, 1, 0.8f);
}

void BrowserView::changeListenerCallback (juce::ChangeBroadcaster* b)
{
    if (b == &proc.getSession())
    {
        const auto sig = projectSignature();
        if (sig != lastProjectSig)
        {
            lastProjectSig = sig;
            if (auto* r = dynamic_cast<Item*> (root.get()))
                for (int i = 0; i < r->getNumSubItems(); ++i)
                    if (auto* c = dynamic_cast<Item*> (r->getSubItem (i)); c != nullptr && c->label == categories[0]) c->refill();
        }
        return;
    }
    if (b == &proc.getLibrary())
    {
        // Pendant un scan, la liste prévient à chaque plugin : on ne refait l'arbre que si le nombre change
        if (proc.getLibrary().getNumKnown() == lastPluginCount) { repaint (statusArea); return; }
        lastPluginCount = proc.getLibrary().getNumKnown();
    }
    rebuild();     // fichiers trouvés, plugins trouvés, favoris changés
}

void BrowserView::timerCallback()
{
    if (search.getText() != lastSearch) setSearch (search.getText());
    repaint (statusArea);
    stopTimer();
    startTimer (500);
    if (! proc.isPreviewing() && proc.getPreviewFile() != juce::File()) tree.repaint();
}

juce::String BrowserView::projectSignature() const
{
    auto& s = proc.getSession();
    juce::String sig;
    for (auto& [id, p] : s.getPatterns()) sig << id << p.name << ";";
    for (auto& [id, t] : s.getTracks()) if (t.hasContent()) sig << id << ",";
    return sig;
}

void BrowserView::setSearch (const juce::String& t)
{
    lastSearch = t;
    if (search.getText() != t) search.setText (t, false);
    rebuild();
}

void BrowserView::rebuild()
{
    std::unique_ptr<juce::XmlElement> state;
    if (root != nullptr && lastSearch.isEmpty()) state = tree.getOpennessState (true);
    tree.setRootItem (nullptr);
    auto r = std::make_unique<Item> (*this, Item::Type::root, "root");
    if (lastSearch.trim().isNotEmpty())
    {
        auto* res = new Item (*this, Item::Type::category, u8 ("RÉSULTATS"));
        res->filler = [this, q = lastSearch.trim()] (Item& it)
        {
            int n = 0;
            const auto words = juce::StringArray::fromTokens (q.toLowerCase(), " ", {});
            for (auto& d : proc.getLibrary().getTypes())
            {
                bool all = true;
                for (auto& w : words) if (w.isNotEmpty() && ! (d.name + " " + d.manufacturerName).toLowerCase().contains (w)) { all = false; break; }
                if (! all) continue;
                auto* p = new Item (*this, Item::Type::plugin, d.name);
                p->plugin = d;
                p->right = d.isInstrument ? "instrument" : "effet";
                p->key = pluginKey (d);
                it.addSubItem (p);
                if (++n > 60) break;
            }
            for (auto& f : index->search (q, 300))
            {
                auto* fi = new Item (*this, Item::Type::file, f.getFileName());
                fi->file = f;
                fi->key = "file:" + f.getFullPathName();
                fi->right = f.getParentDirectory().getFileName();
                it.addSubItem (fi);
            }
            if (it.getNumSubItems() == 0) it.addSubItem (new Item (*this, Item::Type::info, u8 ("Rien trouvé")));
        };
        r->addSubItem (res);
        root = std::move (r);
        tree.setRootItem (root.get());
        res->setOpen (true);
        return;
    }
    for (auto* c : categories) r->addSubItem (new Item (*this, Item::Type::category, juce::String::fromUTF8 (c)));
    root = std::move (r);
    tree.setRootItem (root.get());
    if (state != nullptr) tree.restoreOpennessState (*state, true);
    lastProjectSig = projectSignature();
}

juce::TreeViewItem* BrowserView::openCategory (const juce::String& name)
{
    if (root == nullptr) return nullptr;
    for (int i = 0; i < root->getNumSubItems(); ++i)
        if (auto* c = dynamic_cast<Item*> (root->getSubItem (i)); c != nullptr && c->label == name)
        {
            c->setOpen (true);
            return c;
        }
    return nullptr;
}

//==============================================================================
void BrowserView::fillCategory (Item& cat)
{
    auto& s = proc.getSession();
    const auto& name = cat.label;
    auto addFolderItem = [this] (Item& parent, const juce::File& dir, int kind, const juce::String& label)
    {
        auto* f = new Item (*this, Item::Type::folder, label);
        f->file = dir;
        f->kind = kind;
        f->key = "dir:" + dir.getFullPathName();
        parent.addSubItem (f);
    };
    auto addRoots = [&] (int kind)
    {
        for (auto& r : index->getRoots())
            if (index->hasAny ((lh::BrowserIndex::Kind) kind, r)) addFolderItem (cat, r, kind, r.getFileName());
        if (cat.getNumSubItems() == 0)
            cat.addSubItem (new Item (*this, Item::Type::info, index->isScanning() ? u8 ("Recherche en cours…") : u8 ("Rien ici : ajoute un dossier avec +")));
    };
    auto addPlugins = [&] (Item& parent, const std::function<bool (const juce::PluginDescription&)>& keep, bool byFormat)
    {
        std::map<juce::String, Item*> groups;
        for (auto& d : proc.getLibrary().getTypes())
        {
            if (! keep (d)) continue;
            const auto g = byFormat ? d.pluginFormatName : (d.manufacturerName.isNotEmpty() ? d.manufacturerName : juce::String ("Autres"));
            auto*& grp = groups[g];
            if (grp == nullptr)
            {
                grp = new Item (*this, Item::Type::group, g);
                grp->filled = true;
                grp->key = "grp:" + name + g;
                parent.addSubItem (grp);
            }
            auto* p = new Item (*this, Item::Type::plugin, d.name);
            p->plugin = d;
            p->key = pluginKey (d);
            p->right = byFormat ? d.manufacturerName : d.pluginFormatName;
            grp->addSubItem (p);
        }
        if (parent.getNumSubItems() == 0)
            parent.addSubItem (new Item (*this, Item::Type::info, u8 ("Aucun plugin : Instrument et effets > Scanner")));
    };

    if (name == categories[0])                      // Projet en cours
    {
        auto* pats = new Item (*this, Item::Type::group, "Patterns");
        pats->filled = true;
        pats->key = "grp:patterns";
        std::vector<const lh::Pattern*> ordered;
        for (auto& [id, p] : s.getPatterns()) ordered.push_back (&p);
        std::sort (ordered.begin(), ordered.end(), [] (auto* a, auto* b) { return a->order < b->order; });
        for (auto* p : ordered)
        {
            auto* it = new Item (*this, Item::Type::pattern, p->name);
            it->key = p->id;
            pats->addSubItem (it);
        }
        cat.addSubItem (pats);
        auto* tracks = new Item (*this, Item::Type::group, "Pistes (channel rack)");
        tracks->filled = true;
        tracks->key = "grp:tracks";
        juce::StringArray samples;
        for (auto& [id, t] : s.getTracks())
        {
            if (! t.hasContent()) continue;
            auto* it = new Item (*this, Item::Type::track, id);
            it->right = t.firstInstrumentName();
            tracks->addSubItem (it);
            for (auto& sl : t.slots)
                if (sl.used && sl.plugin.getProperty ("format", "").toString() == lh::builtin::formatName)
                    if (const auto sid = lh::builtin::sampleOfState (sl.state); sid.isNotEmpty()) samples.addIfNotAlreadyThere (sid);
        }
        cat.addSubItem (tracks);
        auto* smp = new Item (*this, Item::Type::group, "Samples du projet");
        smp->filled = true;
        smp->key = "grp:samples";
        for (auto& id : samples)
        {
            auto f = s.getSamples().fileFor (id);
            auto* it = new Item (*this, Item::Type::file, s.getSamples().nameOf (id));
            it->file = f;
            it->key = "file:" + f.getFullPathName();
            smp->addSubItem (it);
        }
        cat.addSubItem (smp);
    }
    else if (name == categories[1])                 // Favoris
    {
        for (auto& k : index->getFavourites())
        {
            if (k.startsWith ("file:"))
            {
                const juce::File f (k.substring (5));
                if (f.isDirectory())
                {
                    const int kind = index->hasAny (lh::BrowserIndex::samples, f) ? lh::BrowserIndex::samples : lh::BrowserIndex::audio;
                    addFolderItem (cat, f, kind, f.getFileName());
                    continue;
                }
                auto* it = new Item (*this, Item::Type::file, f.getFileName());
                it->file = f;
                it->key = k;
                it->right = f.getParentDirectory().getFileName();
                cat.addSubItem (it);
            }
            else if (k.startsWith ("plug:"))
            {
                juce::PluginDescription d;
                if (! proc.getLibrary().findMatch (juce::JSON::parse (k.substring (5)), d)) continue;
                auto* it = new Item (*this, Item::Type::plugin, d.name);
                it->plugin = d;
                it->key = k;
                it->right = d.isInstrument ? "instrument" : "effet";
                cat.addSubItem (it);
            }
            else if (k.startsWith ("dir:"))
            {
                const juce::File f (k.substring (4));
                addFolderItem (cat, f, index->hasAny (lh::BrowserIndex::samples, f) ? lh::BrowserIndex::samples : lh::BrowserIndex::audio, f.getFileName());
            }
        }
        if (cat.getNumSubItems() == 0) cat.addSubItem (new Item (*this, Item::Type::info, u8 ("Clic droit sur un élément : « Ajouter aux favoris »")));
    }
    else if (name == categories[2]) addPlugins (cat, [] (auto&) { return true; }, true);
    else if (name == categories[3]) addPlugins (cat, [] (auto& d) { return d.isInstrument; }, false);
    else if (name == categories[4]) addPlugins (cat, [] (auto& d) { return ! d.isInstrument; }, false);
    else if (name == categories[5]) addRoots (lh::BrowserIndex::samples);
    else if (name == categories[6])                 // Drumkits
    {
        for (auto& k : index->drumkits())
            addFolderItem (cat, k, lh::BrowserIndex::samples, k.getParentDirectory().getFileName() + " / " + k.getFileName());
        if (cat.getNumSubItems() == 0) cat.addSubItem (new Item (*this, Item::Type::info, index->isScanning() ? u8 ("Recherche en cours…") : u8 ("Aucun kit trouvé")));
    }
    else if (name == categories[7]) addRoots (lh::BrowserIndex::audio);
    else if (name == categories[8]) addRoots (lh::BrowserIndex::midi);
    else if (name == categories[9]) addRoots (lh::BrowserIndex::presets);
    else if (name == categories[10])                // Projets
    {
        juce::SharedResourcePointer<UiSettings> ui;
        auto recent = juce::StringArray::fromLines (ui->getString ("recent"));
        recent.removeEmptyStrings();
        if (! recent.isEmpty())
        {
            auto* rec = new Item (*this, Item::Type::group, u8 ("Récents"));
            rec->filled = true;
            rec->key = "grp:recent";
            for (auto& p : recent)
            {
                const juce::File f (p);
                if (! f.existsAsFile()) continue;
                auto* it = new Item (*this, Item::Type::file, f.getFileName());
                it->file = f;
                it->key = "file:" + p;
                it->right = f.getParentDirectory().getFileName();
                rec->addSubItem (it);
            }
            cat.addSubItem (rec);
        }
        addRoots (lh::BrowserIndex::projects);
    }
}

void BrowserView::fillFolder (Item& folder)
{
    const auto kind = (lh::BrowserIndex::Kind) folder.kind;
    for (auto& d : index->subFolders (kind, folder.file))
    {
        auto* f = new Item (*this, Item::Type::folder, d.getFileName());
        f->file = d;
        f->kind = folder.kind;
        f->key = "dir:" + d.getFullPathName();
        folder.addSubItem (f);
    }
    for (auto& file : index->filesIn (kind, folder.file))
    {
        auto* it = new Item (*this, Item::Type::file, file.getFileName());
        it->file = file;
        it->key = "file:" + file.getFullPathName();
        if (kind == lh::BrowserIndex::audio || kind == lh::BrowserIndex::samples)
            it->right = juce::File::descriptionOfSizeInBytes (file.getSize());
        folder.addSubItem (it);
    }
}

//==============================================================================
void BrowserView::itemMenu (Item& it)
{
    juce::PopupMenu m;
    const bool fav = it.key.isNotEmpty() && index->isFavourite (it.key);
    const bool isRoot = it.type == Item::Type::folder && index->getRoots().contains (it.file);
    if (it.type == Item::Type::file || it.type == Item::Type::plugin)
        m.addItem (1, u8 ("Prendre (comme un double-clic)"));
    if (it.type == Item::Type::file && juce::isPositiveAndBelow (lh::BrowserIndex::kindOf (it.file), 2))
    {
        m.addItem (2, u8 ("Écouter"));
        m.addItem (3, u8 ("Nouvelle piste sampler"));
        m.addItem (4, u8 ("Clip audio dans la playlist"));
        if (proc.getSession().getTrack (proc.getTrackId()) != nullptr)
            m.addItem (5, u8 ("Remplacer le sample de « ") + proc.getTrackId() + u8 (" »"));
    }
    if (it.key.isNotEmpty() && (it.type == Item::Type::file || it.type == Item::Type::plugin || it.type == Item::Type::folder))
        m.addItem (6, fav ? u8 ("Retirer des favoris") : u8 ("Ajouter aux favoris"));
    if (it.type == Item::Type::file || it.type == Item::Type::folder)
       #if JUCE_MAC
        m.addItem (7, "Afficher dans le Finder");
       #else
        m.addItem (7, u8 ("Afficher dans l'explorateur"));
       #endif
    if (isRoot) m.addItem (8, u8 ("Retirer ce dossier du Browser"));
    if (m.getNumItems() == 0) return;
    juce::Component::SafePointer<BrowserView> safe (this);
    const auto file = it.file;
    const auto plug = it.plugin;
    const auto key = it.key;
    const auto type = it.type;
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, file, plug, key, type] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe;
        juce::String err;
        if (r == 1) { if (type == Item::Type::plugin) self.activatePlugin (plug); else self.activateFile (file); }
        if (r == 2) self.proc.previewFile (file);
        if (r == 3) { self.proc.addSampleTrack (file, err); if (self.onShowWindow) self.onShowWindow ("rack"); }
        if (r == 4)
        {
            int lane = 0;
            for (auto& [id, c] : self.proc.getSession().getClips()) lane = juce::jmax (lane, c.lane + 1);
            self.proc.addAudioClip (file, lane, std::floor (self.proc.getDisplayBeat()), err);
            if (self.onShowWindow) self.onShowWindow ("playlist");
        }
        if (r == 5 && ! self.proc.setTrackSample (self.proc.getTrackId(), file, err) && err.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart",
                                                    u8 ("Cette piste n'a pas de sampler. Glisse le son sur le channel rack pour en créer une."));
        if (r == 6) self.index->toggleFavourite (key);
        if (r == 7) file.revealToUser();
        if (r == 8)
        {
            auto roots = self.index->getRoots();
            roots.removeFirstMatchingValue (file);
            self.index->setRoots (roots);
        }
        if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "localHeart", err);
    });
}

void BrowserView::addFolder()
{
    chooser = std::make_unique<juce::FileChooser> (u8 ("Ajouter un dossier au Browser"), juce::File::getSpecialLocation (juce::File::userMusicDirectory));
    juce::Component::SafePointer<BrowserView> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc)
    {
        const auto d = fc.getResult();
        if (safe == nullptr || ! d.isDirectory()) return;
        auto roots = safe->index->getRoots();
        roots.addIfNotAlreadyThere (d);
        safe->index->setRoots (roots);
    });
}

void BrowserView::showMainMenu()
{
    juce::PopupMenu m, folders;
    const auto roots = index->getRoots();
    for (int i = 0; i < roots.size(); ++i) folders.addItem (100 + i, u8 ("Retirer : ") + roots[i].getFullPathName());
    m.addItem (1, u8 ("Ajouter un dossier…"));
    m.addSubMenu (u8 ("Dossiers du Browser"), folders, ! roots.isEmpty());
    m.addItem (2, u8 ("Remettre les dossiers par défaut"));
    m.addItem (3, u8 ("Chercher à nouveau les fichiers"));
    m.addItem (4, u8 ("Arrêter l'écoute"), proc.isPreviewing());
    juce::Component::SafePointer<BrowserView> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuBtn), [safe, roots] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 1) safe->addFolder();
        if (r == 2) safe->index->setRoots (lh::BrowserIndex::defaultRoots());
        if (r == 3) safe->index->rescan();
        if (r == 4) safe->proc.stopPreview();
        if (r >= 100)
        {
            auto next = roots;
            next.remove (r - 100);
            safe->index->setRoots (next);
        }
        safe->repaint();
    });
}

//==============================================================================
void BrowserView::activateFile (const juce::File& f)
{
    juce::String err;
    const int k = lh::BrowserIndex::kindOf (f);
    proc.stopPreview();
    if (k == lh::BrowserIndex::samples)
    {
        proc.addSampleTrack (f, err);
        if (onShowWindow) onShowWindow ("rack");
    }
    else if (k == lh::BrowserIndex::audio)
    {
        int lane = 0;
        for (auto& [id, c] : proc.getSession().getClips()) lane = juce::jmax (lane, c.lane + 1);
        proc.addAudioClip (f, lane, std::floor (proc.getDisplayBeat()), err);
        if (onShowWindow) onShowWindow ("playlist");
    }
    else if (k == lh::BrowserIndex::midi) { if (onImportMidi) onImportMidi (f); }
    else if (k == lh::BrowserIndex::projects)
    {
        if (f.hasFileExtension ("lh4")) { if (onOpenProject) onOpenProject (f); }
        else err = u8 ("C'est un projet FL Studio : ouvre-le dans FL (Fichier > Ouvrir), puis ajoute localHeart dedans.");
    }
    else if (k == lh::BrowserIndex::presets)
    {
        if (onApplyPreset) onApplyPreset (f);
    }
    if (err.isNotEmpty()) juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "localHeart", err);
}

void BrowserView::activatePlugin (const juce::PluginDescription& d)
{
    if (d.isInstrument)
    {
        proc.addInstrumentTrack (d);
        if (onShowWindow) onShowWindow ("rack");
    }
    else if (onAddEffect) onAddEffect (d);
}
