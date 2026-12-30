#include "SwapPanel.h"

using namespace vintage;
namespace atlas
{
static juce::String u (const char* s) { return juce::String::fromUTF8 (s); }

SwapPanel::SwapPanel (AtlasAudioProcessor& p, VintageLookAndFeel& l) : HeaderPlate (l, "BOX TAUSCHEN"), proc (p)
{
    onSwitch.setButtonText ("x");
    onSwitch.getProperties().set ("onText", juce::String ("AN")); onSwitch.getProperties().set ("offText", juce::String ("AUS"));
    onSwitch.getProperties().set ("lamp", (int) lampAmber.getARGB());
    onSwitch.setTooltip (u ("Für fertige Aufnahmen: Rechnet die alte Box heraus und setzt die aus Fach A und B ein"));
    addAndMakeVisible (onSwitch);
    attach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "swap", onSwitch);
    auto button = [this] (juce::TextButton& b, const juce::String& t, const juce::String& tip, std::function<void()> f)
    {
        b.setButtonText (t); b.setTooltip (tip); b.onClick = std::move (f);
        b.getProperties().set ("noLamp", true); b.setColour (juce::TextButton::buttonOnColourId, gold);
        addAndMakeVisible (b);
    };
    button (hearBtn, u ("BOX HÖREN"), u ("Spiel die Aufnahme ab. Atlas hört 6 bis 24 Sekunden zu und sucht die Box in deiner Sammlung"), [this] { press (AtlasAudioProcessor::forBox); });
    button (hearMixBtn, u ("HÖREN"), u ("Leg Atlas kurz auf die Stereo-Summe, schalte die Gitarre stumm und spiel den Song ab. Danach kennen ihn alle Klangbild-Listen"), [this] { press (AtlasAudioProcessor::forMix); });
    button (fileBtn, "DATEI", u ("Den Song ohne Gitarre als Audiodatei laden, zum Beispiel einen Bounce"), [this] { chooseMix(); });
    startTimerHz (20);
}

void SwapPanel::press (AtlasAudioProcessor::Hearing h)
{
    if (proc.hearing() == h) { proc.stopListening(); return; }
    if (proc.isThinking()) return;
    proc.listen (h);
}

void SwapPanel::resized()
{
    const int w = getWidth(), half = w / 2;
    oldStrip = { 11, 38, half - 20, 38 };
    mixStrip = { half + 9, 38, half - 20, 38 };
    hearBtn.setBounds (oldStrip.getX(), 81, 80, 26);
    onSwitch.setBounds (oldStrip.getRight() - 92, 77, 94, 34);
    hearMixBtn.setBounds (mixStrip.getX(), 81, (mixStrip.getWidth() - 6) / 2, 26);
    fileBtn.setBounds (hearMixBtn.getRight() + 6, 81, mixStrip.getRight() - hearMixBtn.getRight() - 6, 26);
}

void SwapPanel::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (oldStrip.contains (e.getPosition()) || mixStrip.contains (e.getPosition()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}
void SwapPanel::mouseDown (const juce::MouseEvent& e)
{
    if (oldStrip.contains (e.getPosition())) oldMenu();
    if (mixStrip.contains (e.getPosition())) mixMenu();
}

void SwapPanel::oldMenu()
{
    juce::PopupMenu m; m.setLookAndFeel (&lnf);
    const auto& c = proc.getClues();
    const auto now = proc.getOldBox().name;
    if (c.ok)
    {
        m.addSectionHeader (u ("Gehört, am wahrscheinlichsten zuerst"));
        for (int i = 0; i < (int) c.best.size(); ++i)
        {
            const auto& b = c.best[(size_t) i];
            const int percent = juce::roundToInt (b.chance * 100.0f);
            m.addItem (10 + i, b.entry->name + (percent > 0 ? "   " + juce::String (percent) + " %" : juce::String()), true, now == b.entry->name);
        }
        m.addItem (3, u ("Keine davon: aus dem Klang schätzen"), true, proc.getOldBox().guessed);
        m.addSeparator();
    }
    const auto v = proc.getView();
    m.addSectionHeader ("Selbst angeben");
    for (int s = 0; s < 2; ++s)
        m.addItem (1 + s, juce::String ("Alte Box ist die aus Fach ") + (s == 0 ? "A" : "B") + (v.slot[(size_t) s].loaded ? ": " + v.slot[(size_t) s].name : juce::String()), v.slot[(size_t) s].loaded);
    if (now.isNotEmpty()) { m.addSeparator(); m.addItem (4, "Vergessen"); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (oldStrip)), [safe = juce::Component::SafePointer<SwapPanel> (this)] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        const auto& clues = p.getClues();
        if (r == 1 || r == 2)
        {
            double rate = 48000; juce::String name;
            if (const auto ir = safe->getSlotIr (r - 1, rate, name); ! ir.empty()) p.setOldBox (name, ir, rate);
        }
        else if (r == 3) p.setOldBox (clues.guess);
        else if (r == 4) p.setOldBox (boxear::Old());
        else if (r >= 10 && r - 10 < (int) clues.best.size())
        {
            irtools::Buf m2; double rate = 48000;
            const auto& e = *clues.best[(size_t) (r - 10)].entry;
            if (IrLibrary::read (e.file, m2, rate, irtools::maxSeconds)) p.setOldBox (e.name, m2, rate);
        }
        if (r != 4) if (auto* q = p.apvts.getParameter ("swap")) { q->beginChangeGesture(); q->setValueNotifyingHost (1.0f); q->endChangeGesture(); }
    });
}

