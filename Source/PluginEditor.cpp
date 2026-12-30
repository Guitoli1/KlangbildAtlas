#include "PluginEditor.h"

using namespace vintage;
using atlas::EntryPtr;

namespace
{
juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
enum Sort { byName = 1, darkFirst, brightFirst, bodyFirst, likeA, starsFirst, fitBalanced, fitCutting, fitSoft, fitMix };
}

AtlasAudioProcessorEditor::AtlasAudioProcessorEditor (AtlasAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), display (p, lnf)
{
    setLookAndFeel (&lnf);

    setupButton (folderBtn, "Ordner", [this] { chooseFolder(); });
    folderBtn.setTooltip (u ("IR-Ordner wählen, Unterordner werden mitgelesen"));
    setupButton (tidyBtn, "", [this] { if (display.getMode() == atlas::Display::microphone) setMode (atlas::Display::curve); tidy.open(); });
    tidyBtn.setButtonText (u ("AUFRÄUMEN"));
    tidyBtn.setTooltip (u ("Doppelte und fast gleiche IRs finden und ausblenden"));
    setupButton (favBtn, "STERNE", [this] { kb::RatingFilter::choose (lnf, favBtn, filter, [this] (kb::RatingFilter f) { setFilter (f); }); });
    favBtn.setTooltip (u ("Nur zeigen, was du mit Sternen oder einer Notiz versehen hast"));
    addChildComponent (ratingPopup);
    IrLibrary::ratings().reload();
    setupButton (blindBtn, "Blindtest", [this] { blind.open(); });
    blindBtn.setTooltip (u ("Zwei bis vier IRs ohne Namen vergleichen und nur nach Gehör bewerten"));
    setupButton (prevBtn, "Vorige", [this] { step (-1); });
    setupButton (nextBtn, "", [this] { step (1); });
    nextBtn.setButtonText (u ("NÄCHSTE"));
    setupButton (exportBtn, "WAV sichern", [this] { exportIr(); });
    exportBtn.setTooltip (u ("Sichert genau die IR, die du gerade hörst, als neue Datei (24 Bit, Projekt-Samplerate)"));
    setupButton (resetBtn, "", [this] { resetEdits(); });
    resetBtn.setButtonText (u ("ZURÜCKSETZEN"));
    resetBtn.setTooltip (u ("Alle Bearbeitungen auf neutral stellen"));

    const char* modes[] = { "Kurve", "Impuls", "Karte", "Mikrofon" };
    for (int i = 0; i < 4; ++i)
        setupButton (modeBtns[(size_t) i], modes[i], [this, i] { setMode ((atlas::Display::Mode) i); });
    for (int s = 0; s < 2; ++s)
        setupButton (clearBtns[(size_t) s], "Leeren", [this, s] { proc.clearIr (s); });

    search.setTextToShowWhenEmpty (u ("Suchen …"), cream.withAlpha (0.45f));
    search.setFont (lnf.labelFontRegular (16.0f));
    search.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1d1814));
    search.setColour (juce::TextEditor::textColourId, cream);
    search.setColour (juce::TextEditor::outlineColourId, juce::Colours::black);
    search.setColour (juce::TextEditor::focusedOutlineColourId, gold);
    search.setColour (juce::CaretComponent::caretColourId, gold);
    search.setIndents (8, 6);
    search.onTextChange = [this] { updateRows(); };
    search.onEscapeKey = [this] { search.clear(); updateRows(); };
    addAndMakeVisible (search);

    sortBox.addItem ("Name", byName);
    sortBox.addItem ("Beste zuerst", starsFirst);
    sortBox.addItem (u ("Dunkel zuerst"), darkFirst);
    sortBox.addItem ("Hell zuerst", brightFirst);
    sortBox.addItem ("Bauchig zuerst", bodyFirst);
    sortBox.addItem (u ("Ähnlich wie A"), likeA);
    sortBox.addItem ("Passt zum Amp: ausgewogen", fitBalanced);
    sortBox.addItem ("Passt zum Amp: setzt sich durch", fitCutting);
    sortBox.addItem ("Passt zum Amp: rund und weich", fitSoft);
    sortBox.addItem ("Passt in den Mix", fitMix);
    sortBox.setSelectedId (byName, juce::dontSendNotification);
    sortBox.onChange = [this] { updateRows(); list.scrollToEnsureRowIsOnscreen (0); };
    addAndMakeVisible (sortBox);

    list.setRowHeight (42);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff15110e));
    list.getVerticalScrollBar().setColour (juce::ScrollBar::thumbColourId, gold.withAlpha (0.7f));
    list.addMouseListener (this, true);
    addAndMakeVisible (list);

    display.onPick = [this] (EntryPtr e) { pick (e); };
    addAndMakeVisible (display);
    micView.onAdd = [this] { addStation(); };
    micView.onFind = [this] { findSeries(); };
    micView.onSave = [this] { saveSeries(); };
    addChildComponent (micView);
    swapPanel.getSlotIr = [this] (int s, double& rate, juce::String& name) { return proc.slotIr (s, rate, name); };
    swapPanel.onSortByMix = [this] { sortBox.setSelectedId (fitMix, juce::sendNotificationSync); };
    swapPanel.onChange = [this, was = proc.getMix().name] () mutable
    {
        // neuer Song: gleich danach ordnen
        if (const auto& m = proc.getMix(); m.ok && m.name != was) sortBox.setSelectedId (fitMix, juce::dontSendNotification);
        was = proc.getMix().name;
        if (sortBox.getSelectedId() == fitMix) updateRows();
    };
    addAndMakeVisible (swapPanel);

    tidy.word = "IRs";
    tidy.hidden = &IrLibrary::hidden();
    tidy.getItems = [this]
    {
        tidyList.clear();
        std::vector<kb::TidyItem> r;
        for (auto& e : all)
        {
            if (e->stations > 0 || ! e->file.existsAsFile()) continue;
            tidyList.push_back (e);
            kb::TidyItem t;
            t.file = e->file; t.name = e->name; t.info = e->folder; t.curve = e->curve; t.bright = e->bright;
            t.colour = cream; t.favourite = IrLibrary::ratings().stars (e->file) >= 3;
            r.push_back (std::move (t));
        }
        return r;
    };
    tidy.getDistance = [this] { return [l = tidyList] (int a, int b) { return irtools::distance (l[(size_t) a]->curve, l[(size_t) b]->curve); }; };
    tidy.onAudition = [this] (const juce::File& f) { proc.loadIr (target, f); };
    tidy.onChanged = [this] { updateRows(); };
    addChildComponent (tidy);
    setupBlindTest();

    addKnob ("blend", "A / B");
    knobs.back()->slider.getProperties().set ("abScale", true);
    addKnob ("size", u ("BOXENGRÖSSE"));
    addKnob ("length", u ("LÄNGE"));
    addKnob ("lowcut", "LOW CUT");
    addKnob ("highcut", "HIGH CUT");
    addKnob ("out", "AUSGANG");
    setupSwitch (editSwitch, "edit", "BEARBEITET", "ORIGINAL");
    setupSwitch (minSwitch, "minphase", "MINIMAL", "NORMAL");
    setupSwitch (phaseSwitch, "phase_b", "GEDREHT", "NORMAL");

    addAndMakeVisible (vuLeft);
    addAndMakeVisible (vuRight);
    setTarget (0);
    setMode ((bool) proc.apvts.state.getProperty ("fahrtAn", false) ? atlas::Display::microphone : atlas::Display::curve);
    IrLibrary::hidden().reload();

    if (proc.library.getRoot() == juce::File())
        if (const juce::File f (IrLibrary::settings().getValue ("ordner")); f.isDirectory())
            proc.library.scan (f);

    setSize (1200, 800);
    refresh();
    startTimerHz (60);
}

