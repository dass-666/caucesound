// Pruebas del ecualizador de cuatro bandas (cs.eq4, motor de Ice EQ): campana igual a cs.eq3, estantes, identidad
// exacta a 0 dB, ganancia medida, salida general, suavizado sin clics (también al cambiar campana <-> estante),
// tiempo real sin reservas, estado y uso en la sesión.
#include "Test.h"

#include "cs/Api.h"
#include "cs/Eq4.h"
#include "cs/Session.h"
#include "cs/Wav.h"

#include <nlohmann/json.hpp>

#include <functional>
#include <random>

using namespace cs;

namespace
{
constexpr double kPi = 3.14159265358979323846;
using P = Eq4Processor;

std::vector<float> sine (int n, double hz, double rate, float amp)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = amp * (float) std::sin (2 * kPi * hz * i / rate);
    return v;
}

std::vector<float> run (AudioProcessor& p, std::vector<float> x, int block, const std::function<void (int)>& atBlock = {})
{
    std::vector<float> r = x;
    for (int start = 0; start < (int) x.size(); start += block)
    {
        if (atBlock) atBlock (start);
        const int n = std::min (block, (int) x.size() - start);
        float* io[2] = { x.data() + start, r.data() + start };
        p.process (io, 2, n);
    }
    return x;
}

double rms (const std::vector<float>& v, size_t from, size_t to)
{
    double s = 0;
    for (size_t i = from; i < to; ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) (to - from));
}

double maxSecondDiff (const std::vector<float>& v, size_t from, size_t to)
{
    double m = 0;
    for (size_t i = std::max<size_t> (from, 2); i < to; ++i) m = std::max (m, std::fabs ((double) v[i] - 2.0 * v[i - 1] + v[i - 2]));
    return m;
}
} // namespace

TEST (eq4_bell_is_the_same_as_eq3_and_shelves_have_the_right_shape)
{
    // La campana es la de cs.eq3 (misma fórmula aprobada).
    for (int band = 0; band < eq4::kBands; ++band)
        for (float hz : eq4::kFrequencies[band])
        {
            const auto a = eq4::designBand (48000, band, eq4::Bell, hz, 8), b = eq3::design (48000, hz, 8);
            CHECK (a.b0 == b.b0 && a.b1 == b.b1 && a.b2 == b.b2 && a.a1 == b.a1 && a.a2 == b.a2);
        }
    // Estante grave: ganancia completa en continua, la mitad (en dB) en la esquina, nada en Nyquist. El agudo al revés.
    double worst = 0;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (double g : { -12.0, -6.0, 4.0, 12.0 })
        {
            for (float hz : eq4::kFrequencies[0])
            {
                const auto c = eq4::designShelf (rate, hz, g, true);
                const double dc = eq3::responseDb (c, rate, 0.0), corner = eq3::responseDb (c, rate, hz), ny = eq3::responseDb (c, rate, rate / 2);
                worst = std::max ({ worst, std::fabs (dc - g), std::fabs (corner - g / 2), std::fabs (ny) });
            }
            for (float hz : eq4::kFrequencies[3])
            {
                if (hz > 0.45 * rate) continue;
                const auto c = eq4::designShelf (rate, hz, g, false);
                const double dc = eq3::responseDb (c, rate, 0.0), corner = eq3::responseDb (c, rate, hz), ny = eq3::responseDb (c, rate, rate / 2);
                worst = std::max ({ worst, std::fabs (ny - g), std::fabs (corner - g / 2), std::fabs (dc) });
            }
        }
    MEASURE ("estantes: error máximo en continua / esquina / Nyquist: %.3g dB", worst);
    CHECK (worst < 1e-6);
    // Medios sin forma: pedir estante en una banda media da la campana.
    const auto m = eq4::designBand (48000, 1, eq4::Shelf, 500, 6), mb = eq3::design (48000, 500, 6);
    CHECK (m.b0 == mb.b0 && m.a2 == mb.a2);
}

TEST (eq4_shelves_and_bells_are_stable_everywhere)
{
    for (double rate : { 22050.0, 44100.0, 48000.0, 96000.0 })
        for (int band = 0; band < eq4::kBands; ++band)
            for (int shape : { 0, 1 })
                for (float hz : eq4::kFrequencies[band])
                    for (double g = -12; g <= 12; g += 2)
                    {
                        const auto c = eq4::designBand (rate, band, shape, hz, g);
                        // Polos dentro del círculo unidad (criterio de estabilidad de un bicuadrático).
                        CHECK (std::fabs (c.a2) < 1.0 && std::fabs (c.a1) < 1.0 + c.a2);
                    }
}

