// Selbsttest: erzeugt künstliche Boxen-IRs, prüft Ton, Export und Projektspeicher und rendert die Oberfläche.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/ScaledEditor.h"
#include <iostream>

static int fails = 0;
static void check (bool ok, const juce::String& t) { std::cout << (ok ? "ok    " : "FEHLER ") << t << std::endl; if (! ok) ++fails; }

static void writeWav (const juce::File& f, const irtools::Buf& b, double rate)
{
    f.getParentDirectory().createDirectory(); f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (f.createOutputStream().release(), rate, 1, 24, {}, 0));
    const float* c[] = { b.data() };
    w->writeFromFloatArrays (c, 1, (int) b.size());
}

static irtools::Buf cabinet (juce::Random& r, double rate, double bright, double body, int delay)
{
    irtools::Buf b ((size_t) (rate * 0.2), 0.0f);
    b[(size_t) delay] = 0.8f;
    for (int k = 1; k < 8; ++k) b[(size_t) (delay + r.nextInt (400) + 4)] += (r.nextFloat() - 0.5f) * 0.3f;
    using namespace eq;
    for (auto& c : { makeHighPass (rate, 75, 0.9), makePeak (rate, 110 + r.nextInt (40), 1.4, body), makePeak (rate, 420, 0.9, -4.0 - r.nextFloat() * 3),
                     makePeak (rate, 2300 + r.nextInt (1400), 1.3, bright), makeLowPass (rate, 4300 + 350 * bright, 1.1), makeLowPass (rate, 5200 + 350 * bright, 0.8) })
        irtools::filter (b, c);
    irtools::normalise (b);
    return b;
}

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
static void set (AtlasAudioProcessor& p, const juce::String& id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }

