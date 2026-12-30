#pragma once

// Welche Box steckt in einer fertigen Aufnahme? Amp und Spiel färben breit und glatt, eine Box samt Mikrofon hinterlässt
// dagegen ein feines, festes Muster aus Zacken. Wie stark Amp und Spiel streuen, ist an 1559 Aufnahmen gelernt;
// verglichen wird mit jeder IR der eigenen Sammlung. Ist die Box nicht dabei, bleibt eine Schätzung.
// Danach lässt sich die alte Box herausrechnen und eine andere einsetzen.

#include "IrTools.h"
#include "Library.h"

namespace boxear
{
constexpr int numFine = 154;                                         // 90 Hz … 7,5 kHz, 24 je Oktave
constexpr int order = 13, size = 1 << order, numBins = size / 2 + 1; // 48 kHz
using Fine = std::array<float, numFine>;
using Bins = std::vector<double>;                                    // Leistung je Bin
inline double fineFreq (int i) { return 90.0 * std::pow (2.0, i / 24.0); }

Bins spectrum (const std::vector<float>& x48);                       // mittleres Spektrum der gespielten Stellen
Bins spectrum (const irtools::Buf& ir, double rate);                 // Frequenzgang einer IR
Fine fine (const Bins&);                                             // auf 1/16 Oktave geglättet, ohne Mittelwert
irtools::Curve level (const std::vector<float>& x48);                // Leistung je 1/6 Oktave (wie bei Klangbild Lupe)

class Model
{
public:
    static const Model& get();
    double mismatch (const Fine& heard, const Fine& box) const;      // −2 log der Wahrscheinlichkeit
    double unknown (const Fine& heard) const;                        // dasselbe für „irgendeine andere Box“
    Fine guess (const Fine& heard) const;                            // wahrscheinlichste Box, wenn sie nicht in der Sammlung ist
private:
    Model();
    using Matrix = std::vector<double>;                              // numFine × numFine
    static Matrix precision (Matrix c, double& logDet);
    static double form (const Matrix& k, const std::vector<double>& r);
    std::vector<double> amp, box;
    Matrix ampK, allK, gain;
    double ampDet = 0, allDet = 0;
};

//==============================================================================
// Die alte Box: Frequenzgang in dB, fein genug für einzelne Zacken
struct Old
{
    static constexpr int points = 481;                               // 20 Hz … 20 kHz, 48 je Oktave
    static double freq (int i) { return 20.0 * std::pow (2.0, i / 48.0); }
    juce::String name;
    bool guessed = false;                                            // geschätzt statt wiedererkannt
    std::array<float, points> db {};
    irtools::Curve heard {}; bool hasHeard = false;                  // Spektrum der Aufnahme
    bool isEmpty() const { return name.isEmpty(); }
    float at (double f) const;
    irtools::Curve curve() const;                                    // für die Anzeige
    static Old fromIr (const juce::String& name, const irtools::Buf&, double rate);
    static Old fromFine (const juce::String& name, const Fine&);
    juce::String toText() const;
    static Old fromText (const juce::String&);
};

// Eine IR, die aus der Aufnahme mit der alten Box eine mit der neuen macht. Minimalphasig, gleich laut wie vorher
irtools::Buf swap (const irtools::Buf& fresh, const Old& old, double rate);

//==============================================================================
// Zuhören: sammelt nur Stellen, an denen etwas zu hören ist
class Listener
{
public:
    static constexpr double most = 24.0, least = 6.0;                // Sekunden
    void start (double sampleRate);                                  // Message-Thread
    void cancel();
    bool isOn() const { return on.load(); }
    bool isFull() const { return seconds() >= most - 0.01; }
    double seconds() const { return filled.load() / sr; }
    void feed (const float* l, const float* r, int n);               // Audio-Thread
    std::vector<float> finish();                                     // Message-Thread: 48 kHz, mono
private:
    juce::SpinLock lock;
    std::vector<float> tape;
    std::atomic<bool> on { false };
    std::atomic<int> filled { 0 };
    double sr = 48000;
};

//==============================================================================
class Detective : private juce::Thread
{
public:
    struct Candidate { std::shared_ptr<const IrEntry> entry; float chance = 0; };
    struct Result
    {
        bool ok = false;
        std::vector<Candidate> best;                                 // höchstens fünf
        float sure = 0;                                              // Wahrscheinlichkeit für den ersten und alle, die praktisch gleich klingen
        Old guess;                                                   // Mischung aller Möglichkeiten
        irtools::Curve heard {};
    };
    Detective() : juce::Thread ("Klangbild Box-Erkennung") {}
    ~Detective() override { stopThread (8000); }
    void start (std::vector<float> audio48, std::vector<std::shared_ptr<const IrEntry>> collection);
    bool isBusy() const { return isThreadRunning(); }
    float progress() const { return done.load(); }
    std::function<void()> onDone;                                    // Message-Thread
    Result take() { const juce::ScopedLock sl (lock); return std::exchange (result, {}); }
private:
    void run() override;
    std::vector<float> audio;
    std::vector<std::shared_ptr<const IrEntry>> list;
    std::map<juce::String, Fine> known;                              // schon ausgewertete IRs (Pfad)
    juce::CriticalSection lock;
    Result result;
    std::atomic<float> done { 0 };
    JUCE_DECLARE_WEAK_REFERENCEABLE (Detective)
};
} // namespace boxear