void SwapPanel::mixMenu()
{
    if (! proc.getMix().ok) { chooseMix(); return; }
    juce::PopupMenu m; m.setLookAndFeel (&lnf);
    m.addItem (1, "Liste danach ordnen");
    m.addItem (2, u ("Anderen Song laden …"));
    m.addSeparator();
    m.addItem (3, "Vergessen");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (mixStrip)), [safe = juce::Component::SafePointer<SwapPanel> (this)] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1 && safe->onSortByMix) safe->onSortByMix();
        if (r == 2) safe->chooseMix();
        if (r == 3) safe->proc.forgetMix();
    });
}

void SwapPanel::chooseMix()
{
    chooser = std::make_unique<juce::FileChooser> (u ("Song ohne Gitarre wählen"), juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.caf");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe = juce::Component::SafePointer<SwapPanel> (this)] (const juce::FileChooser& fc)
                          { if (safe != nullptr && fc.getResult().existsAsFile()) safe->proc.readMix (fc.getResult()); });
}

void SwapPanel::timerCallback()
{
    const auto h = proc.hearing();
    const bool b = proc.isThinking();
    hearBtn.setToggleState (h == AtlasAudioProcessor::forBox, juce::dontSendNotification);
    hearMixBtn.setToggleState (h == AtlasAudioProcessor::forMix, juce::dontSendNotification);
    hearBtn.setButtonText (h == AtlasAudioProcessor::forBox ? u ("FERTIG") : u ("BOX HÖREN"));
    hearMixBtn.setButtonText (h == AtlasAudioProcessor::forMix ? u ("FERTIG") : u ("HÖREN"));
    if (const int v = proc.earVersion.load(); v != lastVersion)
    {
        lastVersion = v;
        repaint();
        if (onChange) onChange();
    }
    if (h != AtlasAudioProcessor::nothing || b != busy) { busy = b; repaint(); }
}

juce::String SwapPanel::oldText (juce::String& below) const
{
    const auto& o = proc.getOldBox();
    const auto& c = proc.getClues();
    if (o.isEmpty()) { below = u ("Hören oder hier anklicken"); return "Alte Box: unbekannt"; }
    if (o.guessed) below = c.ok && ! c.best.empty() && c.best[0].chance > 0.1f ? u ("nicht sicher erkannt, Vorschläge anklicken") : u ("nicht in deiner Sammlung");
    else if (c.ok && ! c.best.empty() && c.best[0].entry->name == o.name) below = "zu " + juce::String (juce::jmin (99, juce::roundToInt (c.sure * 100.0f))) + " % sicher erkannt";
    else below = u ("von dir gewählt");
    return "Alt: " + (o.guessed ? u ("aus dem Klang geschätzt") : o.name);
}
juce::String SwapPanel::mixText (juce::String& below) const
{
    const auto& m = proc.getMix();
    if (! m.ok) { below = u ("Song ohne Gitarre hören oder laden"); return "Mix: unbekannt"; }
    below = "Liste: Passt in den Mix";
    return "Mix: " + m.name;
}

