#include "MicView.h"

using namespace vintage;

namespace atlas
{
static juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
static juce::Colour stationColour (int i, int n)
{
    return juce::Colour (0xffffd27a).interpolatedWith (juce::Colour (0xff6fa8dc), n < 2 ? 0.0f : (float) i / (float) (n - 1));      // hell → dunkel
}

MicView::MicView (AtlasAudioProcessor& p, VintageLookAndFeel& l) : proc (p), lnf (l)
{
    auto setup = [this] (juce::TextButton& b, const juce::String& t, const juce::String& tip, std::function<void()> f)
    {
        b.setButtonText (t); b.setTooltip (tip); b.getProperties().set ("noLamp", true);
        b.setColour (juce::TextButton::buttonOnColourId, gold); b.onClick = std::move (f);
        addAndMakeVisible (b);
    };
    setup (findBtn, "REIHE FINDEN", u ("Sucht im Ordner der IR in Fach A nach weiteren Mikrofonstellungen derselben Box"), [this] { if (onFind) onFind(); });
    setup (addBtn, "STATION DAZU", u ("Legt den Klang aus Fach A und B samt EQ als nächste Station an"), [this] { if (onAdd) onAdd(); });
    setup (clearBtn, "LEEREN", "Alle Stationen entfernen", [this] { proc.setSeries ({}); });
    setup (saveBtn, "FAHRT SICHERN", u ("Speichert die Fahrt als eine Datei. Klangbild Box und der Kanalzug laden sie wie eine IR"), [this] { if (onSave) onSave(); });
}

void MicView::refresh()
{
    seen = proc.seriesVersion.load();
    series = proc.getSeries();
    curves.clear();
    for (auto& s : series.stations) curves.push_back (irtools::analyse (s.ir, mic::rate));
    clearBtn.setEnabled (! series.isEmpty()); saveBtn.setEnabled (series.stations.size() > 1);
    addBtn.setEnabled ((int) series.stations.size() < mic::maxStations);
    shown = -1;
    timerCallback();
    repaint();
}

void MicView::timerCallback()
{
    if (proc.seriesVersion.load() != seen) { refresh(); return; }
    if (const float p = proc.value ("mic"); ! juce::exactlyEqual (p, shown))
    {
        shown = p;
        if (! series.isEmpty()) now = proc.seriesCurve (p * 0.01f);
        repaint();
    }
}

void MicView::resized()
{
    auto r = getLocalBounds().reduced (12, 10).removeFromTop (30);
    findBtn.setBounds (r.removeFromLeft (116)); r.removeFromLeft (6);
    addBtn.setBounds (r.removeFromLeft (116)); r.removeFromLeft (6);
    clearBtn.setBounds (r.removeFromLeft (80));
    saveBtn.setBounds (r.removeFromRight (124));
}

void MicView::setPosition (float x)
{
    const auto t = track();
    if (auto* p = proc.apvts.getParameter ("mic")) p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (x - t.getX()) / t.getWidth()));
}

void MicView::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    if (series.isEmpty() || ! track().expanded (40.0f, 30.0f).contains (e.position)) return;
    if (e.mods.isPopupMenu())
    {
        for (int i = 0; i < (int) series.stations.size(); ++i) if (std::abs (e.position.x - stationX (i)) < 30.0f) { stationMenu (i); return; }
        return;
    }
    dragging = true;
    proc.apvts.getParameter ("mic")->beginChangeGesture();
    setPosition (e.position.x);
}
void MicView::mouseDrag (const juce::MouseEvent& e) { if (dragging) setPosition (e.position.x); }
void MicView::mouseUp (const juce::MouseEvent&) { if (dragging) proc.apvts.getParameter ("mic")->endChangeGesture(); dragging = false; }

void MicView::stationMenu (int i)
{
    const int n = (int) series.stations.size();
    juce::PopupMenu m; m.setLookAndFeel (&lnf);
    m.addSectionHeader (series.stations[(size_t) i].name);
    m.addItem (1, "Weiter nach links", i > 0); m.addItem (2, "Weiter nach rechts", i + 1 < n); m.addItem (3, "Entfernen");
    m.addSeparator();
    m.addItem (4, "Alle von hell nach dunkel ordnen", n > 1); m.addItem (5, "Richtung umdrehen", n > 1);
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<MicView> (this), i] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto s = safe->proc.getSeries();
        if (! juce::isPositiveAndBelow (i, (int) s.stations.size())) return;
        if (r == 1) std::swap (s.stations[(size_t) i], s.stations[(size_t) i - 1]);
        if (r == 2) std::swap (s.stations[(size_t) i], s.stations[(size_t) i + 1]);
        if (r == 3) s.stations.erase (s.stations.begin() + i);
        if (r == 4) AtlasAudioProcessor::sortByBrightness (s);
        if (r == 5) std::reverse (s.stations.begin(), s.stations.end());
        safe->proc.setSeries (s);
    });
}