AtlasAudioProcessorEditor::~AtlasAudioProcessorEditor()
{
    stopTimer();
    blind.finish();                                                  // mitten im Test geschlossen: alles wie vorher
    list.removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void AtlasAudioProcessorEditor::addKnob (const juce::String& id, const juce::String& name)
{
    auto k = std::make_unique<Knob>();
    k->name = name;
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    k->slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    k->slider.setMouseDragSensitivity (220);
    addAndMakeVisible (k->slider);
    k->attachment = std::make_unique<SliderAttachment> (proc.apvts, id, k->slider);
    if (auto* rp = proc.apvts.getParameter (id))
        k->slider.setDoubleClickReturnValue (true, rp->convertFrom0to1 (rp->getDefaultValue()));
    k->slider.onValueChange = [this] { display.repaint(); };
    knobs.push_back (std::move (k));
}

void AtlasAudioProcessorEditor::setupSwitch (juce::ToggleButton& b, const juce::String& id, const juce::String& on, const juce::String& off)
{
    b.setButtonText ("x");
    b.getProperties().set ("onText", on);
    b.getProperties().set ("offText", off);
    b.getProperties().set ("lamp", (int) lampAmber.getARGB());
    addAndMakeVisible (b);
    attachments.push_back (std::make_unique<ButtonAttachment> (proc.apvts, id, b));
}

void AtlasAudioProcessorEditor::setupButton (juce::TextButton& b, const juce::String& text, std::function<void()> f)
{
    b.setButtonText (text);
    b.getProperties().set ("noLamp", true);
    b.setColour (juce::TextButton::buttonOnColourId, gold);
    b.onClick = std::move (f);
    addAndMakeVisible (b);
}

void AtlasAudioProcessorEditor::setMode (atlas::Display::Mode m)
{
    display.setMode (m);
    display.setVisible (m != atlas::Display::microphone);
    micView.setVisible (m == atlas::Display::microphone);
    proc.setMicMode (m == atlas::Display::microphone);
    for (int i = 0; i < 4; ++i) modeBtns[(size_t) i].setToggleState (i == (int) m, juce::dontSendNotification);
    repaint();
}

void AtlasAudioProcessorEditor::setTarget (int s) { target = s; repaint(); list.repaint(); }

//==============================================================================
void AtlasAudioProcessorEditor::chooseFolder()
{
    auto start = proc.library.getRoot();
    if (! start.isDirectory()) start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> (u ("Ordner mit deinen IRs wählen"), start);
    juce::Component::SafePointer<AtlasAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe] (const juce::FileChooser& fc) { if (safe != nullptr && fc.getResult().isDirectory()) safe->setFolder (fc.getResult()); });
}

void AtlasAudioProcessorEditor::setFolder (const juce::File& f)
{
    IrLibrary::settings().setValue ("ordner", f.getFullPathName());
    IrLibrary::settings().saveIfNeeded();
    proc.library.scan (f);
}

void AtlasAudioProcessorEditor::exportIr()
{
    proc.updateNow();
    if (view.ir.empty()) { status = "Erst eine IR laden"; statusTicks = 240; repaint (infoArea); return; }
    juce::String name = view.slot[0].loaded ? view.slot[0].name : view.slot[1].name;
    if (view.slot[0].loaded && view.slot[1].loaded) name << " + " << view.slot[1].name;
    const auto dir = proc.library.getRoot().isDirectory() ? proc.library.getRoot() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Neue IR sichern", dir.getChildFile (juce::File::createLegalFileName (name + (view.swapping ? " statt " + proc.getOldBox().name : juce::String()) + " (Atlas).wav")), "*.wav");
    juce::Component::SafePointer<AtlasAudioProcessorEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                              const auto f = fc.getResult().withFileExtension ("wav");
                              safe->status = safe->proc.exportWav (f) ? "Gesichert: " + f.getFileName() : juce::String ("Sichern fehlgeschlagen: ") + f.getFileName();
                              safe->statusTicks = 360;
                              if (f.isAChildOf (safe->proc.library.getRoot())) safe->proc.library.scan (safe->proc.library.getRoot());
                              safe->repaint();
                          });
}

//==============================================================================
void AtlasAudioProcessorEditor::say (const juce::String& s) { status = s; statusTicks = 420; repaint (infoArea); }

