#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ScaledEditor.h"

namespace
{
using APF = juce::AudioParameterFloat;
using Attr = juce::AudioParameterFloatAttributes;

juce::String u (const char* s) { return juce::String::fromUTF8 (s); }
juce::String num (double v, int d) { return juce::String (v, d).replaceCharacter ('.', ','); }
float parse (const juce::String& s) { return s.replaceCharacter (',', '.').getFloatValue(); }

Attr text (std::function<juce::String (float)> f)
{
    return Attr().withStringFromValueFunction ([f] (float v, int) { return f (v); })
                 .withValueFromStringFunction ([] (const juce::String& s) { return parse (s) * (s.containsIgnoreCase ("k") ? 1000.0f : 1.0f); });
}
Attr dbAttr() { return text ([] (float v) { return (v > 0.0f ? "+" : "") + num (v, 1) + " dB"; }); }
Attr hzAttr() { return text ([] (float v) { return v >= 1000.0f ? num (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }); }

juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float a, float b, float n) { return a * std::pow (b / a, n); },
             [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); },
             [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
}

const char* bandNames[] = { "Tiefen", "Mitten", "Präsenz", "Höhen" };
const float bandFreqs[] = { 120.0f, 500.0f, 3000.0f, 7000.0f };
const char* pathIds[] = { "pathA", "pathB" };
constexpr int maxAlignMs = 3;
}

juce::AudioProcessorValueTreeState::ParameterLayout AtlasAudioProcessor::createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto add = [&l] (const juce::String& id, const juce::String& name, juce::NormalisableRange<float> r, float def, Attr a)
    { l.add (std::make_unique<APF> (juce::ParameterID { id, 1 }, name, r, def, a)); };
    auto addBool = [&l] (const juce::String& id, const juce::String& name, bool def)
    { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def)); };

    add ("blend", "Mischung A/B", { 0.0f, 100.0f, 0.1f }, 50.0f,
         Attr().withStringFromValueFunction ([] (float v, int) { return "A " + juce::String (juce::roundToInt (100.0f - v)) + " / B " + juce::String (juce::roundToInt (v)); })
               .withValueFromStringFunction ([] (const juce::String& s) { return s.fromLastOccurrenceOf ("B", false, true).getFloatValue(); }));
    add ("size", u ("Boxengröße"), { 70.0f, 140.0f, 0.1f }, 100.0f, text ([] (float v) { return juce::String (juce::roundToInt (v)) + " %"; }));
    add ("length", u ("Länge"), logRange (10.0f, 500.0f), 500.0f, text ([] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
    add ("lowcut", "Low Cut", logRange (20.0f, 400.0f), 20.0f, hzAttr());
    add ("highcut", "High Cut", logRange (2000.0f, 20000.0f), 20000.0f, hzAttr());
    add ("out", "Ausgang", { -24.0f, 12.0f, 0.01f }, 0.0f, dbAttr());
    add ("mic", "Mikrofon", { 0.0f, 100.0f, 0.01f }, 50.0f, text ([] (float v) { return juce::String (juce::roundToInt (v)) + " %"; }));
    addBool ("edit", "Bearbeitung", true);
    addBool ("minphase", "Minimalphase", false);
    addBool ("phase_b", "Phase B umkehren", false);
    for (int b = 0; b < numBands; ++b)
    {
        const auto n = u (bandNames[b]);
        add (bandId (b, "freq"), n + " Frequenz", logRange (40.0f, 16000.0f), bandFreqs[b], hzAttr());
        add (bandId (b, "gain"), n + " Pegel", { -12.0f, 12.0f, 0.01f }, 0.0f, dbAttr());
        add (bandId (b, "q"), n + u (" Güte"), logRange (0.3f, 6.0f), b == 0 || b == 3 ? 0.7f : 1.0f, text ([] (float v) { return num (v, 2); }));
    }
    l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "swap", 1 }, "Box tauschen", false));
    return l;
}