void MicView::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1814), 0, 0, juce::Colour (0xff100d0b), 0, b.getBottom(), false));
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (juce::Colours::black); g.drawRoundedRectangle (b.reduced (1.0f), 6.0f, 2.0f);

    const auto r = plot();
    auto xFor = [&] (double f) { return r.getX() + r.getWidth() * (float) (std::log (f / 60.0) / std::log (200.0)); };
    auto yFor = [&] (float db) { return r.getY() + r.getHeight() * (15.0f - db) / 45.0f; };
    g.setFont (lnf.labelFontRegular (12.0f));
    for (auto [f, t] : { std::pair { 100.0, "100" }, { 200.0, "200" }, { 500.0, "500" }, { 1000.0, "1k" }, { 2000.0, "2k" }, { 5000.0, "5k" }, { 10000.0, "10k" } })
    {
        g.setColour (cream.withAlpha (0.10f)); g.drawVerticalLine ((int) xFor (f), r.getY(), r.getBottom());
        g.setColour (cream.withAlpha (0.5f)); g.drawText (t, juce::Rectangle<float> (40, 14).withCentre ({ xFor (f), r.getBottom() + 9.0f }), juce::Justification::centred);
    }
    for (int db = 12; db >= -24; db -= 12)
    {
        g.setColour (cream.withAlpha (db == 0 ? 0.25f : 0.09f)); g.drawHorizontalLine ((int) yFor ((float) db), r.getX(), r.getRight());
        g.setColour (cream.withAlpha (0.5f)); g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (28, 14).withPosition (r.getX() - 33.0f, yFor ((float) db) - 7.0f), juce::Justification::centredRight);
    }
    if (series.isEmpty())
    {
        g.setColour (cream.withAlpha (0.75f)); g.setFont (lnf.labelFontRegular (17.0f));
        g.drawFittedText (u ("Bau eine Mikrofonfahrt: Lade eine IR in Fach A und klick REIHE FINDEN,\noder leg mit STATION DAZU eine Stellung nach der anderen an."), r.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    const int n = (int) series.stations.size();
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.toNearestInt());
        auto draw = [&] (const irtools::Curve& c, juce::Colour col, float width)
        {
            juce::Path p; bool first = true;
            for (int i = 0; i < irtools::numPoints; ++i)
            {
                const double f = irtools::pointFreq (i);
                if (f < 57 || f > 12600) continue;
                if (std::exchange (first, false)) p.startNewSubPath (xFor (f), yFor (c[(size_t) i])); else p.lineTo (xFor (f), yFor (c[(size_t) i]));
            }
            g.setColour (col); g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved));
        };
        for (int i = 0; i < n; ++i) draw (curves[(size_t) i], stationColour (i, n).withAlpha (0.45f), 1.3f);
        draw (now, juce::Colour (0xfff6ead0), 2.8f);
    }

    // Strecke mit Stationen und Mikrofon
    const auto t = track();
    const float y = t.getY() + 30.0f, mx = t.getX() + t.getWidth() * shown * 0.01f;
    g.setGradientFill (juce::ColourGradient (stationColour (0, 2), t.getX(), y, stationColour (1, 2), t.getRight(), y, false));
    if (n > 1) g.fillRoundedRectangle (t.getX(), y - 2.0f, t.getWidth(), 4.0f, 2.0f);
    const float cell = n > 1 ? t.getWidth() / (float) (n - 1) : 200.0f;
    for (int i = 0; i < n; ++i)
    {
        const float x = stationX (i);
        g.setColour (juce::Colour (0xff15110e)); g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre ({ x, y }));
        g.setColour (stationColour (i, n)); g.drawEllipse (juce::Rectangle<float> (15, 15).withCentre ({ x, y }), 2.4f);
        g.setColour (cream.withAlpha (0.8f)); g.setFont (lnf.labelFontRegular (12.5f));
        g.drawFittedText (series.stations[(size_t) i].name, juce::Rectangle<float> (juce::jmin (cell - 8.0f, 170.0f), 30.0f).withCentre ({ x, y + 28.0f }).toNearestInt(), juce::Justification::centred, 2, 0.75f);
    }
    if (n < 2) return;
    // Mikrofon: Korb und Griff über der Strecke
    g.setColour (juce::Colours::black.withAlpha (0.4f)); g.fillEllipse (juce::Rectangle<float> (26, 26).withCentre ({ mx + 2.0f, y + 2.0f }));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffe9e4da), mx - 8.0f, y - 10.0f, juce::Colour (0xff77716a), mx + 8.0f, y + 12.0f, false));
    g.fillEllipse (juce::Rectangle<float> (24, 24).withCentre ({ mx, y }));
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    for (int k = -2; k <= 2; ++k) { const float o = (float) k * 4.0f, l = std::sqrt (juce::jmax (0.0f, 121.0f - o * o)); g.drawLine (mx + o, y - l, mx + o, y + l, 0.8f); g.drawLine (mx - l, y + o, mx + l, y + o, 0.8f); }
    juce::Path handle; handle.addRoundedRectangle (mx - 5.0f, y - 34.0f, 10.0f, 23.0f, 3.0f);
    g.setColour (juce::Colour (0xff3a3632)); g.fillPath (handle);
    g.setColour (gold); g.drawEllipse (juce::Rectangle<float> (24, 24).withCentre ({ mx, y }), 1.8f);
}
} // namespace atlas