void AtlasAudioProcessorEditor::openSeries (const juce::File& f)
{
    mic::Series s;
    if (! mic::Series::load (f, s)) { say ("Nicht lesbar: " + f.getFileName()); return; }
    proc.setSeries (std::move (s));
    setMode (atlas::Display::microphone);
}

void AtlasAudioProcessorEditor::addStation()
{
    proc.updateNow();
    const auto v = proc.getView();
    if (v.ir.empty()) { say ("Erst eine IR in Fach A laden"); return; }
    juce::String name = v.slot[0].loaded ? v.slot[0].name : v.slot[1].name;
    if (v.slot[0].loaded && v.slot[1].loaded) name << " + " << v.slot[1].name;
    auto s = proc.getSeries();
    if ((int) s.stations.size() >= mic::maxStations) return;
    s.stations.push_back (mic::makeStation (name, v.ir, v.rate));
    proc.setSeries (std::move (s));
}

// Weitere Mikrofonstellungen derselben Box: gleicher Ordner, und der Name unterscheidet sich nur an einer Stelle.
// Gibt es das nicht, zählen alle IRs des Ordners, die ähnlich genug klingen, um dieselbe Box zu sein.
void AtlasAudioProcessorEditor::findSeries()
{
    const auto& a = view.slot[0];
    if (! a.loaded) { say (u ("Erst eine IR aus der Reihe in Fach A laden")); return; }
    auto split = [] (const juce::String& n)
    {
        juce::StringArray t; juce::String part; int kind = -1;
        for (auto c : n)
        {
            const int k = juce::CharacterFunctions::isDigit (c) ? 0 : juce::CharacterFunctions::isLetter (c) ? 1 : 2;
            if (k != kind && part.isNotEmpty()) { t.add (part); part.clear(); }
            kind = k; part << juce::String::charToString (c);
        }
        if (part.isNotEmpty()) t.add (part);
        return t;
    };
    std::vector<EntryPtr> same, best;
    for (auto& e : all) if (e->stations == 0 && e->file.getParentDirectory() == a.file.getParentDirectory()) same.push_back (e);
    const auto own = split (a.file.getFileNameWithoutExtension());
    for (int k = 0; k < own.size(); ++k)
    {
        std::vector<EntryPtr> hit;
        for (auto& e : same)
        {
            const auto t = split (e->name);
            bool ok = t.size() == own.size();
            for (int i = 0; ok && i < t.size(); ++i) ok = i == k || t[i].equalsIgnoreCase (own[i]);
            if (ok) hit.push_back (e);
        }
        if (hit.size() > best.size()) best = hit;
    }
    if (best.size() < 3)
    {
        best.clear();
        for (auto& e : same) if (irtools::distance (e->curve, a.curve) < 6.0f) best.push_back (e);
    }
    std::sort (best.begin(), best.end(), [] (const EntryPtr& x, const EntryPtr& y) { return x->bright > y->bright; });
    // praktisch gleiche Stellungen nur einmal, dann höchstens acht, gleichmäßig verteilt
    std::vector<EntryPtr> pick;
    for (auto& e : best) { bool twin = false; for (auto& p : pick) twin = twin || irtools::distance (p->curve, e->curve) < 0.4f; if (! twin) pick.push_back (e); }
    if (pick.size() < 2) { say (u ("Keine Reihe gefunden. Leg die Stellungen mit STATION DAZU von Hand an")); return; }
    if ((int) pick.size() > mic::maxStations)
    {
        std::vector<EntryPtr> p;
        for (int i = 0; i < mic::maxStations; ++i) p.push_back (pick[(size_t) juce::roundToInt ((double) i * (double) (pick.size() - 1) / (mic::maxStations - 1))]);
        pick = p;
    }
    mic::Series s;
    for (auto& e : pick)
    {
        irtools::Buf m; double r = 48000;
        if (IrLibrary::read (e->file, m, r)) s.stations.push_back (mic::makeStation (e->name, m, r));
    }
    if (s.stations.size() < 2) { say ("Dateien nicht lesbar"); return; }
    s.name = a.file.getParentDirectory().getFileName();
    const int n = (int) s.stations.size();
    proc.setSeries (std::move (s));
    say (juce::String (n) + u (" Stellungen gefunden, von hell nach dunkel geordnet"));
}

void AtlasAudioProcessorEditor::saveSeries()
{
    auto s = proc.getSeries();
    if (s.stations.size() < 2) { say (u ("Eine Fahrt braucht mindestens zwei Stationen")); return; }
    const auto dir = proc.library.getRoot().isDirectory() ? proc.library.getRoot() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Mikrofonfahrt sichern", dir.getChildFile (juce::File::createLegalFileName ((s.name.isNotEmpty() ? s.name : s.stations[0].name) + " Mikrofonfahrt.kbmic")), "*.kbmic");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe = juce::Component::SafePointer<AtlasAudioProcessorEditor> (this), s] (const juce::FileChooser& fc) mutable
                          {
                              if (safe == nullptr || fc.getResult() == juce::File()) return;
                              const auto f = fc.getResult().withFileExtension ("kbmic");
                              s.name = f.getFileNameWithoutExtension();
                              safe->say (s.save (f) ? "Gesichert: " + f.getFileName() + u (". In Box oder Kanalzug laden") : "Sichern fehlgeschlagen: " + f.getFileName());
                              if (f.isAChildOf (safe->proc.library.getRoot())) safe->proc.library.scan (safe->proc.library.getRoot());
                          });
}

