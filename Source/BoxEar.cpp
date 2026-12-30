#include "BoxEar.h"
#include "BoxEarData.h"
#include "MixFit.h"

namespace boxear
{
//==============================================================================
Bins spectrum (const std::vector<float>& x)
{
    constexpr int hop = 2048;
    const int frames = ((int) x.size() - size) / hop + 1;
    if (frames < 8) return {};
    juce::dsp::FFT fft (order);
    std::vector<float> d ((size_t) size * 2);
    std::vector<std::vector<float>> all ((size_t) frames);
    std::vector<float> total ((size_t) frames);
    for (int t = 0; t < frames; ++t)
    {
        std::fill (d.begin(), d.end(), 0.0f);
        for (int i = 0; i < size; ++i) d[(size_t) i] = x[(size_t) (t * hop + i)] * (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (size - 1)));
        fft.performFrequencyOnlyForwardTransform (d.data(), true);
        auto& p = all[(size_t) t];
        p.resize ((size_t) numBins);
        double e = 0;
        for (int i = 0; i < numBins; ++i) { p[(size_t) i] = d[(size_t) i] * d[(size_t) i]; if (i >= 14) e += p[(size_t) i]; }
        total[(size_t) t] = (float) (10.0 * std::log10 (e + 1.0e-9));
    }
    auto sorted = total;
    std::sort (sorted.begin(), sorted.end());
    const float limit = sorted[(size_t) (0.95 * (double) (sorted.size() - 1))] - 30.0f;
    Bins m ((size_t) numBins, 0.0);
    int n = 0;
    for (int t = 0; t < frames; ++t)
        if (total[(size_t) t] > limit) { ++n; for (int i = 0; i < numBins; ++i) m[(size_t) i] += all[(size_t) t][(size_t) i]; }
    for (double& v : m) v /= juce::jmax (1, n);
    return m;
}

Bins spectrum (const irtools::Buf& ir, double rate)
{
    constexpr int o = 16, M = 1 << o;
    static thread_local juce::dsp::FFT fft (o);
    std::vector<float> d ((size_t) M * 2, 0.0f);
    std::copy_n (ir.begin(), juce::jmin ((int) ir.size(), M, (int) (rate * 0.5)), d.begin());
    double e = 0;
    for (int i = 0; i < M; ++i) e += (double) d[(size_t) i] * d[(size_t) i];
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    Bins b ((size_t) numBins);
    for (int i = 0; i < numBins; ++i)
    {
        const double x = juce::jmin ((double) M / 2, i * 48000.0 / size * M / rate);
        const int k = juce::jmin (M / 2 - 1, (int) x);
        const double p = (double) d[(size_t) k] * d[(size_t) k], q = (double) d[(size_t) k + 1] * d[(size_t) k + 1];
        b[(size_t) i] = (p + (x - k) * (q - p)) / (e + 1.0e-20);
    }
    return b;
}

// Mittlere Leistung in einem Band, anteilig an den Rändern
static double band (const std::vector<double>& cum, double centre, double octaves)
{
    constexpr double bin = 48000.0 / size;
    const double lo = centre * std::pow (2.0, -octaves / 2) / bin + 0.5, hi = juce::jmax (centre * std::pow (2.0, octaves / 2) / bin + 0.5, lo + 1.0);
    auto at = [&cum] (double x) { x = juce::jlimit (0.0, (double) cum.size() - 1.001, x); const auto k = (size_t) x; return cum[k] + (x - (double) k) * (cum[k + 1] - cum[k]); };
    return (at (hi) - at (lo)) / (hi - lo);
}
static std::vector<double> cumulate (const Bins& b)
{
    std::vector<double> c (b.size() + 1, 0.0);
    for (size_t i = 0; i < b.size(); ++i) c[i + 1] = c[i] + b[i];
    return c;
}