TEST (eq4_flat_and_bypass_are_bit_exact_identity)
{
    std::mt19937 rng (7);
    std::normal_distribution<float> nd (0.0f, 0.2f);
    std::vector<float> x (30000);
    for (auto& v : x) v = nd (rng);

    P flat;
    flat.setParameter (P::LowShape, 1);
    flat.setParameter (P::HighShape, 1);
    flat.prepare (48000, 512);
    CHECK (run (flat, x, 512) == x);

    P byp;
    for (int b = 0; b < eq4::kBands; ++b) byp.setParameter (P::gainParam (b), 10);
    byp.setParameter (P::Output, 6);
    byp.setParameter (P::Bypass, 1);
    byp.prepare (48000, 512);
    CHECK (run (byp, x, 512) == x);
}

TEST (eq4_measured_gain_matches_design_for_bells_shelves_and_output)
{
    const double rate = 48000;
    struct Case { int band, shape; float hz, gain, out; double testHz, expect; };
    const Case cases[] = {
        { 0, eq4::Bell, 100, 12, 0, 100, 12 },
        { 1, eq4::Bell, 500, -8, 0, 500, -8 },
        { 2, eq4::Bell, 3000, 6, 0, 3000, 6 },
        { 3, eq4::Bell, 10000, -12, 0, 10000, -12 },
        { 0, eq4::Shelf, 200, 12, 0, 40, 12 },    // por debajo de la esquina: casi toda la ganancia
        { 3, eq4::Shelf, 5000, -10, 0, 18000, -10 },
        { 2, eq4::Bell, 3000, 0, 6, 1000, 6 },      // solo la salida general
        { 0, eq4::Bell, 100, 12, -12, 100, 0 },   // +12 en la banda y -12 en la salida
    };
    double worst = 0;
    for (const auto& k : cases)
    {
        P p;
        p.setParameter (P::freqParam (k.band), k.hz);
        p.setParameter (P::gainParam (k.band), k.gain);
        if (P::shapeParam (k.band) >= 0) p.setParameter (P::shapeParam (k.band), (float) k.shape);
        p.setParameter (P::Output, k.out);
        p.prepare (rate, 512);
        const auto x = sine (96000, k.testHz, rate, 0.1f);
        const auto y = run (p, x, 512);
        const double got = 20 * std::log10 (rms (y, 48000, 96000) / rms (x, 48000, 96000));
        const double design = p.targetResponseDb (k.testHz);
        worst = std::max (worst, std::fabs (got - design));
        CHECK_NEAR (got, design, 0.05);
        CHECK_NEAR (design, k.expect, 0.6); // el estante a 1/5 de octava de su esquina no llega del todo al valor final
    }
    MEASURE ("error máximo entre ganancia medida con un seno y la de diseño: %.4f dB", worst);
}