void AtlasAudioProcessorEditor::resetEdits()
{
    juce::StringArray ids { "size", "length", "lowcut", "highcut", "minphase" };
    for (int b = 0; b < AtlasAudioProcessor::numBands; ++b)
        for (auto* w : { "freq", "gain", "q" }) ids.add (AtlasAudioProcessor::bandId (b, w));
    for (auto& id : ids)
    {
        auto* p = proc.apvts.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
    display.repaint();
}

//==============================================================================
void AtlasAudioProcessorEditor::updateRows()
{
    hiddenCount = 0;
    const auto words = juce::StringArray::fromTokens (search.getText().trim(), true);
    rows.clear();
    for (auto& e : all)
    {
        if (IrLibrary::hidden().has (e->file)) { ++hiddenCount; continue; }
        const auto& rating = IrLibrary::ratings().get (e->file);
        if (! filter.passes (rating)) continue;
        const auto hay = e->folder + " " + e->name + " " + rating.note;
        bool ok = true;
        for (auto& w : words) ok = ok && hay.containsIgnoreCase (w.unquoted());
        if (ok) rows.push_back (e);
    }
    auto sortBy = [this] (auto key) { std::stable_sort (rows.begin(), rows.end(), [&] (const EntryPtr& a, const EntryPtr& b) { return key (*a) < key (*b); }); };
    std::sort (rows.begin(), rows.end(), [] (const EntryPtr& a, const EntryPtr& b)
               { const int c = a->name.compareNatural (b->name); return c != 0 ? c < 0 : a->file.getFullPathName() < b->file.getFullPathName(); });
    display.dotColour = nullptr;
    const int mode = sortBox.getSelectedId();
    judge.reset();
    if (mode >= fitBalanced)
    {
        const bool known = findAmp(), byMix = mode == fitMix;
        if (byMix && proc.getMix().ok)
        {
            std::vector<const irtools::Curve*> c;
            for (auto& e : rows) c.push_back (&e->curve);
            judge = std::make_unique<mixfit::Judge> (proc.getMix(), proc.beforeBox (known ? &ampCurve : nullptr), c);
        }
        if (byMix ? judge != nullptr : known)
        {
            std::map<juce::String, float> fit;
            std::vector<float> devs;
            const auto tone = known ? ampCurve : mixfit::averageAmp();
            for (auto& e : rows)
            {
                float d = boxfit::deviation (tone, e->curve, byMix ? boxfit::balanced : mode - fitBalanced);
                if (byMix) d = judge->rate (e->curve, d);
                fit[e->file.getFullPathName()] = d; devs.push_back (d);
            }
            sortBy ([&fit] (const IrEntry& e) { return fit[e.file.getFullPathName()]; });
            std::sort (devs.begin(), devs.end());
            auto limit = [&devs] (double part) { return devs.empty() ? 0.0f : devs[(size_t) juce::jmin ((double) devs.size() - 1.0, part * (double) devs.size())]; };
            // Rang in der eigenen Sammlung: grün = beste 5 %, gelb = beste 25 %, der Rest wird blasser
            display.dotColour = [fit, a = limit (0.05), b = limit (0.25), c = limit (0.5)] (const IrEntry& e)
            {
                const auto it = fit.find (e.file.getFullPathName());
                const float d = it != fit.end() ? it->second : 99.0f;
                return d <= a ? juce::Colour (0xff9ddc62) : d <= b ? juce::Colour (0xffd8d060) : d <= c ? juce::Colour (0xff9a8058) : juce::Colour (0xff5f5248);
            };
            status = byMix ? u ("Oben: füllt die Lücken in „") + proc.getMix().name + u ("“ am besten")
                   : ampHasCab ? u ("In „") + amp.getFileNameWithoutExtension() + u ("“ steckt schon eine Box") : u ("Passend zu: ") + amp.getFileNameWithoutExtension();
        }
        else if (byMix) status = u ("Erst oben den Song ohne Gitarre hören oder laden");
        else status = u ("Amp unbekannt: erst in Kompass, Duo oder Kanalzug einen Amp aus der Karte laden");
        statusTicks = 600;
    }
    switch (mode)
    {
        case starsFirst:  sortBy ([] (const IrEntry& e) { return -IrLibrary::ratings().stars (e.file); }); break;
        case darkFirst:   sortBy ([] (const IrEntry& e) { return e.bright; }); break;
        case brightFirst: sortBy ([] (const IrEntry& e) { return -e.bright; }); break;
        case bodyFirst:   sortBy ([] (const IrEntry& e) { return -e.body; }); break;
        case likeA:       if (view.slot[0].loaded) sortBy ([this] (const IrEntry& e) { return irtools::distance (e.curve, view.slot[0].curve); }); break;
        default: break;
    }
    list.updateContent();
    list.repaint();
    updateMixView();
    display.setEntries (rows);
    repaint();
}

void AtlasAudioProcessorEditor::updateMixView()
{
    if (judge == nullptr) { display.setMix ({}, {}); return; }
    display.setMix (judge->songCurve(), view.ir.empty() ? std::optional<irtools::Curve>() : judge->guitar (view.curve));
}

bool AtlasAudioProcessorEditor::findAmp()
{
    amp = kompass::lastAmp();
    kompass::Cache::Item it;
    auto& c = kompass::Cache::get();
    if (! amp.existsAsFile()) return false;
    if (! c.find (amp, it)) { c.refresh(); if (! c.find (amp, it)) return false; }
    if (it.broken) return false;
    ampCurve = it.m.loud;
    ampHasCab = it.m.cab > 0.5f;
    return true;
}

void AtlasAudioProcessorEditor::pick (int row) { if (juce::isPositiveAndBelow (row, (int) rows.size())) pick (rows[(size_t) row]); }
void AtlasAudioProcessorEditor::pick (EntryPtr e) { if (e->stations > 0) openSeries (e->file); else proc.loadIr (target, e->file); }

void AtlasAudioProcessorEditor::step (int delta)
{
    if (rows.empty()) return;
    int cur = delta > 0 ? -1 : (int) rows.size();
    for (size_t i = 0; i < rows.size(); ++i)
        if (view.slot[(size_t) target].loaded && rows[i]->file == view.slot[(size_t) target].file) cur = (int) i;
    const int next = juce::jlimit (0, (int) rows.size() - 1, cur + delta);
    pick (next);
    list.scrollToEnsureRowIsOnscreen (next);
}

void AtlasAudioProcessorEditor::rate (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    const auto at = list.getRowPosition (row, true).translated (list.getX(), list.getY());
    ratingPopup.open (IrLibrary::ratings(), rows[(size_t) row]->file, rows[(size_t) row]->name, { at.getX() + 34, at.getY() - 20 },
                      [this] { if (filter.isOn() || sortBox.getSelectedId() == starsFirst) updateRows(); else { list.repaint(); display.repaint(); } });
}

kb::BlindItem AtlasAudioProcessorEditor::blindItem (const EntryPtr& e) const { return { e->file, e->name, e->folder, gold, e->curve }; }
void AtlasAudioProcessorEditor::updateBlindButton()
{
    const int n = blind.numPicks();
    blindBtn.setButtonText (n > 0 ? "BLINDTEST " + juce::String (n) : juce::String ("BLINDTEST"));
    blindBtn.setToggleState (n > 0, juce::dontSendNotification);
}

void AtlasAudioProcessorEditor::setupBlindTest()
{
    blind.word = "IRs";
    blind.ratings = &IrLibrary::ratings();
    blind.onPicksChanged = [this] { updateBlindButton(); updateRows(); };
    blind.propose = [this] (kb::BlindTest::Source source, int count, juce::String& problem)
    {
        refresh();
        const auto& a = view.slot[0];
        std::vector<EntryPtr> list;
        for (auto& e : source == kb::BlindTest::random ? rows : all)
        {
            if (! e->file.existsAsFile() || e->stations > 0 || IrLibrary::hidden().has (e->file)) continue;
            if (source == kb::BlindTest::favourites && IrLibrary::ratings().stars (e->file) == 0) continue;
            list.push_back (e);
        }
        std::vector<kb::BlindItem> r;
        if (source == kb::BlindTest::similar && ! a.loaded) { problem = u ("Lade erst eine IR in Fach A"); return r; }
        if (list.size() < 2) { problem = source == kb::BlindTest::favourites ? u ("Vergib erst ein paar Sterne, dann treten deine Lieblinge an") : u ("Dafür stehen zu wenige in der Liste"); return r; }

        std::vector<int> order ((size_t) list.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int) i;
        juce::Random rng { juce::Time::currentTimeMillis() };
        for (size_t i = order.size() - 1; i > 0; --i) std::swap (order[i], order[(size_t) rng.nextInt ((int) i + 1)]);
        const auto apart = [&list] (int x, int y) { return irtools::distance (list[(size_t) x]->curve, list[(size_t) y]->curve); };
        if (source == kb::BlindTest::favourites)
            std::stable_sort (order.begin(), order.end(), [&] (int x, int y) { return IrLibrary::ratings().stars (list[(size_t) x]->file) > IrLibrary::ratings().stars (list[(size_t) y]->file); });
        if (source == kb::BlindTest::similar)
        {
            int own = -1;
            for (size_t i = 0; i < list.size(); ++i) if (list[i]->file == a.file) own = (int) i;
            if (own < 0) { problem = u ("A liegt nicht in der Sammlung"); return r; }
            std::stable_sort (order.begin(), order.end(), [&] (int x, int y) { return (x == own ? -1.0f : apart (own, x)) < (y == own ? -1.0f : apart (own, y)); });
        }
        for (int i : kb::pickDistinct (order, count, 0.8f, apart)) r.push_back (blindItem (list[(size_t) i]));
        return r;
    };
    blind.onBegin = [this]
    {
        refresh();
        for (size_t s = 0; s < 2; ++s) blindBefore[s] = view.slot[s].loaded ? view.slot[s].file : juce::File();
        blindMode = (int) display.getMode();
        if (blindMode == atlas::Display::microphone) setMode (atlas::Display::curve);
        proc.clearIr (1);
    };
    blind.onEnd = [this]
    {
        for (int s = 0; s < 2; ++s)
            if (blindBefore[(size_t) s] != juce::File()) proc.loadIr (s, blindBefore[(size_t) s]); else proc.clearIr (s);
        setMode ((atlas::Display::Mode) blindMode);
        setTarget (0);
    };
    blind.onPlay = [this] (const juce::File& f) { proc.loadIr (0, f); };
    blind.onChoose = [this] (const juce::File& f) { proc.loadIr (0, f); };
    addChildComponent (blind);
    updateBlindButton();
}

void AtlasAudioProcessorEditor::setFilter (kb::RatingFilter f)
{
    filter = f;
    favBtn.setButtonText (f.text());
    favBtn.setToggleState (f.isOn(), juce::dontSendNotification);
    updateRows();
}

void AtlasAudioProcessorEditor::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    if (e.mods.isPopupMenu()) { rowMenu (row); return; }
    if (e.x < 30) { rate (row); return; }
    pick (row);
}