AtlasAudioProcessor::AtlasAudioProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "KlangbildAtlas", createLayout())
{
    pOut = apvts.getRawParameterValue ("out");
    view.curve.fill (-90.0f);
    detective.onDone = [this] { clues = detective.take(); useClues(); };
    mixReader.onDone = [this] (mixfit::Mix m)
    {
        verdict = m.ok ? juce::String() : u ("Song nicht lesbar: ") + m.name;
        if (m.ok) setMix (std::move (m));
        earVersion++;
    };
    mix = mixfit::Mix::load();
    startTimerHz (30);
}

AtlasAudioProcessor::~AtlasAudioProcessor() { stopTimer(); }

bool AtlasAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono || in == stereo) && (out == mono || out == stereo) && in.size() <= out.size();
}

//==============================================================================
std::vector<eq::Coeffs> AtlasAudioProcessor::editFilters (double rate) const
{
    std::vector<eq::Coeffs> f;
    if (value ("edit") < 0.5f)
        return f;
    const double top = rate * 0.45;
    if (value ("lowcut") > 20.5f)     f.push_back (eq::makeHighPass (rate, value ("lowcut"), 0.7071));
    if (value ("highcut") < 19900.0f) f.push_back (eq::makeLowPass (rate, juce::jmin ((double) value ("highcut"), top), 0.7071));
    for (int b = 0; b < numBands; ++b)
    {
        const double gain = value (bandId (b, "gain").toRawUTF8());
        if (std::abs (gain) < 0.05) continue;
        const double freq = juce::jmin ((double) value (bandId (b, "freq").toRawUTF8()), top), q = value (bandId (b, "q").toRawUTF8());
        f.push_back (b == 0 ? eq::makeLowShelf (rate, freq, q, gain) : b == 3 ? eq::makeHighShelf (rate, freq, q, gain) : eq::makePeak (rate, freq, q, gain));
    }
    return f;
}

std::vector<float> AtlasAudioProcessor::editSnapshot() const
{
    std::vector<float> v;
    for (auto* id : { "blend", "size", "length", "lowcut", "highcut", "edit", "minphase", "phase_b", "swap" }) v.push_back (value (id));
    v.push_back ((float) oldSerial);
    for (int b = 0; b < numBands; ++b)
        for (auto* w : { "freq", "gain", "q" }) v.push_back (value (bandId (b, w).toRawUTF8()));
    return v;
}

void AtlasAudioProcessor::timerCallback() { tick(); rebuild (false); }
void AtlasAudioProcessor::updateNow()     { rebuild (false); }