Fine fine (const Bins& b)
{
    Fine f {};
    if (b.empty()) return f;
    const auto c = cumulate (b);
    double m = 0;
    for (int i = 0; i < numFine; ++i) { f[(size_t) i] = (float) (10.0 * std::log10 (band (c, fineFreq (i), 1.0 / 16.0) + 1.0e-14)); m += f[(size_t) i] / numFine; }
    for (float& v : f) v -= (float) m;
    return f;
}

irtools::Curve level (const std::vector<float>& x)
{
    irtools::Curve r {};
    const auto b = spectrum (x);
    if (b.empty()) return r;
    const auto c = cumulate (b);
    for (int i = 0; i < irtools::numPoints; ++i) { const double f = irtools::pointFreq (i); r[(size_t) i] = (float) (10.0 * std::log10 (band (c, f, 1.0 / 6.0) * f + 1.0e-12)); }
    const float m = irtools::bandMean (r, 100, 5000);
    for (float& v : r) v = juce::jmax (-90.0f, v - m);
    return r;
}

//==============================================================================
const Model& Model::get() { static const Model m; return m; }

Model::Model()
{
    juce::MemoryOutputStream os;
    juce::Base64::convertFromBase64 (os, juce::StringRef (data::text()));
    const auto* p = static_cast<const juce::uint8*> (os.getData());
    size_t at = 0;
    auto next = [&] { const auto v = (juce::int16) juce::ByteOrder::littleEndianShort (p + at); at += 2; return (double) v; };
    constexpr size_t n = numFine;
    jassert (os.getDataSize() == 2 * (2 * n + n * (n + 1)));
    for (auto* v : { &amp, &box }) for (size_t i = 0; i < n; ++i) v->push_back (next() * 0.005);
    Matrix a (n * n), b (n * n);
    for (auto [m, scale] : { std::pair { &a, (double) data::ampScale }, { &b, (double) data::boxScale } })
        for (size_t i = 0; i < n; ++i) for (size_t k = i; k < n; ++k) (*m)[i * n + k] = (*m)[k * n + i] = next() * scale;
    Matrix both (n * n);
    for (size_t i = 0; i < n * n; ++i) both[i] = a[i] + b[i];
    for (size_t i = 0; i < n; ++i) { a[i * n + i] += 0.5; both[i * n + i] += 0.5; }
    ampK = precision (a, ampDet);
    allK = precision (both, allDet);
    gain.assign (n * n, 0.0);
    for (size_t i = 0; i < n; ++i) for (size_t k = 0; k < n; ++k) { const double v = b[i * n + k]; for (size_t j = 0; j < n; ++j) gain[i * n + j] += v * allK[k * n + j]; }
}

// Inverse über Cholesky, danach die unbekannte Lautstärke herausnehmen (Raum ohne Mittelwert)
Model::Matrix Model::precision (Matrix c, double& logDet)
{
    constexpr size_t n = numFine;
    logDet = 0;
    for (size_t j = 0; j < n; ++j)
    {
        for (size_t k = 0; k < j; ++k) c[j * n + j] -= c[j * n + k] * c[j * n + k];
        const double d = std::sqrt (juce::jmax (1.0e-9, c[j * n + j]));
        c[j * n + j] = d; logDet += 2.0 * std::log (d);
        for (size_t i = j + 1; i < n; ++i)
        {
            for (size_t k = 0; k < j; ++k) c[i * n + j] -= c[i * n + k] * c[j * n + k];
            c[i * n + j] /= d;
        }
    }
    Matrix inv (n * n, 0.0);
    std::vector<double> y (n);
    for (size_t col = 0; col < n; ++col)
    {
        for (size_t i = 0; i < n; ++i) { double s = i == col ? 1.0 : 0.0; for (size_t k = 0; k < i; ++k) s -= c[i * n + k] * y[k]; y[i] = s / c[i * n + i]; }
        for (size_t i = n; i-- > 0;) { double s = y[i]; for (size_t k = i + 1; k < n; ++k) s -= c[k * n + i] * inv[k * n + col]; inv[i * n + col] = s / c[i * n + i]; }
    }
    std::vector<double> row (n, 0.0);
    double sum = 0;
    for (size_t i = 0; i < n; ++i) { for (size_t k = 0; k < n; ++k) row[i] += inv[i * n + k]; sum += row[i]; }
    for (size_t i = 0; i < n; ++i) for (size_t k = 0; k < n; ++k) inv[i * n + k] -= row[i] * row[k] / sum;
    logDet += std::log (sum / (double) n);
    return inv;
}