void AtlasAudioProcessorEditor::rowMenu (int row)
{
    juce::PopupMenu m; m.setLookAndFeel (&lnf);
    const auto e = rows[(size_t) row];
    if (e->stations > 0) m.addItem (4, u ("Mikrofonfahrt öffnen"));
    else { m.addItem (1, "In Fach A laden"); m.addItem (2, "In Fach B laden"); m.addItem (7, blind.isPicked (e->file) ? "Aus dem Blindtest nehmen" : "In den Blindtest"); }
    m.addSeparator();
    m.addItem (6, u ("Sterne und Notiz …"));
    m.addItem (3, "Im Finder zeigen");
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<AtlasAudioProcessorEditor> (this), e] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1 || r == 2) safe->proc.loadIr (r - 1, e->file);
        if (r == 3) e->file.revealToUser();
        if (r == 4) safe->openSeries (e->file);
        if (r == 6) for (int i = 0; i < (int) safe->rows.size(); ++i) if (safe->rows[(size_t) i]->file == e->file) { safe->rate (i); break; }
        if (r == 7 && ! safe->blind.toggle (safe->blindItem (e))) safe->say (u ("Mehr als vier passen nicht in einen Blindtest"));
    });
}

void AtlasAudioProcessorEditor::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size())) return;
    const auto& e = *rows[(size_t) row];
    const bool isA = view.slot[0].loaded && view.slot[0].file == e.file, isB = view.slot[1].loaded && view.slot[1].file == e.file;
    const auto mark = isA ? atlas::colourA : atlas::colourB;
    if (isA || isB) { g.setColour (mark.withAlpha (0.20f)); g.fillRect (0, 0, w, h); }
    g.setColour (cream.withAlpha (0.08f));
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);

    const auto& rating = IrLibrary::ratings().get (e.file);
    kb::paintRating (g, lnf, { 16.0f, (float) h * 0.5f }, rating);

    // Kleine Kurve, 60 Hz – 12 kHz
    const juce::Rectangle<float> mini ((float) w - 88.0f, 5.0f, 80.0f, (float) h - 11.0f);
    juce::Path p;
    bool first = true;
    for (int i = 0; i < irtools::numPoints; i += 2)
    {
        const double f = irtools::pointFreq (i);
        if (f < 60 || f > 12000) continue;
        const float x = mini.getX() + mini.getWidth() * (float) (std::log (f / 60.0) / std::log (200.0));
        const float y = mini.getY() + mini.getHeight() * (10.0f - juce::jlimit (-26.0f, 10.0f, e.curve[(size_t) i])) / 36.0f;
        if (first) p.startNewSubPath (x, y); else p.lineTo (x, y);
        first = false;
    }
    g.setColour (isA || isB ? mark : cream.withAlpha (0.75f));
    g.strokePath (p, juce::PathStrokeType (1.4f));

    const int tx = 32, tw = w - 88 - tx - 8;
    g.setColour (cream);
    g.setFont (lnf.labelFontRegular (15.0f));
    g.drawText ((isA ? "A  " : isB ? "B  " : "") + e.name, tx, 3, tw, 20, juce::Justification::centredLeft, true);
    const auto extra = rating.note.isNotEmpty() ? rating.note : e.folder;
    g.setColour (rating.note.isNotEmpty() ? gold : cream.withAlpha (0.5f));
    g.setFont (lnf.labelFontRegular (12.0f));
    g.drawText (juce::String (juce::roundToInt (e.ms)) + " ms" + (extra.isNotEmpty() ? u ("  ·  ") + extra : juce::String()), tx, 21, tw, 16, juce::Justification::centredLeft, true);
}