// Impuls durch das Plugin schicken
static juce::AudioBuffer<float> impulse (AtlasAudioProcessor& p, int n, int block)
{
    juce::AudioBuffer<float> out (2, n); out.clear();
    juce::MidiBuffer m;
    for (int i = 0; i < 200; ++i) { juce::AudioBuffer<float> z (2, block); z.clear(); p.processBlock (z, m); if (i % 20 == 0) juce::Thread::sleep (5); }
    out.setSample (0, 0, 1.0f); out.setSample (1, 0, 0.5f);
    for (int pos = 0; pos < n; pos += block)
    {
        juce::AudioBuffer<float> b (out.getArrayOfWritePointers(), 2, pos, juce::jmin (block, n - pos));
        p.processBlock (b, m);
    }
    return out;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "atlas_test"));
    dir.deleteRecursively();
    juce::Random r (42);
    const char* spk[] = { "V30", "Greenback", "Creamback", "G12T75", "Alnico Blue", "Jensen C12N", "EVM12L" };
    const char* mic[] = { "SM57", "R121", "MD421", "U87", "E906" };
    for (int s = 0; s < 7; ++s)
        for (int m = 0; m < 5; ++m)
            for (int d = 0; d < 3; ++d)
                writeWav (dir.getChildFile (juce::String (spk[s])).getChildFile (juce::String (spk[s]) + " " + mic[m] + " " + juce::String (d * 2) + " cm.wav"),
                          cabinet (r, d == 1 ? 44100 : 48000, 1.0 + s * 0.7 + r.nextFloat() * 4 - d - (m == 1 ? 3 : 0), 6.0 - s * 0.5 + r.nextFloat() * 3 - d * 1.5, 10 + 20 * m), d == 1 ? 44100 : 48000);
    dir.getChildFile ("kaputt.wav").replaceWithText ("keine Audiodatei");
    irtools::Buf longFile (48000 * 6, 0.1f);
    writeWav (dir.getChildFile ("zu lang.wav"), longFile, 48000);

    AtlasAudioProcessor p;
    p.setPlayConfigDetails (2, 2, 48000, 256);
    p.prepareToPlay (48000, 256);
    {
        auto o = impulse (p, 512, 256);
        check (std::abs (o.getSample (0, 0) - 1.0f) < 1e-4f, "Ohne IR laeuft das Signal unveraendert durch");
    }
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    p.library.scan (dir);
    while (p.library.isScanning()) juce::Thread::sleep (5);
    const auto all = p.library.snapshot();
    std::cout << all.size() << " IRs in " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0) << " ms\n";
    check (all.size() == 105 && p.library.skipped == 2, "Bibliothek: 105 gelesen, 2 uebersprungen");

    const auto fa = dir.getChildFile ("V30/V30 SM57 0 cm.wav"), fb = dir.getChildFile ("Greenback/Greenback R121 2 cm.wav");
    check (p.loadIr (0, fa) && p.loadIr (1, fb), "A und B geladen");
    set (p, "b1_gain", 4); set (p, "b3_gain", -5); set (p, "b3_freq", 2500); set (p, "lowcut", 80); set (p, "highcut", 7000); set (p, "length", 60); set (p, "size", 110);
    p.updateNow();
    auto v = p.getView();
    check (v.ir.size() == 2880, "Laenge 60 ms = 2880 Samples");
    for (int block : { 256, 64, 200 })
    {
        auto o = impulse (p, 4096, block);
        float e = 0, eR = 0;
        for (int i = 0; i < 4096; ++i)
        {
            const float want = i < (int) v.ir.size() ? v.ir[(size_t) i] : 0.0f;
            e = juce::jmax (e, std::abs (o.getSample (0, i) - want)); eR = juce::jmax (eR, std::abs (o.getSample (1, i) - want * 0.5f));
        }
        check (e < 1e-4f && eR < 1e-4f, "Ton = angezeigte IR, ohne Latenz, Stereo getrennt (Block " + juce::String (block) + ", Fehler " + juce::String (e, 7) + ")");
    }
    const auto ex = dir.getChildFile ("export.wav");
    check (p.exportWav (ex), "Export geschrieben");
    {
        irtools::Buf m; double rate = 0; float e = 1;
        if (IrLibrary::read (ex, m, rate) && m.size() == v.ir.size()) { e = 0; for (size_t i = 0; i < m.size(); ++i) e = juce::jmax (e, std::abs (m[i] - v.ir[i])); }
        check (std::abs (rate - 48000) < 0.5 && e < 1e-6f, "Export = gehoerte IR (24 Bit)");
    }

    // Boxengröße verschiebt Resonanzen, Minimalphase ändert den Frequenzgang nicht
    {
        irtools::Buf s (9600, 0.0f); s[200] = 1; irtools::filter (s, eq::makePeak (48000, 1000, 6, 18));
        auto peakAt = [] (const irtools::Buf& b, double sr) { auto c = irtools::analyse (b, sr); return irtools::pointFreq ((int) (std::max_element (c.begin(), c.end()) - c.begin())); };
        const double f = peakAt (irtools::resample (s, 1.0 / 1.25), 48000);
        check (std::abs (f - 800) < 40, "Boxengroesse 125 %: Resonanz 1000 Hz -> " + juce::String (f, 0) + " Hz");
        const auto g = irtools::resample (s, 44100.0 / 48000.0);
        check (std::abs (peakAt (g, 48000) - 1000.0 * 44100 / 48000) < 40, "Umrechnung der Samplerate");
        const auto mp = irtools::minimumPhase (s);
        const auto c1 = irtools::analyse (s, 48000), c2 = irtools::analyse (mp, 48000);
        check (irtools::distance (c1, c2) < 0.1f && std::abs (mp[0]) > 0.5f, "Minimalphase: gleicher Frequenzgang, Vorlauf weg (Abweichung " + juce::String (irtools::distance (c1, c2), 4) + " dB)");
    }
    set (p, "edit", 0); p.updateNow();
    check (p.getView().ir.size() > 9000, "Original: Kuerzung aus");
    set (p, "edit", 1); p.updateNow();

    // Projekt speichern und laden, andere Samplerate, fehlende Datei
    juce::MemoryBlock mb; p.getStateInformation (mb);
    {
        AtlasAudioProcessor q; q.setPlayConfigDetails (2, 2, 48000, 256);
        q.setStateInformation (mb.getData(), (int) mb.getSize()); q.prepareToPlay (48000, 256);
        const auto w = q.getView();
        check (w.ir == v.ir, "Projekt geladen: identische IR");
        q.prepareToPlay (96000, 512);
        const auto w2 = q.getView();
        check (irtools::distance (w2.curve, v.curve) < 0.6f, "96 kHz klingt gleich (Abweichung " + juce::String (irtools::distance (w2.curve, v.curve), 3) + " dB)");
        const auto moved = fa.getSiblingFile ("weg.bak"); fa.moveFileTo (moved);
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        check (! q.getView().slot[0].loaded && q.getView().slot[0].error.isNotEmpty(), "Fehlende Datei wird gemeldet");
        juce::MemoryBlock mb2; q.getStateInformation (mb2);
        moved.moveFileTo (fa);
        q.setStateInformation (mb2.getData(), (int) mb2.getSize());
        check (q.getView().slot[0].loaded, "Pfad bleibt erhalten, bis die Datei wieder da ist");
    }
    {
        const double t = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 20; ++i) { set (p, "b3_gain", -5.0f + (float) i * 0.1f); p.updateNow(); }
        const double t2 = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 10; ++i) { set (p, "size", 100.0f + (float) i); p.updateNow(); }
        std::cout << "EQ-Schritt " << (t2 - t) / 20 << " ms, Groesse-Schritt " << (juce::Time::getMillisecondCounterHiRes() - t2) / 10 << " ms\n";
    }
    set (p, "b3_gain", 4.5f); set (p, "b3_freq", 2800); set (p, "b2_gain", -3.5f); set (p, "size", 100); set (p, "length", 150);
    p.updateNow();
    ex.deleteFile();

    IrLibrary::settings().setValue ("favoriten", "");
    for (size_t i : { 3u, 20u, 41u, 77u }) if (! IrLibrary::isFavourite (all[i]->file)) IrLibrary::toggleFavourite (all[i]->file);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    ed->setVisible (true);
    auto& inner = dynamic_cast<AtlasAudioProcessorEditor&> (dynamic_cast<kb::ScaledEditor&> (*ed).getInner());
    p.vuL = p.vuR = 0.09f;
    const char* names[] = { "kurve", "impuls", "karte" };
    for (int m = 0; m < 3; ++m)
    {
        inner.setMode ((atlas::Display::Mode) m);
        for (int i = 0; i < 10; ++i) { p.vuL = p.vuR = 0.09f + 0.001f * (float) i; pump (60); }
        const auto out = dir.getSiblingFile (juce::String ("ui_") + names[m] + ".png"); out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.6f), os);
    }
    check (inner.getNumRows() == 105, "Liste zeigt 105 Zeilen");
    ed.reset();
    std::cout << (fails == 0 ? "ALLES BESTANDEN" : "FEHLER: " + std::to_string (fails)) << std::endl;
    return fails;
}