double Model::form (const Matrix& k, const std::vector<double>& r)
{
    double q = 0;
    for (size_t i = 0; i < r.size(); ++i) { double s = 0; const double* row = k.data() + i * numFine; for (size_t j = 0; j < r.size(); ++j) s += row[j] * r[j]; q += s * r[i]; }
    return q;
}
double Model::mismatch (const Fine& heard, const Fine& b) const
{
    std::vector<double> r ((size_t) numFine);
    for (size_t i = 0; i < r.size(); ++i) r[i] = heard[i] - amp[i] - b[i];
    return form (ampK, r) + ampDet;
}
double Model::unknown (const Fine& heard) const
{
    std::vector<double> r ((size_t) numFine);
    for (size_t i = 0; i < r.size(); ++i) r[i] = heard[i] - amp[i] - box[i];
    return form (allK, r) + allDet;
}
Fine Model::guess (const Fine& heard) const
{
    Fine g {};
    for (size_t i = 0; i < g.size(); ++i)
    {
        double s = box[i];
        for (size_t k = 0; k < g.size(); ++k) s += gain[i * numFine + k] * (heard[k] - amp[k] - box[k]);
        g[i] = (float) s;
    }
    return g;
}

//==============================================================================
float Old::at (double f) const
{
    const double x = juce::jlimit (0.0, (double) points - 1.001, 48.0 * std::log2 (juce::jmax (1.0, f) / 20.0));
    const auto k = (size_t) x;
    return db[k] + (float) (x - (double) k) * (db[k + 1] - db[k]);
}
irtools::Curve Old::curve() const
{
    irtools::Curve c {};
    for (int i = 0; i < irtools::numPoints; ++i)                     // wie die anderen Kurven auf 1/6 Oktave geglättet
    {
        const double f = irtools::pointFreq (i);
        double s = 0;
        for (int k = -4; k <= 4; ++k) s += std::pow (10.0, 0.1 * at (f * std::pow (2.0, k / 48.0)));
        c[(size_t) i] = (float) (10.0 * std::log10 (s / 9.0));
    }
    const float m = irtools::bandMean (c, 100, 5000);
    for (float& v : c) v -= m;
    return c;
}
Old Old::fromIr (const juce::String& name, const irtools::Buf& ir, double rate)
{
    constexpr int o = 16, M = 1 << o;
    juce::dsp::FFT fft (o);
    std::vector<float> d ((size_t) M * 2, 0.0f);
    std::copy_n (ir.begin(), juce::jmin ((int) ir.size(), M), d.begin());
    fft.performFrequencyOnlyForwardTransform (d.data(), true);
    std::vector<double> cum ((size_t) M / 2 + 2, 0.0);
    for (int i = 0; i <= M / 2; ++i) cum[(size_t) i + 1] = cum[(size_t) i] + (double) d[(size_t) i] * d[(size_t) i];
    Old r;
    r.name = name;
    double m = 0; int n = 0;
    for (int i = 0; i < points; ++i)                                 // 1/24 Oktave
    {
        const double f = freq (i), bin = rate / M, lo = juce::jmin (M / 2.0 - 1, f * std::pow (2.0, -1.0 / 48) / bin + 0.5), hi = juce::jlimit (lo + 1.0, juce::jmax (lo + 1.0, M / 2.0), f * std::pow (2.0, 1.0 / 48) / bin + 0.5);
        auto at = [&cum] (double x) { x = juce::jlimit (0.0, (double) cum.size() - 1.001, x); const auto k = (size_t) x; return cum[k] + (x - (double) k) * (cum[k + 1] - cum[k]); };
        r.db[(size_t) i] = (float) (10.0 * std::log10 ((at (hi) - at (lo)) / (hi - lo) + 1.0e-14));
        if (f >= 100 && f <= 5000) { m += r.db[(size_t) i]; ++n; }
    }
    for (float& v : r.db) v = juce::jmax (-90.0f, v - (float) (m / n));
    return r;
}
Old Old::fromFine (const juce::String& name, const Fine& b)
{
    // außerhalb des gehörten Bereichs so weiter wie eine durchschnittliche Box
    Old r;
    r.name = name; r.guessed = true;
    const auto& whole = boxfit::target (boxfit::balanced);           // Amp plus Box …
    auto average = [&whole] (double f)
    {
        const double x = juce::jlimit (0.0, irtools::numPoints - 1.001, std::log (f / 20.0) / std::log (1000.0) * (irtools::numPoints - 1));
        const auto k = (size_t) x;
        return (double) whole[k] + (x - (double) k) * (whole[k + 1] - whole[k]);
    };
    const double top = fineFreq (numFine - 1);
    double m = 0; int n = 0;
    for (int i = 0; i < points; ++i)
    {
        const double f = freq (i), x = juce::jlimit (0.0, numFine - 1.001, 24.0 * std::log2 (f / 90.0));
        const auto k = (size_t) x;
        double v = b[k] + (x - (double) k) * (b[k + 1] - b[k]);
        if (f < 90.0) v += (average (f) - average (90.0)) * 0.8;      // … davon macht der Amp unten und oben rund ein Fünftel aus
        if (f > top)  v += (average (f) - average (top)) * 0.8;
        r.db[(size_t) i] = (float) v;
        if (f >= 100 && f <= 5000) { m += v; ++n; }
    }
    for (float& v : r.db) v -= (float) (m / n);
    return r;
}
juce::String Old::toText() const
{
    juce::MemoryOutputStream os;
    os.writeInt (1); os.writeString (name); os.writeBool (guessed); os.writeBool (hasHeard);
    for (float v : db) os.writeShort ((short) juce::jlimit (-32000, 32000, juce::roundToInt (v * 100.0f)));
    for (float v : heard) os.writeShort ((short) juce::jlimit (-32000, 32000, juce::roundToInt (v * 100.0f)));
    return juce::Base64::toBase64 (os.getData(), os.getDataSize());
}
Old Old::fromText (const juce::String& t)
{
    Old r;
    juce::MemoryOutputStream os;
    if (t.isEmpty() || ! juce::Base64::convertFromBase64 (os, t)) return r;
    juce::MemoryInputStream is (os.getData(), os.getDataSize(), false);
    if (is.readInt() != 1) return r;
    const auto name = is.readString();
    r.guessed = is.readBool(); r.hasHeard = is.readBool();
    if (is.getNumBytesRemaining() < 2 * (points + irtools::numPoints)) return r;
    for (float& v : r.db) v = is.readShort() * 0.01f;
    for (float& v : r.heard) v = is.readShort() * 0.01f;
    r.name = name;
    return r;
}