TEST (eq4_shape_switch_and_output_changes_are_click_free)
{
    // Medida de clic como en cs.eq3: segunda diferencia máxima de la salida frente a la de los estados estables.
    // Se usa un seno agudo (5 kHz) para el cambio de forma del agudo y uno de 1 kHz para la salida: con un seno grave la
    // propia rampa lineal de 20 ms, inaudible, dominaría la medida.
    const double rate = 48000;
    {
        const auto x = sine (48000, 5000, rate, 0.2f);
        P p;
        p.setParameter (P::HighFreq, 5000);
        p.setParameter (P::HighGain, 12);
        p.prepare (rate, 256);
        const auto y = run (p, x, 256, [&] (int s) { if (s == 24064) p.setParameter (P::HighShape, 1); });
        const double before = maxSecondDiff (y, 12000, 24000), trans = maxSecondDiff (y, 23900, 30000), after = maxSecondDiff (y, 36000, 48000);
        // El mismo cambio de golpe (sin pasar por 0 dB), para comprobar que la medida distingue un clic.
        const auto cOld = eq4::designBand (rate, 3, eq4::Bell, 5000, 12), cNew = eq4::designBand (rate, 3, eq4::Shelf, 5000, 12);
        std::vector<float> z = x;
        double s1 = 0, s2 = 0;
        for (size_t i = 0; i < z.size(); ++i)
        {
            const auto& c = i < 24064 ? cOld : cNew;
            const double in = z[i], out = c.b0 * in + s1;
            s1 = c.b1 * in - c.a1 * out + s2;
            s2 = c.b2 * in - c.a2 * out;
            z[i] = (float) out;
        }
        const double abrupt = maxSecondDiff (z, 23900, 30000);
        MEASURE ("campana -> estante en 5 kHz: segunda diferencia estable %.4f / %.4f, con rampa %.4f, de golpe %.4f", before, after, trans, abrupt);
        CHECK (trans <= std::max (before, after) * 1.10);
        CHECK (abrupt > std::max (before, after) * 1.5);
        CHECK_NEAR (20 * std::log10 (rms (y, 36000, 48000) / rms (x, 36000, 48000)), p.targetResponseDb (5000), 0.05);
    }
    {
        const auto x = sine (48000, 1000, rate, 0.2f);
        P p;
        p.prepare (rate, 256);
        const auto y = run (p, x, 256, [&] (int s) { if (s == 24064) p.setParameter (P::Output, 12); });
        const double before = maxSecondDiff (y, 12000, 24000), trans = maxSecondDiff (y, 23900, 30000), after = maxSecondDiff (y, 36000, 48000);
        std::vector<float> z = x;
        for (size_t i = 24064; i < z.size(); ++i) z[i] *= (float) std::pow (10.0, 12.0 / 20.0);
        const double abrupt = maxSecondDiff (z, 23900, 30000);
        MEASURE ("salida 0 -> +12 dB con seno de 1 kHz: estable %.4f / %.4f, con rampa %.4f, de golpe %.4f", before, after, trans, abrupt);
        CHECK (trans <= after * 1.10);
        CHECK (abrupt > after * 1.5);
        CHECK_NEAR (20 * std::log10 (rms (y, 36000, 48000) / rms (x, 36000, 48000)), 12.0, 0.01);
    }
}

TEST (eq4_output_is_independent_of_block_size)
{
    const auto x = sine (20000, 440, 48000, 0.3f);
    std::vector<float> first;
    for (int block : { 1, 15, 16, 17, 256, 4096 })
    {
        P p;
        p.setParameter (P::LowGain, 6);
        p.setParameter (P::HighShape, 1);
        p.setParameter (P::HighGain, -4);
        p.setParameter (P::Output, -3.5f);
        p.prepare (48000, 4096);
        const auto y = run (p, x, block);
        if (first.empty()) first = y;
        CHECK_MSG (y == first, "bloque " + std::to_string (block));
    }
}

TEST (eq4_process_does_not_allocate_even_while_changing_settings)
{
    P p;
    p.prepare (48000, 4096);
    std::vector<float> l (4096, 0.1f), r (4096, -0.1f);
    float* io[2] = { l.data(), r.data() };
    std::mt19937 rng (5);
    cstest::allocationCount.store (0);
    cstest::countAllocations.store (true);
    for (int i = 0; i < 3000; ++i)
    {
        p.setParameter ((int) (rng() % P::NumParams), (float) ((int) (rng() % 30000) - 15000) / 1000.0f);
        if (i % 5 == 0) p.setParameter (P::freqParam ((int) (rng() % 4)), (float) (rng() % 22000));
        std::fill (l.begin(), l.end(), 0.1f);
        std::fill (r.begin(), r.end(), -0.1f);
        p.process (io, 2, 1 + (int) (rng() % 4096));
        for (float v : l) if (! std::isfinite (v)) { CHECK (std::isfinite (v)); break; }
    }
    cstest::countAllocations.store (false);
    const long n = cstest::allocationCount.load();
    MEASURE ("reservas de memoria en 3000 bloques de process() con ajustes cambiando: %ld", n);
    CHECK (n == 0);
}

