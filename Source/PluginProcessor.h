#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "IrTools.h"
#include "Library.h"
#include "BoxEar.h"
#include "MixFit.h"

class AtlasAudioProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    static constexpr int numBands = 4;

    AtlasAudioProcessor();
    ~AtlasAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    bool loadIr (int slot, const juce::File&);
    void clearIr (int slot);
    irtools::Buf slotIr (int slot, double& rate, juce::String& name) const;    // unbearbeitet
    bool exportWav (const juce::File&) const;     // genau die IR, die gerade zu hören ist (24 Bit)
    void updateNow();                             // Regleränderungen sofort übernehmen

    struct SlotInfo { bool loaded = false; juce::String name, details, error; juce::File file; irtools::Curve curve {}; };
    struct View
    {
        std::array<SlotInfo, 2> slot;
        irtools::Curve curve {};
        irtools::Buf ir;
        double rate = 48000;
        juce::String alignment;
        bool swapping = false;                     // Box tauschen: ir enthält auch das Herausrechnen der alten Box
        irtools::Curve old {};
    };
    View getView() const;
    std::atomic<int> viewVersion { 0 };

    //==========================================================================
    // Mikrofonfahrt (Message-Thread)
    void setSeries (mic::Series);                 // leer = keine
    mic::Series getSeries() const { const juce::ScopedLock sl (lock); return series; }
    irtools::Curve seriesCurve (float position) const;
    void setMicMode (bool);                       // true = die Fahrt ist zu hören statt Fach A und B
    static void sortByBrightness (mic::Series&);
    std::atomic<int> seriesVersion { 0 };

    //==========================================================================
    // Box tauschen und Mix (alles Message-Thread). Beide hören eine Weile auf die Spur, auf der Atlas liegt
    enum Hearing { nothing = 0, forBox, forMix };
    void listen (Hearing);
    void stopListening();                         // genug gehört: auswerten, zu wenig: verwerfen
    Hearing hearing() const { return what; }
    const boxear::Listener& ear() const { return listener; }
    void tick();                                  // regelmäßig: volles Band auswerten
    bool isThinking() const { return detective.isBusy() || mixReader.isBusy(); }
    void setOldBox (boxear::Old);                 // leer = keine
    void setOldBox (const juce::String& name, const irtools::Buf&, double rate);
    const boxear::Old& getOldBox() const { return old; }
    const boxear::Detective::Result& getClues() const { return clues; }
    juce::String getVerdict() const { return verdict; }
    irtools::Curve beforeBox (const irtools::Curve* amp) const;       // Spektrum vor der Box: aus der Aufnahme, sonst Amp plus Spiel

    const mixfit::Mix& getMix() const { return mix; }
    void setMix (mixfit::Mix);
    void readMix (const juce::File&);             // im Hintergrund
    void forgetMix();
    std::atomic<int> earVersion { 0 };

    // Filterkette der Bearbeitung – für Ton und Anzeige dieselbe
    std::vector<eq::Coeffs> editFilters (double rate) const;
    float value (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    static juce::String bandId (int band, const char* what) { return "b" + juce::String (band + 1) + "_" + what; }

    juce::AudioProcessorValueTreeState apvts;
    IrLibrary library;
    std::atomic<float> vuL { 0 }, vuR { 0 }, meterL { 0 }, meterR { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void rebuild (bool force);
    std::vector<float> editSnapshot() const;

    struct Slot { irtools::Buf raw; double rate = 48000; juce::File file; juce::String error; bool loaded = false; int serial = 0; };
    std::array<Slot, 2> slots;
    mutable juce::CriticalSection lock;            // wird nie im Audio-Thread benutzt
    int serial = 0;
    std::vector<float> lastSnapshot;

    // Zwischenstand vor Mischung und EQ, damit Ziehen im Graph flüssig bleibt
    std::array<irtools::Buf, 2> stage;
    std::array<std::vector<double>, 2> stageKey;
    View view;

    boxear::Listener listener;
    boxear::Detective detective;
    boxear::Detective::Result clues;
    boxear::Old old;
    int oldSerial = 0;
    Hearing what = nothing;
    juce::String verdict;
    void useClues();

    class MixReader : private juce::Thread
    {
    public:
        MixReader() : juce::Thread ("Klangbild Mix") {}
        ~MixReader() override { stopThread (8000); }
        void start (const juce::File& f) { stopThread (8000); file = f; startThread(); }
        bool isBusy() const { return isThreadRunning(); }
        std::function<void (mixfit::Mix)> onDone;  // Message-Thread; ok = false: nicht lesbar
    private:
        void run() override;
        juce::File file;
        JUCE_DECLARE_WEAK_REFERENCEABLE (MixReader)
    } mixReader;
    mixfit::Mix mix;

    mic::Series series;
    std::vector<irtools::Buf> raster;
    std::array<mic::Fir, 2> fir;                  // links, rechts
    std::atomic<bool> micOn { false };
    bool micMode = false;
    void updateFir();

    juce::dsp::Convolution conv;
    std::atomic<bool> active { false };
    juce::SmoothedValue<float> smOut;
    std::atomic<float>* pOut = nullptr;
    float vuStateL = 0, vuStateR = 0, vuCoef = 0.001f;
    double sr = 48000.0;
    int maxBlock = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AtlasAudioProcessor)
};
