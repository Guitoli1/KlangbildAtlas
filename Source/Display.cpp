#include "PluginEditor.h"

using namespace vintage;
namespace atlas
{
static juce::String hz (double f) { return f >= 1000 ? juce::String (f / 1000.0, f >= 10000 ? 1 : 2).replaceCharacter ('.', ',') + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; }

void Display::setEntries (std::vector<EntryPtr> e)
{
    entries = std::move (e);
    // Achsen an die Sammlung anpassen; einzelne Ausreißer (2 %) landen am Rand
    if (! entries.empty())
    {
        std::vector<float> x, y;
        for (auto& p : entries) { x.push_back (p->bright); y.push_back (p->body); }
        auto range = [] (std::vector<float>& v, float& lo, float& hi)
        {
            std::sort (v.begin(), v.end());
            lo = v[(size_t) ((double) (v.size() - 1) * 0.02)];
            hi = v[(size_t) ((double) (v.size() - 1) * 0.98)];
            const float pad = juce::jmax (1.0f, (hi - lo) * 0.08f);
            lo -= pad; hi += pad;
        };
        range (x, minX, maxX);
        range (y, minY, maxY);
    }
    repaint();
}

juce::Point<float> Display::dotPosition (float bright, float body) const
{
    const auto r = plot();
    return { r.getX() + r.getWidth() * juce::jlimit (0.0f, 1.0f, (bright - minX) / (maxX - minX)),
             r.getBottom() - r.getHeight() * juce::jlimit (0.0f, 1.0f, (body - minY) / (maxY - minY)) };
}

juce::Point<float> Display::handlePosition (int h) const
{
    if (h == 4) return { xFor (proc.value ("lowcut")),  yFor (-12.0f) };
    if (h == 5) return { xFor (proc.value ("highcut")), yFor (-12.0f) };
    return { xFor (proc.value (AtlasAudioProcessor::bandId (h, "freq").toRawUTF8())),
             yFor (proc.value (AtlasAudioProcessor::bandId (h, "gain").toRawUTF8())) };
}

int Display::handleAt (juce::Point<float> p) const
{
    int best = -1; float bd = 14.0f;
    if (mode == curve && editOn())
        for (int h = 0; h < numHandles; ++h)
            if (const float d = p.getDistanceFrom (handlePosition (h)); d < bd) { bd = d; best = h; }
    if (mode == impulse && editOn() && std::abs (p.x - xForMs (proc.value ("length"))) < 9.0f)
        best = 6;
    return best;
}

EntryPtr Display::dotAt (juce::Point<float> p) const
{
    EntryPtr best; float bd = 12.0f;
    for (auto& e : entries)
        if (const float d = p.getDistanceFrom (dotPosition (e->bright, e->body)); d < bd) { bd = d; best = e; }
    return best;
}

std::vector<juce::RangedAudioParameter*> Display::dragParams (int h) const
{
    if (h == 4) return { param ("lowcut") };
    if (h == 5) return { param ("highcut") };
    if (h == 6) return { param ("length") };
    return { param (AtlasAudioProcessor::bandId (h, "freq")), param (AtlasAudioProcessor::bandId (h, "gain")) };
}

//==============================================================================
void Display::mouseMove (const juce::MouseEvent& e)
{
    const int h = handleAt (e.position);
    const auto d = mode == map ? dotAt (e.position) : nullptr;
    if (h != hoverHandle || d != hoverDot) { hoverHandle = h; hoverDot = d; repaint(); }
    setMouseCursor (h == 6 || h >= 4 ? juce::MouseCursor::LeftRightResizeCursor
                    : h >= 0 ? juce::MouseCursor::UpDownLeftRightResizeCursor
                    : d != nullptr ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
}

void Display::mouseExit (const juce::MouseEvent&) { hoverHandle = -1; hoverDot = nullptr; repaint(); }

void Display::mouseDown (const juce::MouseEvent& e)
{
    if (mode == map)
    {
        if (auto d = dotAt (e.position); d != nullptr && onPick) onPick (d);
        return;
    }
    dragHandle = handleAt (e.position);
    if (dragHandle >= 0) for (auto* p : dragParams (dragHandle)) p->beginChangeGesture();
}

void Display::mouseDrag (const juce::MouseEvent& e)
{
    if (dragHandle < 0) return;
    const auto ps = dragParams (dragHandle);
    if (dragHandle == 6)
    {
        const auto r = plot();
        const float n = juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth());
        setParam (ps[0], n * n * 500.0f);
    }
    else
    {
        setParam (ps[0], (float) freqAt (e.position.x));
        if (ps.size() > 1) setParam (ps[1], juce::jlimit (-12.0f, 12.0f, dbAt (e.position.y)));
    }
    repaint();
}

void Display::mouseUp (const juce::MouseEvent&)
{
    if (dragHandle >= 0) for (auto* p : dragParams (dragHandle)) p->endChangeGesture();
    dragHandle = -1;
}

void Display::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int h = handleAt (e.position);
    if (h < 0) return;
    auto ps = dragParams (h);
    if (h < 4) ps.push_back (param (AtlasAudioProcessor::bandId (h, "q")));
    for (auto* p : ps)
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
    repaint();
}