//==============================================================================
irtools::Buf swap (const irtools::Buf& fresh, const Old& old, double rate)
{
    if (fresh.empty() || old.isEmpty()) return fresh;
    int o = 14;
    while ((1 << o) < (int) fresh.size() * 2 && o < 17) ++o;
    const int n = 1 << o;
    juce::dsp::FFT fft (o);
    using C = juce::dsp::Complex<float>;
    std::vector<C> a ((size_t) n), b ((size_t) n);
    for (size_t i = 0; i < juce::jmin (fresh.size(), a.size()); ++i) a[i] = { fresh[i], 0.0f };
    fft.perform (a.data(), b.data(), false);

    // Neue durch alte Box, in dB. Beide auf ihren Mittelwert bezogen
    std::vector<double> db ((size_t) n / 2 + 1);
    double m = 0, ws = 0;
    for (int i = 0; i <= n / 2; ++i)
    {
        const double f = i * rate / n;
        db[(size_t) i] = 20.0 * std::log10 ((double) std::abs (b[(size_t) i]) + 1.0e-9);
        if (f >= 100 && f <= 5000) { m += db[(size_t) i] / f; ws += 1.0 / f; }        // jede Oktave zählt gleich
    }
    m /= ws;
    std::vector<float> mag ((size_t) n / 2 + 1);
    for (int i = 0; i <= n / 2; ++i)
    {
        const double f = i * rate / n;
        double v = db[(size_t) i] - m - old.at (f);
        // Wo die Aufnahme kaum noch etwas enthält, wird nicht aufgedreht, sonst käme nur Rauschen
        const double most = 14.0 - 12.0 / (1.0 + std::pow (f / 60.0, 4.0)) - 14.0 / (1.0 + std::pow (9000.0 / juce::jmax (1.0, f), 6.0));
        v = v > most - 6.0 ? most - 6.0 + 6.0 * std::tanh ((v - most + 6.0) / 6.0) : juce::jmax (-60.0, v);
        mag[(size_t) i] = (float) v;
    }

    // Lautstärke: Das Ergebnis soll so laut sein wie die Aufnahme
    irtools::Curve before = old.heard, after {};
    if (! old.hasHeard) { before = mixfit::beforeBox (nullptr); const auto oc = old.curve(); for (size_t i = 0; i < before.size(); ++i) before[i] += oc[i]; }
    for (int i = 0; i < irtools::numPoints; ++i)
    {
        const double f = irtools::pointFreq (i), half = std::pow (2.0, 1.0 / 12.0);
        const int lo = juce::jlimit (0, n / 2, (int) (f / half * n / rate)), hi = juce::jlimit (lo, n / 2, (int) std::ceil (f * half * n / rate));
        double s = 0;
        for (int k = lo; k <= hi; ++k) s += std::pow (10.0, 0.1 * mag[(size_t) k]);
        after[(size_t) i] = before[(size_t) i] + (float) (10.0 * std::log10 (s / (hi - lo + 1)));
    }
    const float g = mixfit::loudness (before) - mixfit::loudness (after);

    // Minimalphasig machen (reelles Cepstrum)
    for (int i = 0; i < n; ++i) a[(size_t) i] = { (float) ((mag[(size_t) (i <= n / 2 ? i : n - i)] + g) * 0.11512925), 0.0f };
    fft.perform (a.data(), b.data(), true);
    for (int i = 0; i < n; ++i) b[(size_t) i] = { b[(size_t) i].real() * (i == 0 || i == n / 2 ? 1.0f : i < n / 2 ? 2.0f : 0.0f), 0.0f };
    fft.perform (b.data(), a.data(), false);
    for (auto& v : a) v = std::exp (v);
    fft.perform (a.data(), b.data(), true);
    irtools::Buf out ((size_t) juce::jmin (n / 2, juce::jmax ((int) fresh.size(), (int) (rate * 0.08))));
    for (size_t i = 0; i < out.size(); ++i) out[i] = b[i].real();
    const int fade = (int) out.size() / 5;
    for (int i = 0; i < fade; ++i) out[out.size() - (size_t) (fade - i)] *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) (i + 1) / (float) fade);
    return out;
}