// Zeile unter der Maus: ihre Kurve gestrichelt im Sichtfenster zeigen
void AtlasAudioProcessorEditor::mouseMove (const juce::MouseEvent& e)
{
    if (e.eventComponent == this || ! list.isParentOf (e.eventComponent)) return;
    const auto p = e.getEventRelativeTo (&list).getPosition();
    const int r = list.getRowContainingPosition (p.x, p.y);
    display.setPreview (juce::isPositiveAndBelow (r, (int) rows.size()) ? rows[(size_t) r] : nullptr);
}
void AtlasAudioProcessorEditor::mouseExit (const juce::MouseEvent& e) { if (e.eventComponent != this) display.setPreview (nullptr); }

void AtlasAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent != this) return;
    for (int s = 0; s < 2; ++s)
        if (plates[(size_t) s].contains (e.getPosition())) setTarget (s);
}

//==============================================================================
void AtlasAudioProcessorEditor::refresh()
{
    const bool scanning = proc.library.isScanning();
    if (const int v = proc.library.version.load(); v != libVersion || scanning != wasScanning)
    {
        libVersion = v; wasScanning = scanning;
        all = proc.library.snapshot();
        updateRows();
    }
    if (const int v = proc.viewVersion.load(); v != viewVersion)
    {
        viewVersion = v;
        const auto oldA = view.slot[0].file;
        view = proc.getView();
        display.setView (view);
        updateMixView();
        if (sortBox.getSelectedId() == likeA && oldA != view.slot[0].file && target == 1) updateRows();
        list.repaint();
        repaint();
    }
}

void AtlasAudioProcessorEditor::timerCallback()
{
    vuLeft.update (proc.vuL.load(), proc.meterL.exchange (0.0f), 1.0f / 60.0f);
    vuRight.update (proc.vuR.load(), proc.meterR.exchange (0.0f), 1.0f / 60.0f);
    refresh();
    if (statusTicks > 0 && --statusTicks == 0) { status = {}; repaint (infoArea); }
}

bool AtlasAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).isDirectory() || IrLibrary::isIrFile (juce::File (f)) || juce::File (f).hasFileExtension ("mp3;m4a;caf")) return true;
    return false;
}

void AtlasAudioProcessorEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    int s = target;
    for (int i = 0; i < 2; ++i) if (plates[(size_t) i].contains (x, y)) s = i;
    int n = 0;
    for (auto& path : files)
    {
        const juce::File f (path);
        if (f.isDirectory()) { setFolder (f); return; }
        if (mic::isSeriesFile (f)) { openSeries (f); return; }
        // Ein ganzer Song auf der Mix-Hälfte oder überhaupt eine lange Datei: der Mix, nicht eine IR
        const auto local = swapPanel.getLocalPoint (this, juce::Point<int> (x, y));
        if ((swapPanel.getLocalBounds().contains (local) && swapPanel.isMixSide (local)) || f.hasFileExtension ("mp3;m4a;caf")) { proc.readMix (f); return; }
        if (IrLibrary::isIrFile (f) && n++ < 2) { proc.loadIr (s, f); s = 1 - s; }
    }
}