void AtlasAudioProcessor::rebuild (bool force)
{
    const juce::ScopedLock sl (lock);
    const auto snap = editSnapshot();
    if (! force && snap == lastSnapshot)
        return;
    lastSnapshot = snap;

    const bool edit = value ("edit") > 0.5f;
    const double size = edit ? value ("size") * 0.01 : 1.0;
    const bool minPhase = edit && value ("minphase") > 0.5f;

    // 1. Beide IRs auf die Projekt-Samplerate bringen (größere Box = Resonanzen tiefer = IR gedehnt)
    for (size_t s = 0; s < 2; ++s)
    {
        auto& sl2 = slots[s];
        if (! sl2.loaded) { stage[s].clear(); stageKey[s].clear(); continue; }
        const std::vector<double> key { (double) sl2.serial, sr, size, minPhase ? 1.0 : 0.0 };
        if (key == stageKey[s]) continue;
        auto src = sl2.raw;
        irtools::cut (src, (int) (sl2.rate * irtools::maxSeconds / size));
        stage[s] = irtools::resample (src, sl2.rate / (sr * size));
        if (minPhase) stage[s] = irtools::minimumPhase (stage[s]);
        irtools::normalise (stage[s]);
        stageKey[s] = key;
    }

    // 2. Ausrichten und mischen
    auto a = stage[0], b = stage[1];
    view.alignment = {};
    irtools::Buf ir;
    const float blend = value ("blend") * 0.01f;
    if (! a.empty() && ! b.empty())
    {
        const auto al = irtools::findAlignment (a, b, (int) (sr * maxAlignMs / 1000.0));
        if (al.lag > 0) irtools::advance (b, al.lag); else irtools::advance (a, -al.lag);
        const float wA = std::cos (blend * juce::MathConstants<float>::halfPi);
        const float wB = std::sin (blend * juce::MathConstants<float>::halfPi) * (al.inverted ? -1.0f : 1.0f) * (value ("phase_b") > 0.5f ? -1.0f : 1.0f);
        ir.assign (juce::jmax (a.size(), b.size()), 0.0f);
        for (size_t i = 0; i < a.size(); ++i) ir[i] += a[i] * wA;
        for (size_t i = 0; i < b.size(); ++i) ir[i] += b[i] * wB;
        view.alignment = al.lag == 0 ? u ("A und B zeitgleich")
                                     : (al.lag > 0 ? "B um " : "A um ") + num (std::abs (al.lag) * 1000.0 / sr, 2) + " ms vorgezogen";
        if (al.inverted) view.alignment << u (" · Phase B gedreht");
    }
    else
        ir = a.empty() ? b : a;

    // 3. Bearbeiten: EQ und Cuts direkt in die IR rechnen, kürzen, Pegel angleichen
    if (! ir.empty())
    {
        for (auto& c : editFilters (sr)) irtools::filter (ir, c);
        if (edit) irtools::cut (ir, (int) (sr * value ("length") / 1000.0));
        irtools::normalise (ir);
        view.curve = irtools::analyse (ir, sr);      // gezeigt wird die neue Box, auch beim Tauschen
        view.swapping = value ("swap") > 0.5f && ! old.isEmpty();
        if (view.swapping) { view.old = old.curve(); ir = boxear::swap (ir, old, sr); }

        juce::AudioBuffer<float> buf (1, (int) ir.size());
        buf.copyFrom (0, 0, ir.data(), (int) ir.size());
        conv.loadImpulseResponse (std::move (buf), sr, juce::dsp::Convolution::Stereo::no,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    }
    active = ! ir.empty();

    // 4. Anzeige
    view.rate = sr;
    if (ir.empty()) { view.curve.fill (-90.0f); view.swapping = false; }
    view.ir = std::move (ir);
    viewVersion++;
}

//==============================================================================
void AtlasAudioProcessor::setSeries (mic::Series s)
{
    auto g = s.grid();
    juce::MemoryOutputStream os;
    if (! s.isEmpty()) s.write (os);
    const juce::ScopedLock sl (lock);
    series = std::move (s); raster = std::move (g);
    apvts.state.setProperty ("fahrt", os.getMemoryBlock().toBase64Encoding(), nullptr);
    updateFir();
    seriesVersion++;
}

void AtlasAudioProcessor::updateFir()
{
    if (raster.empty()) micOn = false;
    else
    {
        for (auto& f : fir) f.set (raster, sr);
        micOn = micMode;
    }
}

void AtlasAudioProcessor::setMicMode (bool on)
{
    const juce::ScopedLock sl (lock);
    micMode = on;
    micOn = on && ! raster.empty();
    apvts.state.setProperty ("fahrtAn", on, nullptr);
}

irtools::Curve AtlasAudioProcessor::seriesCurve (float p) const
{
    const juce::ScopedLock sl (lock);
    if (raster.empty()) return {};
    const float x = juce::jlimit (0.0f, 1.0f, p) * (float) (raster.size() - 1);
    const size_t i = juce::jmin (raster.size() - 1, (size_t) x), k = juce::jmin (raster.size() - 1, i + 1);
    auto ir = raster[i];
    for (size_t j = 0; j < ir.size(); ++j) ir[j] += (x - (float) i) * (raster[k][j] - ir[j]);
    return irtools::analyse (ir, mic::rate);
}

void AtlasAudioProcessor::sortByBrightness (mic::Series& s)
{
    std::stable_sort (s.stations.begin(), s.stations.end(), [] (const mic::Station& a, const mic::Station& b)
                      { return irtools::brightness (irtools::analyse (a.ir, mic::rate)) > irtools::brightness (irtools::analyse (b.ir, mic::rate)); });
}

bool AtlasAudioProcessor::loadIr (int s, const juce::File& file)
{
    irtools::Buf m; double rate = 48000;
    const bool ok = IrLibrary::read (file, m, rate);
    const juce::ScopedLock sl (lock);
    auto& slot = slots[(size_t) s];
    auto& info = view.slot[(size_t) s];
    if (! ok)
    {
        info.error = (file.existsAsFile() ? "Nicht lesbar: " : "Nicht gefunden: ") + file.getFileName();
        viewVersion++;
        return false;
    }
    slot.raw = std::move (m); slot.rate = rate; slot.file = file; slot.loaded = true; slot.serial = ++serial;
    info = {};
    info.loaded = true;
    info.name = file.getFileNameWithoutExtension();
    info.file = file;
    info.details = juce::String (juce::roundToInt ((double) slot.raw.size() * 1000.0 / rate)) + u (" ms · ") + num (rate / 1000.0, 1) + " kHz";
    info.curve = irtools::analyse (slot.raw, rate);
    apvts.state.setProperty (pathIds[s], file.getFullPathName(), nullptr);
    rebuild (true);
    return true;
}

void AtlasAudioProcessor::clearIr (int s)
{
    const juce::ScopedLock sl (lock);
    slots[(size_t) s] = {};
    view.slot[(size_t) s] = {};
    apvts.state.setProperty (pathIds[s], juce::String(), nullptr);
    rebuild (true);
}

//==============================================================================
// Zuhören, Box tauschen, Mix
void AtlasAudioProcessor::listen (Hearing h)
{
    what = h; verdict = {};
    listener.start (sr);
    earVersion++;
}

void AtlasAudioProcessor::stopListening()
{
    const auto h = std::exchange (what, nothing);
    if (listener.seconds() < boxear::Listener::least)
    {
        listener.cancel();
        verdict = u ("Zu wenig gehört, mindestens 6 Sekunden");
    }
    else if (auto x = listener.finish(); h == forBox)
        detective.start (std::move (x), library.snapshot());
    else
    {
        mixfit::Mix m;
        m.name = u ("gehört am ") + juce::Time::getCurrentTime().formatted ("%d.%m., %H:%M");
        m.level = boxear::level (x); m.ok = true;
        setMix (std::move (m));
    }
    earVersion++;
}

void AtlasAudioProcessor::tick() { if (what != nothing && listener.isFull()) stopListening(); }

// Klar wiedererkannt: genau diese IR herausrechnen. Sonst die Schätzung, die alle Möglichkeiten nach Wahrscheinlichkeit mischt
void AtlasAudioProcessor::useClues()
{
    if (! clues.ok) return;
    verdict = {};
    irtools::Buf m; double rate = 48000;
    if (clues.sure > 0.6f && ! clues.best.empty() && IrLibrary::read (clues.best[0].entry->file, m, rate, irtools::maxSeconds))
        setOldBox (clues.best[0].entry->name, m, rate);
    else
        setOldBox (clues.guess);
    if (auto* p = apvts.getParameter ("swap")) { p->beginChangeGesture(); p->setValueNotifyingHost (1.0f); p->endChangeGesture(); }
}

void AtlasAudioProcessor::setOldBox (const juce::String& name, const irtools::Buf& ir, double rate)
{
    auto o = boxear::Old::fromIr (name, ir, rate);
    if (clues.ok) { o.heard = clues.heard; o.hasHeard = true; }
    else if (old.hasHeard) { o.heard = old.heard; o.hasHeard = true; }
    setOldBox (std::move (o));
}

void AtlasAudioProcessor::setOldBox (boxear::Old o)
{
    {
        const juce::ScopedLock sl (lock);
        old = std::move (o);
        ++oldSerial;
        apvts.state.setProperty ("alteBox", old.isEmpty() ? juce::String() : old.toText(), nullptr);
    }
    rebuild (false);
    earVersion++;
}

irtools::Curve AtlasAudioProcessor::beforeBox (const irtools::Curve* amp) const
{
    if (value ("swap") < 0.5f || old.isEmpty() || ! old.hasHeard) return mixfit::beforeBox (amp);
    auto c = old.heard;
    const auto o = old.curve();
    for (size_t i = 0; i < c.size(); ++i) c[i] = juce::jlimit (-60.0f, 30.0f, c[i] - o[i]);
    return c;
}

void AtlasAudioProcessor::setMix (mixfit::Mix m) { mix = std::move (m); mix.save(); verdict = {}; earVersion++; }
void AtlasAudioProcessor::forgetMix() { mix = {}; mixfit::Mix::forget(); earVersion++; }
void AtlasAudioProcessor::readMix (const juce::File& f) { verdict = {}; mixReader.start (f); earVersion++; }

// Bis zu zwölf Stücke zu je acht Sekunden, über den ganzen Song verteilt
void AtlasAudioProcessor::MixReader::run()
{
    mixfit::Mix m;
    m.name = file.getFileNameWithoutExtension();
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    if (std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (file)); r != nullptr && r->sampleRate >= 8000 && r->numChannels > 0)
    {
        const auto piece = (juce::int64) (8.0 * r->sampleRate);
        const int n = juce::jlimit (1, 12, (int) (r->lengthInSamples / piece));
        irtools::Buf all;
        for (int i = 0; i < n && ! threadShouldExit(); ++i)
        {
            const auto from = n == 1 ? (juce::int64) 0 : (r->lengthInSamples - piece) * i / (n - 1);
            juce::AudioBuffer<float> b ((int) juce::jmin (2u, r->numChannels), (int) juce::jmin (piece, r->lengthInSamples));
            if (! r->read (&b, 0, b.getNumSamples(), from, true, b.getNumChannels() > 1)) continue;
            const auto x = irtools::resample (irtools::toMono (b), r->sampleRate / 48000.0);
            all.insert (all.end(), x.begin(), x.end());
        }
        if (threadShouldExit()) return;
        double e = 0;
        for (float v : all) e += (double) v * v;
        m.ok = all.size() > 48000 * 2 && e > 1.0e-3;
        if (m.ok) m.level = boxear::level (all);
    }
    juce::MessageManager::callAsync ([safe = juce::WeakReference<MixReader> (this), m] { if (safe != nullptr && safe->onDone) safe->onDone (m); });
}