//==============================================================================
void Listener::start (double sampleRate)
{
    std::vector<float> fresh ((size_t) (most * sampleRate), 0.0f);
    const juce::SpinLock::ScopedLockType sl (lock);
    tape.swap (fresh); sr = sampleRate; filled = 0; on = true;
}
void Listener::cancel()
{
    std::vector<float> old;
    const juce::SpinLock::ScopedLockType sl (lock);
    on = false; tape.swap (old); filled = 0;
}
void Listener::feed (const float* l, const float* r, int n)
{
    if (! on.load()) return;
    const juce::SpinLock::ScopedTryLockType sl (lock);
    if (! sl.isLocked() || tape.empty()) return;
    const auto a = juce::FloatVectorOperations::findMinAndMax (l, n);
    if (juce::jmax (-a.getStart(), a.getEnd()) < 0.0015f) return;
    size_t f = (size_t) filled.load();
    for (int i = 0; i < n && f < tape.size(); ++i, ++f) tape[f] = r != nullptr ? 0.5f * (l[i] + r[i]) : l[i];
    filled = (int) f;
}
std::vector<float> Listener::finish()
{
    std::vector<float> t; int n = 0;
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        on = false; t.swap (tape); n = filled.exchange (0);
    }
    t.resize ((size_t) n);
    return irtools::resample (t, sr / 48000.0);
}