void Display::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int h = handleAt (e.position);
    if (h < 0 || h > 3) return;
    auto* p = param (AtlasAudioProcessor::bandId (h, "q"));
    p->beginChangeGesture();
    p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + w.deltaY * 0.3f));
    p->endChangeGesture();
    repaint();
}

//==============================================================================
juce::Path Display::curvePath (const irtools::Curve& c) const
{
    juce::Path p;
    for (int i = 0; i < irtools::numPoints; ++i)
    {
        const float x = xFor (irtools::pointFreq (i)), y = yFor (juce::jlimit (bottomDb - 20.0f, topDb + 6.0f, c[(size_t) i]));
        if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    return p;
}

void Display::paintCurve (juce::Graphics& g)
{
    const auto r = plot();
    g.setFont (lnf.labelFontRegular (12.0f));
    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
    {
        const float x = xFor (f);
        g.setColour (cream.withAlpha (0.10f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (cream.withAlpha (0.55f));
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (40, 14).withCentre ({ juce::jmin (x, r.getRight() - 8.0f), r.getBottom() + 11.0f }), juce::Justification::centred);
    }
    for (int db = 12; db >= -36; db -= 12)
    {
        g.setColour (cream.withAlpha (db == 0 ? 0.28f : 0.10f));
        g.drawHorizontalLine ((int) yFor ((float) db), r.getX(), r.getRight());
        g.setColour (cream.withAlpha (0.55f));
        g.drawText ((db > 0 ? "+" : "") + juce::String (db), juce::Rectangle<float> (30, 14).withPosition (r.getX() - 35.0f, yFor ((float) db) - 7.0f), juce::Justification::centredRight);
    }

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (r.expanded (1.0f).toNearestInt());
    // Song als Fläche, die Gitarre darin als Linie: Wo sie herausschaut, ist sie zu hören
    if (mixCurve)
    {
        const float lift = -8.0f - irtools::bandMean (*mixCurve, 100, 5000);
        auto lifted = [lift] (irtools::Curve c) { for (float& v : c) v += lift; return c; };
        auto fill = curvePath (lifted (*mixCurve));
        g.setColour (colourSong.withAlpha (0.75f)); g.strokePath (fill, juce::PathStrokeType (1.2f));
        fill.lineTo (r.getRight(), r.getBottom() + 80.0f); fill.lineTo (r.getX(), r.getBottom() + 80.0f); fill.closeSubPath();
        g.setColour (colourSong.withAlpha (0.20f)); g.fillPath (fill);
        if (guitarCurve) { g.setColour (colourSong.brighter (0.5f)); g.strokePath (curvePath (lifted (*guitarCurve)), juce::PathStrokeType (2.2f)); }
        g.setFont (lnf.labelFont (12.0f, 0.1f));
        g.setColour (colourSong); g.drawText ("SONG", r.reduced (8.0f, 6.0f), juce::Justification::topRight);
        g.setColour (colourSong.brighter (0.5f)); g.drawText ("GITARRE IM SONG", r.reduced (8.0f, 6.0f).withTrimmedRight (48.0f), juce::Justification::topRight);
    }
    if (view.swapping)
    {
        g.setColour (colourOld);
        juce::Path dashed;
        const float dash[] = { 3.0f, 3.0f };
        juce::PathStrokeType (1.6f).createDashedStroke (dashed, curvePath (view.old), dash, 2);
        g.fillPath (dashed);
        g.setFont (lnf.labelFont (12.0f, 0.1f)); g.drawText ("ALTE BOX", r.reduced (8.0f, 6.0f), juce::Justification::topLeft);
    }
    const bool two = view.slot[0].loaded && view.slot[1].loaded;
    if (! view.ir.empty())
    {
        auto p = curvePath (view.curve), fill = p;
        fill.lineTo (r.getRight(), r.getBottom() + 80.0f); fill.lineTo (r.getX(), r.getBottom() + 80.0f); fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (colourMix.withAlpha (0.20f), 0, r.getY(), colourMix.withAlpha (0.02f), 0, r.getBottom(), false));
        g.fillPath (fill);
        for (int s = 0; s < 2; ++s)
            if (view.slot[(size_t) s].loaded)
            {
                g.setColour ((s == 0 ? colourA : colourB).withAlpha (two ? 0.85f : 0.7f));
                g.strokePath (curvePath (view.slot[(size_t) s].curve), juce::PathStrokeType (1.4f));
            }
        g.setColour (colourMix);
        g.strokePath (p, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved));
    }
    if (preview != nullptr)
    {
        g.setColour (colourHover);
        juce::Path dashed;
        const float dash[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.6f).createDashedStroke (dashed, curvePath (preview->curve), dash, 2);
        g.fillPath (dashed);
    }

    if (editOn())
    {
        // Kurve der Bearbeitung um die 0-dB-Linie
        const auto filters = proc.editFilters (view.rate);
        irtools::Curve c {};
        for (auto& f : filters)
        {
            eq::BandCoeffs bc; bc.stage[0] = f; bc.numStages = 1;
            for (int i = 0; i < irtools::numPoints; ++i)
                c[(size_t) i] += (float) eq::magnitudeDb (bc, juce::jmin (irtools::pointFreq (i), view.rate * 0.49), view.rate);
        }
        g.setColour (gold.withAlpha (0.9f));
        g.strokePath (curvePath (c), juce::PathStrokeType (1.3f));

        const char* labels[] = { "1", "2", "3", "4", "LC", "HC" };
        for (int h = 0; h < numHandles; ++h)
        {
            const auto pos = handlePosition (h);
            const bool hot = h == hoverHandle || h == dragHandle;
            const auto dot = juce::Rectangle<float> (hot ? 24.0f : 20.0f, hot ? 24.0f : 20.0f).withCentre (pos);
            g.setColour (hot ? gold.brighter (0.4f) : gold);
            g.fillEllipse (dot);
            g.setColour (juce::Colour (0xff1a1410));
            g.drawEllipse (dot, 1.2f);
            g.setFont (lnf.labelFont (h < 4 ? 13.0f : 11.0f, 0.0f));
            g.drawText (labels[h], dot, juce::Justification::centred);
        }
        if (const int h = dragHandle >= 0 ? dragHandle : hoverHandle; h >= 0 && h < numHandles)
        {
            juce::String t;
            if (h == 4) t = "Low Cut  " + hz (proc.value ("lowcut"));
            else if (h == 5) t = "High Cut  " + hz (proc.value ("highcut"));
            else
                for (auto* w : { "freq", "gain", "q" })
                    t << (t.isEmpty() ? "" : "   ") << (w[0] == 'q' ? "Q " : "") << param (AtlasAudioProcessor::bandId (h, w))->getCurrentValueAsText();
            g.setFont (lnf.labelFont (14.0f, 0.02f));
            const auto pos = handlePosition (h);
            auto box = juce::Rectangle<float> (190, 22).withCentre ({ pos.x, pos.y - 28.0f });
            box.setX (juce::jlimit (r.getX(), r.getRight() - box.getWidth(), box.getX()));
            if (box.getY() < r.getY()) box.setY (pos.y + 18.0f);
            g.setColour (juce::Colour (0xf0110e0c)); g.fillRoundedRectangle (box, 4.0f);
            g.setColour (gold); g.drawText (t, box, juce::Justification::centred);
        }
    }
}

