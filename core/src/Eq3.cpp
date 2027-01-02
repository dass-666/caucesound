#include "cs/Eq3.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace cs
{
namespace eq3
{
const float kFrequencies[kBands][kFreqSteps] = {
    { 50, 100, 200, 300, 400 },
    { 400, 800, 1500, 3000, 5000 },
    { 5000, 7000, 10000, 12500, 15000 },
};
const float kDefaultFrequency[kBands] = { 200, 1500, 10000 };

namespace
{
constexpr double kPi = 3.14159265358979323846;
}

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

float snapGain (float db)
{
    if (! std::isfinite (db)) return 0.0f;
    const float g = std::round (std::clamp (db, kMinGainDb, kMaxGainDb) / kGainStepDb) * kGainStepDb;
    return g == 0.0f ? 0.0f : g; // sin -0
}

double bandwidthOctaves (double gainDb) { return 8.0 / (std::fabs (gainDb) + 2.0); }

Coefs design (double sampleRate, double hz, double gainDb)
{
    // Por debajo de Nyquist siempre (con 44,1 kHz 15 kHz cabe; con frecuencias de muestreo bajas se limita).
    hz = std::clamp (hz, 10.0, 0.45 * sampleRate);
    const double a = std::pow (10.0, gainDb / 40.0);
    const double w0 = 2.0 * kPi * hz / sampleRate;
    const double sn = std::sin (w0), cs = std::cos (w0);
    const double alfa = sn * std::sinh (std::log (2.0) / 2.0 * bandwidthOctaves (gainDb) * w0 / sn);
    const double a0 = 1.0 + alfa / a;
    Coefs c;
    c.b0 = (1.0 + alfa * a) / a0;
    c.b1 = (-2.0 * cs) / a0;
    c.b2 = (1.0 - alfa * a) / a0;
    c.a1 = c.b1;
    c.a2 = (1.0 - alfa / a) / a0;
    return c;
}

double responseDb (const Coefs& c, double sampleRate, double hz)
{
    const std::complex<double> z = std::polar (1.0, -2.0 * kPi * hz / sampleRate);
    const std::complex<double> h = (c.b0 + c.b1 * z + c.b2 * z * z) / (1.0 + c.a1 * z + c.a2 * z * z);
    return 20.0 * std::log10 (std::abs (h));
}
} // namespace eq3

Eq3Processor::Eq3Processor()
{
    for (int b = 0; b < eq3::kBands; ++b)
    {
        params[(size_t) (2 * b)].store (eq3::kDefaultFrequency[b]);
        params[(size_t) (2 * b + 1)].store (0.0f);
    }
    params[Bypass].store (0.0f);
    reset();
}

std::vector<ParameterInfo> Eq3Processor::parameters() const
{
    static const char* ids[] = { "lowFreq", "lowGain", "midFreq", "midGain", "highFreq", "highGain" };
    static const char* names[] = { "Low freq", "Low gain", "Mid freq", "Mid gain", "High freq", "High gain" };
    std::vector<ParameterInfo> out;
    for (int b = 0; b < eq3::kBands; ++b)
    {
        ParameterInfo f { ids[2 * b], names[2 * b], eq3::kFrequencies[b][0], eq3::kFrequencies[b][eq3::kFreqSteps - 1], eq3::kDefaultFrequency[b], {} };
        f.steps.assign (std::begin (eq3::kFrequencies[b]), std::end (eq3::kFrequencies[b]));
        out.push_back (f);
        ParameterInfo g { ids[2 * b + 1], names[2 * b + 1], eq3::kMinGainDb, eq3::kMaxGainDb, 0.0f, {} };
        for (float v = eq3::kMinGainDb; v <= eq3::kMaxGainDb; v += eq3::kGainStepDb) g.steps.push_back (v);
        out.push_back (g);
    }
    out.push_back ({ "bypass", "Bypass", 0.0f, 1.0f, 0.0f, { 0.0f, 1.0f } });
    return out;
}

void Eq3Processor::setParameter (int index, float v)
{
    if (index < 0 || index >= NumParams) return;
    if (index == Bypass) params[Bypass].store (std::isfinite (v) && v >= 0.5f ? 1.0f : 0.0f);
    else if (index % 2 == 0) params[(size_t) index].store (eq3::snapFrequency (index / 2, v));
    else params[(size_t) index].store (eq3::snapGain (v));
}

float Eq3Processor::getParameter (int index) const
{
    return index >= 0 && index < NumParams ? params[(size_t) index].load() : 0.0f;
}

void Eq3Processor::readTargets (double& g, double& lf, int band) const
{
    const bool bypass = params[Bypass].load (std::memory_order_relaxed) >= 0.5f;
    g = bypass ? 0.0 : (double) params[(size_t) (2 * band + 1)].load (std::memory_order_relaxed);
    lf = std::log2 ((double) params[(size_t) (2 * band)].load (std::memory_order_relaxed));
}

void Eq3Processor::redesign (Band& b) const { b.c = eq3::design (rate, std::exp2 (b.logFreq), b.gain); }

void Eq3Processor::prepare (double sampleRate, int)
{
    rate = sampleRate > 0 ? sampleRate : 48000.0;
    rampSamples = std::max (kChunk, (int) std::lround (0.020 * rate));
    reset();
}

void Eq3Processor::reset()
{
    for (int i = 0; i < eq3::kBands; ++i)
    {
        Band& b = bands[(size_t) i];
        readTargets (b.targetGain, b.targetLogFreq, i);
        b.gain = b.targetGain;
        b.logFreq = b.targetLogFreq;
        b.remaining = 0;
        for (auto& ch : b.s) ch = { 0.0, 0.0 };
        redesign (b);
    }
}

double Eq3Processor::targetResponseDb (double hz) const
{
    double sum = 0;
    for (int i = 0; i < eq3::kBands; ++i)
    {
        double g, lf;
        readTargets (g, lf, i);
        sum += eq3::responseDb (eq3::design (rate, std::exp2 (lf), g), rate, hz);
    }
    return sum;
}

void Eq3Processor::process (float* const* io, int numChannels, int numFrames)
{
    const int nch = std::min (numChannels, kMaxChannels);
    for (int i = 0; i < eq3::kBands; ++i)
    {
        Band& b = bands[(size_t) i];
        double tg, tlf;
        readTargets (tg, tlf, i);
        if (tg != b.targetGain || tlf != b.targetLogFreq)
        {
            // Nueva rampa desde el valor actual (también si la anterior no había terminado).
            b.targetGain = tg;
            b.targetLogFreq = tlf;
            b.remaining = rampSamples;
            b.gainStep = (tg - b.gain) / rampSamples;
            b.logFreqStep = (tlf - b.logFreq) / rampSamples;
        }

        // En reposo a 0 dB la banda es la identidad: se salta (y se limpia el resto de estado, sin denormales).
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
            if (b.remaining > 0)
            {
                const int adv = std::min (n, b.remaining);
                b.remaining -= adv;
                if (b.remaining == 0) { b.gain = b.targetGain; b.logFreq = b.targetLogFreq; }
                else { b.gain += b.gainStep * adv; b.logFreq += b.logFreqStep * adv; }
                redesign (b);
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
                // Una entrada no finita (NaN/inf) no debe dejar el filtro inservible para siempre.
                if (! std::isfinite (s1) || ! std::isfinite (s2)) s1 = s2 = 0.0;
                b.s[(size_t) c][0] = s1;
                b.s[(size_t) c][1] = s2;
            }
        }
    }
}
} // namespace cs