AtlasAudioProcessor::View AtlasAudioProcessor::getView() const { const juce::ScopedLock sl (lock); return view; }

irtools::Buf AtlasAudioProcessor::slotIr (int s, double& rate, juce::String& name) const
{
    const juce::ScopedLock sl (lock);
    rate = slots[(size_t) s].rate; name = view.slot[(size_t) s].name;
    return slots[(size_t) s].raw;
}

bool AtlasAudioProcessor::exportWav (const juce::File& f) const
{
    auto v = getView();
    if (v.ir.empty()) return false;
    float peak = 0;                                // beim Tauschen kann die IR über 0 dBFS reichen
    for (float x : v.ir) peak = juce::jmax (peak, std::abs (x));
    if (peak > 0.98f) for (float& x : v.ir) x *= 0.98f / peak;
    const juce::TemporaryFile tmp (f);             // erst fertig schreiben, dann ersetzen
    {
        auto os = tmp.getFile().createOutputStream();
        if (os == nullptr) return false;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), v.rate, 1, 24, {}, 0));
        if (w == nullptr) return false;
        os.release();
        const float* ch[] = { v.ir.data() };
        if (! w->writeFromFloatArrays (ch, 1, (int) v.ir.size())) return false;
    }
    return tmp.overwriteTargetFileWithTemporary();
}