void Display::paintImpulse (juce::Graphics& g)
{
    const auto r = plot();
    g.setFont (lnf.labelFontRegular (12.0f));
    for (int ms : { 0, 2, 5, 10, 20, 50, 100, 200, 300, 500 })
    {
        const float x = xForMs ((float) ms);
        g.setColour (cream.withAlpha (0.10f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (cream.withAlpha (0.55f));
        g.drawText (juce::String (ms) + (ms == 500 ? " ms" : ""), juce::Rectangle<float> (44, 14).withCentre ({ juce::jmin (x, r.getRight() - 12.0f), r.getBottom() + 11.0f }), juce::Justification::centred);
    }
    g.setColour (cream.withAlpha (0.28f));
    g.drawHorizontalLine ((int) r.getCentreY(), r.getX(), r.getRight());

    if (! view.ir.empty())
    {
        float peak = 1.0e-9f;
        for (float v : view.ir) peak = juce::jmax (peak, std::abs (v));
        // Pro Bildpunkt kleinster und größter Wert; Wurzelkennlinie macht den Ausklang sichtbar
        auto shape = [peak] (float v) { return (v < 0 ? -1.0f : 1.0f) * std::sqrt (std::abs (v) / peak); };
        const float mid = r.getCentreY(), amp = r.getHeight() * 0.47f;
        juce::Path top, bottom;
        size_t from = 0;
        float lastHi = 0, lastLo = 0;
        for (int px = 0; px <= (int) r.getWidth(); ++px)
        {
            const float n = (float) (px + 1) / r.getWidth();
            const size_t to = juce::jmin (view.ir.size(), (size_t) (n * n * 0.5 * view.rate) + 1);
            if (from < to)
            {
                lastHi = -2; lastLo = 2;
                for (size_t i = from; i < to; ++i) { lastHi = juce::jmax (lastHi, shape (view.ir[i])); lastLo = juce::jmin (lastLo, shape (view.ir[i])); }
                from = to;
            }
            else if (from >= view.ir.size()) { lastHi = lastLo = 0; }
            const float x = r.getX() + (float) px;
            if (px == 0) { top.startNewSubPath (x, mid - amp * lastHi); bottom.startNewSubPath (x, mid - amp * lastLo); }
            else         { top.lineTo (x, mid - amp * lastHi); bottom.lineTo (x, mid - amp * lastLo); }
        }
        g.setColour (colourMix);
        g.strokePath (top, juce::PathStrokeType (1.2f));
        g.strokePath (bottom, juce::PathStrokeType (1.2f));
    }
    if (editOn())
    {
        const float x = xForMs (proc.value ("length"));
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x, r.getY(), r.getRight(), r.getBottom()));
        g.setColour (hoverHandle == 6 || dragHandle == 6 ? gold.brighter (0.4f) : gold);
        g.fillRect (juce::Rectangle<float> (3.0f, r.getHeight()).withPosition (x - 1.5f, r.getY()));
        g.setFont (lnf.labelFont (14.0f, 0.02f));
        const bool left = x > r.getRight() - 110.0f;
        g.drawText (juce::String::fromUTF8 ("Länge ") + juce::String (juce::roundToInt (proc.value ("length"))) + " ms",
                    juce::Rectangle<float> (left ? x - 108.0f : x + 8.0f, r.getY() + 4.0f, 100.0f, 18.0f), left ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
}

void Display::paintMap (juce::Graphics& g)
{
    const auto r = plot();
    g.setColour (cream.withAlpha (0.08f));
    for (int i = 0; i <= 4; ++i)
    {
        g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * (float) i / 4.0f), r.getX(), r.getRight());
        g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) i / 4.0f), r.getY(), r.getBottom());
    }
    g.setFont (lnf.labelFont (13.0f, 0.08f));
    g.setColour (cream.withAlpha (0.6f));
    const auto foot = juce::Rectangle<float> (r.getX(), r.getBottom() + 3.0f, r.getWidth(), 16.0f);
    g.drawText ("dunkel", foot, juce::Justification::centredLeft);
    g.drawText ("hell", foot, juce::Justification::centredRight);
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi, r.getX() - 14.0f, r.getBottom()));
        const juce::Rectangle<float> side (r.getX() - 14.0f, r.getBottom() - 8.0f, r.getHeight(), 16.0f);
        g.drawText ("schlank", side, juce::Justification::centredLeft);
        g.drawText ("bauchig", side, juce::Justification::centredRight);
    }

    if (entries.empty())
    {
        g.setFont (lnf.labelFontRegular (16.0f));
        g.drawText (juce::String::fromUTF8 ("Hier erscheint jede IR deiner Sammlung als Punkt. Wähle links einen Ordner."), r, juce::Justification::centred);
        return;
    }
    for (auto& e : entries)
    {
        const bool fav = IrLibrary::ratings().stars (e->file) >= 4;
        g.setColour (dotColour ? dotColour (*e) : fav ? gold : cream.withAlpha (0.55f));
        const float d = fav ? 8.0f : 6.0f;
        g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (dotPosition (e->bright, e->body)));
    }
    auto label = [&] (juce::Point<float> p, const juce::String& t, juce::Colour c, float ring)
    {
        g.setColour (c);
        g.drawEllipse (juce::Rectangle<float> (ring, ring).withCentre (p), 2.2f);
        const auto f = lnf.labelFont (14.0f, 0.0f);
        g.setFont (f);
        const float w = (float) juce::GlyphArrangement::getStringWidthInt (f, t) + 14.0f;
        auto box = juce::Rectangle<float> (w, 20.0f).withPosition (p.x + ring * 0.6f + 3.0f, p.y - 10.0f);
        if (box.getRight() > r.getRight()) box.setX (p.x - ring * 0.6f - 3.0f - w);
        g.setColour (juce::Colour (0xe0110e0c)); g.fillRoundedRectangle (box, 4.0f);
        g.setColour (c); g.drawText (t, box, juce::Justification::centred);
    };
    for (int s = 0; s < 2; ++s)
        if (const auto& si = view.slot[(size_t) s]; si.loaded)
            label (dotPosition (irtools::brightness (si.curve), irtools::body (si.curve)), juce::String (s == 0 ? "A  " : "B  ") + si.name, s == 0 ? colourA : colourB, 16.0f + 5.0f * (float) s);
    if (const auto h = hoverDot != nullptr ? hoverDot : preview)
        label (dotPosition (h->bright, h->body), h->name, colourHover, 13.0f);
}

void Display::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff1d1814), 0, 0, juce::Colour (0xff100d0b), 0, b.getBottom(), false));
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (b.reduced (1.0f), 6.0f, 2.0f);
    if (mode == curve) paintCurve (g); else if (mode == impulse) paintImpulse (g); else paintMap (g);
    if (mode != map && view.ir.empty())
    {
        g.setColour (cream.withAlpha (0.7f));
        g.setFont (lnf.labelFontRegular (17.0f));
        g.drawText (juce::String::fromUTF8 ("Noch keine IR geladen. Wähle links eine aus oder zieh eine Datei hierher."), plot().withTrimmedTop (60.0f), juce::Justification::centredTop);
    }
}
} // namespace atlas