//==============================================================================
void AtlasAudioProcessorEditor::renderTextures()
{
    tolexImage = juce::Image (juce::Image::RGB, juce::jmax (1, getWidth()), juce::jmax (1, getHeight()), false);
    {
        juce::Image::BitmapData data (tolexImage, juce::Image::BitmapData::writeOnly);
        juce::Random rnd (7);
        for (int y = 0; y < tolexImage.getHeight(); ++y)
            for (int x = 0; x < tolexImage.getWidth(); ++x)
            {
                const int n = rnd.nextInt (13) - 6 + (((x + y) % 4 == 0 || (x - y + 4096) % 4 == 0) ? -5 : 0);
                data.setPixelColour (x, y, juce::Colour ((juce::uint8) (34 + n), (juce::uint8) (28 + n), (juce::uint8) (24 + n)));
            }
    }
    faceplateImage = juce::Image (juce::Image::ARGB, faceplate.getWidth(), faceplate.getHeight(), true);
    juce::Graphics g (faceplateImage);
    const auto r = faceplateImage.getBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (cream.brighter (0.06f), 0, 0, creamDark, 0, r.getHeight(), false));
    g.fillRoundedRectangle (r, 6.0f);
    juce::Random rnd (3);
    for (int y = 0; y < faceplate.getHeight(); ++y)
    {
        g.setColour ((rnd.nextBool() ? juce::Colours::white : juce::Colour (0xff6b5534)).withAlpha (0.015f + rnd.nextFloat() * 0.035f));
        g.drawHorizontalLine (y, 0.0f, r.getWidth());
    }
    g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, r.getCentreX(), r.getCentreY(), juce::Colour (0x30694a1c), 0, 0, true));
    g.fillRoundedRectangle (r, 6.0f);
}

void AtlasAudioProcessorEditor::drawEngraved (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Font f, juce::Justification j)
{
    g.setFont (f);
    g.setColour (juce::Colours::white.withAlpha (0.55f));
    g.drawText (text, r.translated (0.0f, 1.0f), j);
    g.setColour (ink);
    g.drawText (text, r, j);
}

void AtlasAudioProcessorEditor::drawPlate (juce::Graphics& g, int s)
{
    const auto r = plates[(size_t) s].toFloat();
    const auto& si = view.slot[(size_t) s];
    const bool sel = s == target;
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRoundedRectangle (r.translated (1.0f, 2.0f), 4.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c2520), 0, r.getY(), juce::Colour (0xff120f0c), 0, r.getBottom(), false));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (sel ? gold : juce::Colours::black);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, sel ? 2.4f : 1.0f);
    VintageLookAndFeel::drawJewel (g, juce::Rectangle<float> (20, 20).withCentre ({ r.getX() + 20.0f, r.getCentreY() }), s == 0 ? lampRed : lampGreen, si.loaded);

    auto t = r.withTrimmedLeft (40.0f).withTrimmedRight (88.0f);
    g.setColour (logo.withAlpha (si.loaded ? 1.0f : 0.5f));
    g.setFont (lnf.labelFont (16.0f, 0.02f));
    g.drawFittedText (juce::String (s == 0 ? "A   " : "B   ") + (si.loaded ? si.name : juce::String ("keine IR")), t.removeFromTop (26.0f).withTrimmedTop (4.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
    g.setFont (lnf.labelFontRegular (12.5f));
    g.setColour (si.error.isNotEmpty() ? atlas::colourA : logo.withAlpha (0.6f));
    g.drawText (si.error.isNotEmpty() ? si.error : (sel ? u ("Auswahl lädt hierher") + (si.loaded ? u ("  ·  ") + si.details : juce::String())
                                                          : (si.loaded ? si.details : u ("Zum Wählen anklicken"))), t.withTrimmedBottom (3.0f), juce::Justification::centredLeft);
}

void AtlasAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.drawImageAt (tolexImage, 0, 0);
    const auto scriptF = lnf.scriptFont (64.0f);
    const juce::Rectangle<float> logoArea (40.0f, 8.0f, 400.0f, 84.0f);
    g.setFont (scriptF);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawText ("Klangbild", logoArea.translated (2.0f, 3.0f), juce::Justification::centredLeft);
    g.setColour (logo);
    g.drawText ("Klangbild", logoArea, juce::Justification::centredLeft);
    const float sw = (float) juce::GlyphArrangement::getStringWidthInt (scriptF, "Klangbild");
    g.setColour (gold);
    g.setFont (lnf.labelFont (26.0f, 0.35f));
    g.drawText ("ATLAS", juce::Rectangle<float> (logoArea.getX() + sw + 14.0f, 38.0f, 180.0f, 40.0f), juce::Justification::centredLeft);
    g.setColour (logo.withAlpha (0.55f));
    g.setFont (lnf.labelFont (12.0f, 0.3f));
    g.drawText (u ("IR-SAMMLUNG SEHEN · WÄHLEN · FORMEN"), juce::Rectangle<float> (44.0f, 96.0f, 460.0f, 16.0f), juce::Justification::centredLeft);

    const auto fp = faceplate.toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (fp.expanded (4.0f).translated (0, 2.0f), 9.0f);
    g.setGradientFill (juce::ColourGradient (gold.brighter (0.3f), 0, fp.getY(), gold.darker (0.6f), 0, fp.getBottom(), false));
    g.fillRoundedRectangle (fp.expanded (3.0f), 8.0f);
    g.drawImageAt (faceplateImage, faceplate.getX(), faceplate.getY());
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (fp, 6.0f, 1.0f);
    for (auto [x, y, a] : { std::tuple { fp.getX() + 11.0f, fp.getY() + 11.0f, 0.4f }, std::tuple { fp.getRight() - 11.0f, fp.getY() + 11.0f, 1.3f },
                            std::tuple { fp.getX() + 11.0f, fp.getBottom() - 11.0f, 2.2f }, std::tuple { fp.getRight() - 11.0f, fp.getBottom() - 11.0f, 0.9f } })
        VintageLookAndFeel::drawScrew (g, { x, y }, 5.0f, a);

    drawEngraved (g, "BIBLIOTHEK", libArea.toFloat().withHeight (32.0f), lnf.labelFont (18.0f, 0.2f), juce::Justification::centredLeft);
    const float dx = (float) (libArea.getRight() + workArea.getX()) * 0.5f;
    g.setColour (ink.withAlpha (0.35f));
    g.drawVerticalLine ((int) dx, (float) libArea.getY(), (float) libArea.getBottom());
    g.setColour (juce::Colours::white.withAlpha (0.45f));
    g.drawVerticalLine ((int) dx + 1, (float) libArea.getY(), (float) libArea.getBottom());

    juce::String count;
    if (proc.library.getRoot() == juce::File()) count = u ("Wähle einen Ordner oder zieh ihn hierher");
    else if (proc.library.isScanning())         count = "Lese " + juce::String (proc.library.done.load()) + " von " + juce::String (proc.library.total.load()) + u (" …");
    else
    {
        const int n = (int) all.size() - hiddenCount;
        count = juce::String ((int) rows.size()) + ((int) rows.size() != n ? " von " + juce::String (n) : juce::String()) + " IRs";
        if (hiddenCount > 0) count << u (" · ") << hiddenCount << " ausgeblendet";
        if (proc.library.skipped > 0) count << u (" · ") << proc.library.skipped.load() << u (" übersprungen (zu lang oder nicht lesbar)");
    }
    g.setColour (ink);
    g.setFont (lnf.labelFontRegular (13.0f));
    g.drawFittedText (count, countArea, juce::Justification::centredLeft, 1, 0.8f);

    for (int s = 0; s < 2; ++s) drawPlate (g, s);

    juce::String info = status;
    if (info.isEmpty())
        switch (display.getMode())
        {
            case atlas::Display::map:     info = u ("Punkt anklicken: lädt in das gewählte Fach"); break;
            case atlas::Display::microphone: info = u ("Mikrofon ziehen · Rechtsklick auf eine Station: verschieben, entfernen"); break;
            case atlas::Display::impulse: info = u ("Goldene Linie ziehen: IR kürzen"); break;
            case atlas::Display::curve:
            default:                      info = view.alignment.isNotEmpty() ? view.alignment : u ("Punkte ziehen · Mausrad: Güte · Doppelklick: neutral"); break;
        }
    g.setColour (ink);
    g.drawFittedText (info, infoArea, juce::Justification::centredRight, 1, 0.8f);

    for (auto& k : knobs)
    {
        const auto sb = k->slider.getBounds().toFloat();
        drawEngraved (g, k->name, { sb.getX() - 10.0f, sb.getBottom() - 4.0f, sb.getWidth() + 20.0f, 18.0f }, lnf.labelFont (13.0f, 0.1f), juce::Justification::centred);
        g.setColour (inkLight.darker (0.3f));
        g.setFont (lnf.labelFontRegular (12.5f));
        g.drawText (k->slider.getTextFromValue (k->slider.getValue()), juce::Rectangle<float> (sb.getX(), sb.getBottom() + 13.0f, sb.getWidth(), 15.0f), juce::Justification::centred);
    }
    const std::pair<juce::ToggleButton*, const char*> sws[] = { { &editSwitch, "KLANG" }, { &minSwitch, "PHASE" }, { &phaseSwitch, "PHASE B" } };
    for (auto& [b, name] : sws)
        drawEngraved (g, name, b->getBounds().toFloat().withWidth (62.0f).translated (-62.0f, 0.0f), lnf.labelFont (12.0f, 0.08f), juce::Justification::centredLeft);
}