//==============================================================================
void Detective::start (std::vector<float> a, std::vector<std::shared_ptr<const IrEntry>> c)
{
    stopThread (8000);
    audio = std::move (a); list = std::move (c); done = 0;
    startThread (juce::Thread::Priority::normal);
}

void Detective::run()
{
    Result r;
    const auto& model = Model::get();
    const auto y = fine (spectrum (audio));
    r.heard = level (audio);
    std::vector<double> q;
    std::vector<size_t> which;
    std::vector<Fine> boxes;
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (threadShouldExit()) return;
        const auto key = list[i]->file.getFullPathName();
        auto it = known.find (key);
        if (it == known.end())
        {
            irtools::Buf m; double rate = 48000;
            if (! IrLibrary::read (list[i]->file, m, rate, 0.5)) continue;
            it = known.emplace (key, fine (spectrum (m, rate))).first;
        }
        q.push_back (model.mismatch (y, it->second)); which.push_back (i); boxes.push_back (it->second);
        done = (float) (i + 1) / (float) list.size();
    }
    // Wahrscheinlichkeiten: jede Box der Sammlung gegen „eine andere“. Die 2 dämpft allzu sichere Urteile (an fremden Aufnahmen geeicht)
    constexpr double calm = 2.0;
    std::vector<double> l;
    for (double v : q) l.push_back (-0.5 * v / calm - std::log ((double) q.size()));
    const double none = -0.5 * model.unknown (y) / calm;
    double top = none;
    for (double v : l) top = juce::jmax (top, v);
    double sum = std::exp (none - top);
    for (double& v : l) { v = std::exp (v - top); sum += v; }
    const double other = std::exp (none - top) / sum;
    for (double& v : l) v /= sum;

    std::vector<size_t> rank (l.size());
    for (size_t i = 0; i < rank.size(); ++i) rank[i] = i;
    std::sort (rank.begin(), rank.end(), [&] (size_t a, size_t b) { return l[a] > l[b]; });
    for (size_t i = 0; i < juce::jmin ((size_t) 5, rank.size()); ++i) r.best.push_back ({ list[which[rank[i]]], (float) l[rank[i]] });
    auto apart = [] (const Fine& a, const Fine& b)
    {
        double m = 0, e = 0; int n = 0;
        for (int i = 4; i < numFine - 2; ++i) { m += a[(size_t) i] - b[(size_t) i]; ++n; }
        m /= n;
        for (int i = 4; i < numFine - 2; ++i) { const double d = a[(size_t) i] - b[(size_t) i] - m; e += d * d; }
        return std::sqrt (e / n);
    };
    if (! rank.empty()) for (size_t i = 0; i < l.size(); ++i) if (apart (boxes[i], boxes[rank[0]]) < 1.5) r.sure += (float) l[i];
    auto g = model.guess (y);
    for (float& v : g) v *= (float) other;
    for (size_t i = 0; i < l.size(); ++i) if (l[i] > 1.0e-5) for (size_t k = 0; k < g.size(); ++k) g[k] += (float) l[i] * boxes[i][k];
    r.guess = Old::fromFine (juce::String::fromUTF8 ("geschätzt"), g);
    r.guess.heard = r.heard; r.guess.hasHeard = true;
    r.ok = true;
    {
        const juce::ScopedLock sl (lock);
        result = std::move (r);
    }
    juce::MessageManager::callAsync ([safe = juce::WeakReference<Detective> (this)] { if (safe != nullptr && safe->onDone) safe->onDone(); });
}
} // namespace boxear