//==============================================================================
void AtlasAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    const juce::ScopedLock sl (lock);
    const bool rateChanged = std::abs (sampleRate - sr) > 0.5;
    sr = sampleRate;
    maxBlock = juce::jmax (32, samplesPerBlock);
    rebuild (rateChanged);
    for (auto& f : fir) f.prepare (sr);
    if (rateChanged) updateFir();
    conv.prepare ({ sr, (juce::uint32) maxBlock, 2 });
    conv.reset();
    smOut.reset (sr, 0.03);
    smOut.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    vuCoef = (float) (1.0 - std::exp (-1.0 / (0.01 * sr)));
    vuStateL = vuStateR = 0;
}

void AtlasAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int inCh = getTotalNumInputChannels(), outCh = getTotalNumOutputChannels(), total = buffer.getNumSamples();
    if (inCh == 0 || outCh == 0 || total == 0)
        return;
    if (outCh > 1 && inCh == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, total);
    const int nCh = juce::jmin (2, outCh);

    if (listener.isOn()) listener.feed (buffer.getReadPointer (0), nCh > 1 ? buffer.getReadPointer (1) : nullptr, total);

    if (micOn.load())
    {
        const float p = value ("mic") * 0.01f;
        for (int c = 0; c < nCh; ++c) fir[(size_t) c].process (buffer.getWritePointer (c), total, p);
    }
    else if (active.load())
        for (int pos = 0; pos < total; pos += maxBlock)
        {
            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) nCh, (size_t) pos, (size_t) juce::jmin (maxBlock, total - pos));
            conv.process (juce::dsp::ProcessContextReplacing<float> (block));
        }

    smOut.setTargetValue (juce::Decibels::decibelsToGain (pOut->load()));
    float* L = buffer.getWritePointer (0);
    float* R = nCh > 1 ? buffer.getWritePointer (1) : nullptr;
    float pkL = 0, pkR = 0;
    for (int i = 0; i < total; ++i)
    {
        const float g = smOut.getNextValue();
        L[i] *= g;
        if (R) R[i] *= g;
        const float l = std::abs (L[i]), r = R ? std::abs (R[i]) : l;
        vuStateL += (l - vuStateL) * vuCoef;
        vuStateR += (r - vuStateR) * vuCoef;
        pkL = juce::jmax (pkL, l); pkR = juce::jmax (pkR, r);
    }
    vuL = vuStateL; vuR = vuStateR;
    meterL = juce::jmax (pkL, meterL.load());
    meterR = juce::jmax (pkR, meterR.load());
}