void SwapPanel::paintPlate (juce::Graphics& g)
{
    const float half = (float) getWidth() * 0.5f;
    g.setColour (ink.withAlpha (0.35f)); g.drawVerticalLine ((int) half - 1, 12.0f, (float) getHeight() - 12.0f);
    g.setColour (juce::Colours::white.withAlpha (0.45f)); g.drawVerticalLine ((int) half, 12.0f, (float) getHeight() - 12.0f);
    engrave (g, "PASST IN DEN MIX", { half + 10.0f, 9.0f, half - 20.0f, 24.0f }, lnf.labelFont (15.0f, 0.12f), juce::Justification::centredLeft);

    auto strip = [&] (juce::Rectangle<int> r0, const juce::String& a, const juce::String& b, bool lit)
    {
        const auto r = r0.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillRoundedRectangle (r.expanded (1.5f), 5.0f);
        g.setColour (juce::Colour (0xff15110e)); g.fillRoundedRectangle (r, 4.0f);
        g.setColour (cream.withAlpha (lit ? 1.0f : 0.6f)); g.setFont (lnf.labelFontRegular (14.0f));
        g.drawText (a, r.reduced (8.0f, 0.0f).withTrimmedRight (12.0f).withHeight (22.0f).translated (0.0f, 1.0f), juce::Justification::centredLeft, true);
        g.setColour (gold.withAlpha (0.85f)); g.setFont (lnf.labelFontRegular (12.0f));
        g.drawText (b, r.reduced (8.0f, 0.0f).withTrimmedTop (20.0f).withTrimmedBottom (2.0f), juce::Justification::centredLeft, true);
        juce::Path tri; const auto c = juce::Point<float> (r.getRight() - 11.0f, r.getY() + 12.0f);
        tri.addTriangle (c.x - 4.0f, c.y - 2.5f, c.x + 4.0f, c.y - 2.5f, c.x, c.y + 3.5f);
        g.setColour (gold); g.fillPath (tri);
    };
    juce::String b1, b2;
    const auto t1 = oldText (b1), t2 = mixText (b2);
    strip (oldStrip, t1, b1, ! proc.getOldBox().isEmpty());
    strip (mixStrip, t2, b2, proc.getMix().ok);

    // Fußzeile: was gerade passiert, sonst was als Nächstes zu tun ist
    const auto h = proc.hearing();
    juce::String l, r;
    if (h != AtlasAudioProcessor::nothing)
    {
        const double s = proc.ear().seconds();
        auto& t = h == AtlasAudioProcessor::forBox ? l : r;
        t = s < 0.05 ? (h == AtlasAudioProcessor::forBox ? u ("Spiel jetzt die Aufnahme ab") : u ("Spiel jetzt den Song ab"))
                     : u ("Gehört: ") + juce::String ((int) s) + " von " + juce::String ((int) boxear::Listener::most) + " s";
        const auto bar = (h == AtlasAudioProcessor::forBox ? oldStrip : mixStrip).toFloat().withTrimmedTop (34.0f).reduced (4.0f, 0.0f);
        g.setColour (gold); g.fillRoundedRectangle (bar.withWidth (juce::jmax (3.0f, bar.getWidth() * (float) (s / boxear::Listener::most))).withHeight (3.0f), 1.5f);
    }
    else if (proc.isThinking()) (proc.getVerdict().isEmpty() ? l : r) = u ("Vergleiche mit deiner Sammlung …");
    else if (proc.getVerdict().isNotEmpty()) l = proc.getVerdict();
    if (l.isEmpty() && ! proc.getOldBox().isEmpty()) l = "Neu: Fach A und B";
    g.setColour (ink); g.setFont (lnf.labelFontRegular (12.5f));
    const int y = 111, fh = getHeight() - y - 6;
    g.drawFittedText (l, oldStrip.getX() + 2, y, oldStrip.getWidth() - 4, fh, juce::Justification::centredLeft, 1, 0.8f);
    g.drawFittedText (r, mixStrip.getX() + 2, y, mixStrip.getWidth() - 4, fh, juce::Justification::centredLeft, 1, 0.8f);
}
} // namespace atlas
