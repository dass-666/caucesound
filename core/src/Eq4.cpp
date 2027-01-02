#include "cs/Eq4.h"

#include <algorithm>
#include <cmath>

namespace cs
{
namespace eq4
{
const float kFrequencies[kBands][kFreqSteps] = {
    { 30, 40, 50, 100, 200, 300, 400 },
    { 75, 150, 180, 240, 500, 700, 1000 },
    { 800, 1500, 3000, 5000, 8000, 10000, 12500 },
    { 2500, 5000, 7000, 10000, 12500, 15000, 20000 },
};
const float kDefaultFrequency[kBands] = { 100, 500, 3000, 10000 };

namespace
{
constexpr double kPi = 3.14159265358979323846;

float snapStep (float v, float lo, float hi, float step)
{
    if (! std::isfinite (v)) return 0.0f;
    const float g = std::round (std::clamp (v, lo, hi) / step) * step;
    return g == 0.0f ? 0.0f : g; // sin -0
}
} // namespace

float snapFrequency (int band, float hz)
{
    band = std::clamp (band, 0, kBands - 1);
    if (! std::isfinite (hz) || hz <= 0) return kDefaultFrequency[band];
    float best = kFrequencies[band][0];
    double bestDist = 1e9;
    for (float f : kFrequencies[band])
    {
        const double d = std::fabs (std::log2 ((double) hz / f));
        if (d < bestDist) { bestDist = d; best = f; }
    }
    return best;
}

float snapGain (float db) { return snapStep (db, kMinGainDb, kMaxGainDb, kGainStepDb); }
float snapOutput (float db) { return snapStep (db, kMinOutputDb, kMaxOutputDb, kOutputStepDb); }

eq3::Coefs designShelf (double sampleRate, double hz, double gainDb, bool lowShelf)
{
    hz = std::clamp (hz, 10.0, 0.45 * sampleRate);
    const double a = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * hz / sampleRate;
    const double cs = std::cos (w0);
    const double alfa = std::sin (w0) / 2.0 * std::sqrt (2.0); // pendiente S = 1
    const double ra = 2.0 * std::sqrt (a) * alfa;
    const double sg = lowShelf ? 1.0 : -1.0; // el agudo es el grave con cos -> -cos en los términos impares
    const double b0 = a * ((a + 1) - sg * (a - 1) * cs + ra);
    const double b1 = sg * 2.0 * a * ((a - 1) - sg * (a + 1) * cs);
    const double b2 = a * ((a + 1) - sg * (a - 1) * cs - ra);
    const double a0 = (a + 1) + sg * (a - 1) * cs + ra;
    const double a1 = -sg * 2.0 * ((a - 1) + sg * (a + 1) * cs);
    const double a2 = (a + 1) + sg * (a - 1) * cs - ra;
    eq3::Coefs c;
    c.b0 = b0 / a0;
    c.b1 = b1 / a0;
    c.b2 = b2 / a0;
    c.a1 = a1 / a0;
    c.a2 = a2 / a0;
    return c;
}

eq3::Coefs designBand (double sampleRate, int band, int shape, double hz, double gainDb)
{
    if (shape == Shelf && band == 0) return designShelf (sampleRate, hz, gainDb, true);
    if (shape == Shelf && band == kBands - 1) return designShelf (sampleRate, hz, gainDb, false);
    return eq3::design (sampleRate, hz, gainDb);
}
} // namespace eq4

int Eq4Processor::freqParam (int band) { static const int p[] = { LowFreq, LmFreq, HmFreq, HighFreq }; return p[band]; }
int Eq4Processor::gainParam (int band) { static const int p[] = { LowGain, LmGain, HmGain, HighGain }; return p[band]; }
int Eq4Processor::shapeParam (int band) { return band == 0 ? LowShape : band == eq4::kBands - 1 ? HighShape : -1; }

Eq4Processor::Eq4Processor()
{
    for (auto& p : params) p.store (0.0f);
    for (int b = 0; b < eq4::kBands; ++b) params[(size_t) freqParam (b)].store (eq4::kDefaultFrequency[b]);
    reset();
}

std::vector<ParameterInfo> Eq4Processor::parameters() const
{
    // Los pasos permitidos están en eq4:: (kFrequencies, kGainStepDb, kOutputStepDb); setParameter ajusta al más cercano.
    static const char* ids[] = { "low", "lm", "hm", "high" };
    static const char* names[] = { "Low", "Low mid", "High mid", "High" };
    std::vector<ParameterInfo> out ((size_t) NumParams);
    for (int b = 0; b < eq4::kBands; ++b)
    {
        out[(size_t) freqParam (b)] = { std::string (ids[b]) + "Freq", std::string (names[b]) + " freq", eq4::kFrequencies[b][0],
                                        eq4::kFrequencies[b][eq4::kFreqSteps - 1], eq4::kDefaultFrequency[b] };
        out[(size_t) gainParam (b)] = { std::string (ids[b]) + "Gain", std::string (names[b]) + " gain", eq4::kMinGainDb, eq4::kMaxGainDb, 0.0f };
        if (shapeParam (b) >= 0) out[(size_t) shapeParam (b)] = { std::string (ids[b]) + "Shape", std::string (names[b]) + " shelf", 0.0f, 1.0f, 0.0f };
    }
    out[Output] = { "output", "Output", eq4::kMinOutputDb, eq4::kMaxOutputDb, 0.0f };
    out[Bypass] = { "bypass", "Bypass", 0.0f, 1.0f, 0.0f };
    return out;
}

void Eq4Processor::setParameter (int index, float v)
{
    if (index < 0 || index >= NumParams) return;
    float stored = 0.0f;
    if (index == Bypass || index == LowShape || index == HighShape) stored = std::isfinite (v) && v >= 0.5f ? 1.0f : 0.0f;
    else if (index == Output) stored = eq4::snapOutput (v);
    else
    {
        for (int b = 0; b < eq4::kBands; ++b)
        {
            if (index == freqParam (b)) stored = eq4::snapFrequency (b, v);
            if (index == gainParam (b)) stored = eq4::snapGain (v);
        }
    }
    params[(size_t) index].store (stored);
}

float Eq4Processor::getParameter (int index) const
{
    return index >= 0 && index < NumParams ? params[(size_t) index].load() : 0.0f;
}

bool Eq4Processor::bypassed() const { return params[Bypass].load (std::memory_order_relaxed) >= 0.5f; }

int Eq4Processor::readShape (int band) const
{
    const int sp = shapeParam (band);
    return sp >= 0 && params[(size_t) sp].load (std::memory_order_relaxed) >= 0.5f ? eq4::Shelf : eq4::Bell;
}

void Eq4Processor::redesign (int i)
{
    Band& b = bands[(size_t) i];
    b.c = eq4::designBand (rate, i, b.shape, std::exp2 (b.logFreq), b.gain);
}

void Eq4Processor::prepare (double sampleRate, int)
{
    rate = sampleRate > 0 ? sampleRate : 48000.0;
    rampSamples = std::max (kChunk, (int) std::lround (0.020 * rate));
    reset();
}

void Eq4Processor::reset()
{
    const bool byp = bypassed();
    for (int i = 0; i < eq4::kBands; ++i)
    {
        Band& b = bands[(size_t) i];
        b.shape = b.targetShape = readShape (i);
        b.targetGain = b.gain = byp ? 0.0 : (double) params[(size_t) gainParam (i)].load (std::memory_order_relaxed);
        b.targetLogFreq = b.logFreq = std::log2 ((double) params[(size_t) freqParam (i)].load (std::memory_order_relaxed));
        b.remaining = 0;
        for (auto& ch : b.s) ch = { 0.0, 0.0 };
        redesign (i);
    }
    outTarget = outDb = byp ? 0.0 : (double) params[Output].load (std::memory_order_relaxed);
    outRemaining = 0;
}

double Eq4Processor::targetResponseDb (double hz) const
{
    if (bypassed()) return 0.0;
    double sum = params[Output].load (std::memory_order_relaxed);
    for (int i = 0; i < eq4::kBands; ++i)
    {
        const double g = params[(size_t) gainParam (i)].load (std::memory_order_relaxed);
        const double f = params[(size_t) freqParam (i)].load (std::memory_order_relaxed);
        sum += eq3::responseDb (eq4::designBand (rate, i, readShape (i), f, g), rate, hz);
    }
    return sum;
}

void Eq4Processor::process (float* const* io, int numChannels, int numFrames)
{
    const int nch = std::min (numChannels, kMaxChannels);
    const bool byp = bypassed();
    for (int i = 0; i < eq4::kBands; ++i)
    {
        Band& b = bands[(size_t) i];
        b.targetShape = readShape (i);
        // Si la forma cambia, la banda va primero a 0 dB (allí campana y estante son la identidad) y cambia allí.
        const bool changingShape = b.targetShape != b.shape;
        const double tg = (byp || changingShape) ? 0.0 : (double) params[(size_t) gainParam (i)].load (std::memory_order_relaxed);
        const double tlf = std::log2 ((double) params[(size_t) freqParam (i)].load (std::memory_order_relaxed));
        if (tg != b.targetGain || tlf != b.targetLogFreq)
        {
            b.targetGain = tg;
            b.targetLogFreq = tlf;
            b.remaining = rampSamples;
            b.gainStep = (tg - b.gain) / rampSamples;
            b.logFreqStep = (tlf - b.logFreq) / rampSamples;
        }
        // Ya en 0 dB: cambia la forma (allí es la identidad) y arranca enseguida la rampa hacia la ganancia pedida.
        auto switchShapeAtZero = [&] {
            if (b.shape == b.targetShape || b.remaining != 0 || b.gain != 0.0) return;
            b.shape = b.targetShape;
            const double g = byp ? 0.0 : (double) params[(size_t) gainParam (i)].load (std::memory_order_relaxed);
            b.targetGain = g;
            if (g != 0.0)
            {
                b.remaining = rampSamples;
                b.gainStep = g / rampSamples;
                b.logFreqStep = 0.0;
            }
            redesign (i);
        };
        switchShapeAtZero();

        if (b.remaining == 0 && b.gain == 0.0)
        {
            bool quiet = true;
            for (int c = 0; c < nch; ++c) quiet &= std::fabs (b.s[(size_t) c][0]) < 1e-12 && std::fabs (b.s[(size_t) c][1]) < 1e-12;
            if (quiet)
            {
                for (auto& ch : b.s) ch = { 0.0, 0.0 };
                continue;
            }
        }

        for (int start = 0; start < numFrames; start += kChunk)
        {
            const int n = std::min (kChunk, numFrames - start);
            switchShapeAtZero();
            if (b.remaining > 0)
            {
                const int adv = std::min (n, b.remaining);
                b.remaining -= adv;
                if (b.remaining == 0) { b.gain = b.targetGain; b.logFreq = b.targetLogFreq; }
                else { b.gain += b.gainStep * adv; b.logFreq += b.logFreqStep * adv; }
                redesign (i);
            }
            const eq3::Coefs& k = b.c;
            for (int c = 0; c < nch; ++c)
            {
                float* x = io[c] + start;
                double s1 = b.s[(size_t) c][0], s2 = b.s[(size_t) c][1];
                for (int j = 0; j < n; ++j)
                {
                    const double in = x[j];
                    const double y = k.b0 * in + s1;
                    s1 = k.b1 * in - k.a1 * y + s2;
                    s2 = k.b2 * in - k.a2 * y;
                    x[j] = (float) y;
                }
                if (! std::isfinite (s1) || ! std::isfinite (s2)) s1 = s2 = 0.0;
                b.s[(size_t) c][0] = s1;
                b.s[(size_t) c][1] = s2;
            }
        }
    }

    // Salida general: rampa en dB, ganancia por muestra interpolada linealmente entre trozos.
    const double to = byp ? 0.0 : (double) params[Output].load (std::memory_order_relaxed);
    if (to != outTarget)
    {
        outTarget = to;
        outRemaining = rampSamples;
        outStep = (to - outDb) / rampSamples;
    }
    if (outRemaining == 0 && outDb == 0.0) return; // 0 dB: identidad exacta
    for (int start = 0; start < numFrames; start += kChunk)
    {
        const int n = std::min (kChunk, numFrames - start);
        const double g0 = std::pow (10.0, outDb / 20.0);
        if (outRemaining > 0)
        {
            const int adv = std::min (n, outRemaining);
            outRemaining -= adv;
            outDb = outRemaining == 0 ? outTarget : outDb + outStep * adv;
        }
        const double g1 = std::pow (10.0, outDb / 20.0);
        for (int c = 0; c < nch; ++c)
        {
            float* x = io[c] + start;
            for (int j = 0; j < n; ++j) x[j] = (float) (x[j] * (g0 + (g1 - g0) * (j + 1) / n));
        }
    }
}
} // namespace cs