//==============================================================================
void AtlasAudioProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void AtlasAudioProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.getChildWithProperty ("id", "swap").isValid()) tree.appendChild ({ "PARAM", { { "id", "swap" }, { "value", 0.0f } } }, nullptr);
    apvts.replaceState (tree);
    setOldBox (boxear::Old::fromText (tree.getProperty ("alteBox").toString()));
    {
        mic::Series s;
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (tree.getProperty ("fahrt").toString()) && mb.getSize() > 0)
        {
            juce::MemoryInputStream is (mb, false);
            mic::Series::read (is, s);
        }
        const bool on = tree.getProperty ("fahrtAn", false);
        setSeries (std::move (s));
        setMicMode (on);
    }
    for (int s = 0; s < 2; ++s)
    {
        const auto path = tree.getProperty (pathIds[s]).toString();
        clearIr (s);
        if (path.isEmpty()) continue;
        loadIr (s, juce::File (path));
        apvts.state.setProperty (pathIds[s], path, nullptr);   // Pfad auch dann behalten, wenn die Datei gerade fehlt
    }
}

juce::AudioProcessorEditor* AtlasAudioProcessor::createEditor() { return new kb::ScaledEditor (*this, new AtlasAudioProcessorEditor (*this)); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AtlasAudioProcessor(); }