void AtlasAudioProcessorEditor::resized()
{
    const int W = getWidth();
    vuRight.setBounds (W - 36 - 200, 14, 200, 122);
    vuLeft.setBounds (W - 36 - 416, 14, 200, 122);
    swapPanel.setBounds (344, 6, 396, 138);
    faceplate = { 24, 152, W - 48, getHeight() - 170 };
    auto inner = faceplate.reduced (24, 16);
    libArea = inner.removeFromLeft (310);
    inner.removeFromLeft (28);
    workArea = inner;

    auto l = libArea;
    auto head = l.removeFromTop (34);
    folderBtn.setBounds (head.removeFromRight (84));
    head.removeFromRight (6);
    tidyBtn.setBounds (head.removeFromRight (100));
    l.removeFromTop (8);
    search.setBounds (l.removeFromTop (32));
    l.removeFromTop (6);
    auto tools = l.removeFromTop (32);
    favBtn.setBounds (tools.removeFromRight (100));
    tools.removeFromRight (6);
    sortBox.setBounds (tools);
    l.removeFromTop (8);
    auto foot = l.removeFromBottom (34);
    nextBtn.setBounds (foot.removeFromRight (94));
    prevBtn.setBounds (foot.removeFromLeft (94));
    blindBtn.setBounds (foot.reduced (6, 0));
    countArea = l.removeFromBottom (24);
    list.setBounds (l);

    auto w = workArea;
    auto top = w.removeFromTop (52);
    for (int s = 0; s < 2; ++s)
    {
        plates[(size_t) s] = s == 0 ? top.removeFromLeft ((workArea.getWidth() - 14) / 2) : top.withTrimmedLeft (14);
        clearBtns[(size_t) s].setBounds (plates[(size_t) s].withTrimmedLeft (plates[(size_t) s].getWidth() - 80).reduced (4, 10));
    }
    w.removeFromTop (8);
    auto bar = w.removeFromTop (32);
    for (auto& b : modeBtns) { b.setBounds (bar.removeFromLeft (92)); bar.removeFromLeft (6); }
    infoArea = bar.withTrimmedLeft (12);
    w.removeFromTop (6);

    auto bottom = w.removeFromBottom (166);
    display.setBounds (w);
    micView.setBounds (w);
    tidy.setBounds (faceplate.reduced (8));
    blind.setBounds (faceplate.reduced (8));
    auto right = bottom.removeFromRight (190).withTrimmedTop (8);
    for (auto* b : { &editSwitch, &minSwitch, &phaseSwitch }) b->setBounds (right.removeFromTop (36).withTrimmedLeft (62));
    right.removeFromTop (8);
    auto btns = right.removeFromTop (36);
    resetBtn.setBounds (btns.removeFromLeft (94));
    exportBtn.setBounds (btns.withTrimmedLeft (4));
    bottom.removeFromRight (8);
    const int kw = bottom.getWidth() / (int) knobs.size();
    for (auto& k : knobs) k->slider.setBounds (bottom.removeFromLeft (kw).withTrimmedTop (8).withHeight (124));
    renderTextures();
}