TEST (eq4_settings_snap_persist_and_reject_bad_state)
{
    P p;
    p.setParameter (P::LowFreq, 45);     // 45 está más cerca (en octavas) de 50 que de 40
    p.setParameter (P::LmFreq, 600);     // en octavas, 600 está más cerca de 700 (0,22) que de 500 (0,26)
    p.setParameter (P::HighFreq, 30000);
    p.setParameter (P::HmGain, 5.1f);
    p.setParameter (P::LowGain, -40);
    p.setParameter (P::Output, 1.3f);
    p.setParameter (P::LowShape, 0.7f);
    CHECK (p.getParameter (P::LowFreq) == 50.0f);
    CHECK (p.getParameter (P::LmFreq) == 700.0f);
    CHECK (p.getParameter (P::HighFreq) == 20000.0f);
    CHECK (p.getParameter (P::HmGain) == 6.0f);
    CHECK (p.getParameter (P::LowGain) == -12.0f);
    CHECK (p.getParameter (P::Output) == 1.5f);
    CHECK (p.getParameter (P::LowShape) == 1.0f);
    p.setParameter (P::Output, 40);
    CHECK (p.getParameter (P::Output) == 12.0f);
    const std::string saved = p.saveState();

    P q;
    CHECK (q.loadState (saved));
    for (int i = 0; i < P::NumParams; ++i) CHECK (q.getParameter (i) == p.getParameter (i));
    CHECK (! q.loadState ("{\"lowGain\": 99}"));
    CHECK (! q.loadState ("no json"));
    CHECK (q.getParameter (P::LowGain) == -12.0f);

    const auto ps = p.parameters();
    const char* ids[] = { "lowFreq", "lowGain", "lowShape", "lmFreq", "lmGain", "hmFreq", "hmGain", "highFreq", "highGain", "highShape", "output", "bypass" };
    CHECK (ps.size() == (size_t) P::NumParams);
    for (int i = 0; i < P::NumParams; ++i) CHECK_MSG (ps[(size_t) i].id == ids[i], ps[(size_t) i].id);
    CHECK (ps[P::LowFreq].minValue == 30.0f && ps[P::HighFreq].maxValue == 20000.0f && ps[P::Output].minValue == -12.0f);
    CHECK (createProcessor ("cs.eq4") != nullptr);
}

TEST (eq4_recovers_from_non_finite_input)
{
    P p;
    p.setParameter (P::LowGain, 12);
    p.setParameter (P::HighShape, 1);
    p.setParameter (P::HighGain, 8);
    p.prepare (48000, 256);
    auto x = sine (4096, 100, 48000, 0.2f);
    x[100] = std::numeric_limits<float>::quiet_NaN();
    x[101] = std::numeric_limits<float>::infinity();
    run (p, x, 256);
    const auto y = run (p, sine (4096, 100, 48000, 0.2f), 256);
    for (float v : y) CHECK (std::isfinite (v));
}

TEST (session_eq4_insert_changes_the_mix_and_persists)
{
    Engine engine;
    engine.prepare (48000, 1024);
    Session s (engine);
    const std::string dir = cstest::tempDir ("eq4_session");
    auto call = [&] (const nlohmann::json& q) { return nlohmann::json::parse (handleCommand (s, engine, q.dump())); };
    CHECK (call ({ { "cmd", "createProject" }, { "folder", dir + "/p" }, { "name", "EQ4" } })["ok"] == true);
    const std::string t = call ({ { "cmd", "addTrack" }, { "name", "Bajo" } })["id"];
    AudioData a;
    a.sampleRate = 48000;
    a.allocate (1, 48000);
    for (Frame i = 0; i < 48000; ++i) a.channels[0][(size_t) i] = 0.05f * (float) std::sin (2 * kPi * 40 * (double) i / 48000);
    std::string err;
    writeWav (dir + "/in.wav", a, WavFormat::Float32, err);
    CHECK (call ({ { "cmd", "importWav" }, { "path", dir + "/in.wav" }, { "trackId", t }, { "at", 0 } })["ok"] == true);
    auto exportedDb = [&] (const std::string& name) {
        CHECK (call ({ { "cmd", "export" }, { "path", dir + "/" + name }, { "bits", 32 } })["ok"] == true);
        AudioData o;
        std::string e2;
        CHECK (readWav (dir + "/" + name, o, e2));
        return 20 * std::log10 (rms (o.channels[0], 24000, 47000));
    };
    const double dry = exportedDb ("dry.wav");
    const std::string ins = call ({ { "cmd", "addInsert" }, { "trackId", t }, { "type", "cs.eq4" } })["id"];
    CHECK (std::fabs (exportedDb ("flat.wav") - dry) < 1e-6);
    auto set = [&] (const char* param, double v) {
        CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", ins }, { "param", param }, { "value", v } })["ok"] == true);
    };
    set ("lowFreq", 200);
    set ("lowShape", 1);
    set ("lowGain", 12);
    set ("output", -4);
    const double shelf = exportedDb ("shelf.wav");
    MEASURE ("seno de 40 Hz: estante grave +12 dB en 200 Hz y salida -4 dB: %+.3f dB", shelf - dry);
    CHECK_NEAR (shelf - dry, 8.0, 0.5);
    CHECK (call ({ { "cmd", "save" } })["ok"] == true);
    s.close();
    CHECK (s.openProject (dir + "/p").ok);
    CHECK_NEAR (exportedDb ("reopen.wav"), shelf, 1e-6);
}
