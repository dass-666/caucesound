// Pruebas del ecualizador de tres bandas (cs.eq3): diseño contra la referencia en Python, estabilidad,
// identidad exacta a 0 dB, ganancia medida, suavizado sin clics, tiempo real sin reservas y uso en la sesión.
#include "Test.h"

#include "cs/Api.h"
#include "cs/Eq3.h"
#include "cs/Session.h"
#include "cs/Wav.h"

#include <nlohmann/json.hpp>

#include <random>

using namespace cs;

namespace
{
constexpr double kPi = 3.14159265358979323846;

std::vector<float> sine (int n, double hz, double rate, float amp)
{
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i) v[(size_t) i] = amp * (float) std::sin (2 * kPi * hz * i / rate);
    return v;
}

// Procesa en estéreo (misma señal en L y R) por bloques; 'atBlock' se llama antes de cada bloque.
std::vector<float> run (AudioProcessor& p, std::vector<float> x, int block, const std::function<void (int)>& atBlock = {})
{
    std::vector<float> r = x;
    for (int start = 0, k = 0; start < (int) x.size(); start += block, ++k)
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

TEST (eq3_coefficients_match_python_reference)
{
    // Valores calculados con la referencia aprobada (ecualizador.py, función coeficientes, 48 kHz).
    struct Ref { const char* band; double hz, g, c[5]; };
    const Ref refs[] = {
        { "grave", 100, 6, { 1.00325020761002, -1.99329785596479, 0.990218433649404, -1.99329785596479, 0.993468641259423 } },
        { "medio", 1500, -8, { 0.951620113833316, -1.80390036472354, 0.887620748327564, -1.80390036472354, 0.83924086216088 } },
        { "agudo", 10000, 12, { 1.3464322941608, -0.457483028922284, 0.421146396739129, -0.457483028922284, 0.767578690899933 } },
        { "grave", 50, -12, { 0.998055783483657, -1.99476446731296, 0.996751409279754, -1.99476446731296, 0.994807192763411 } },
        { "agudo", 15000, 2, { 1.16309240603645, 0.283276201614248, -0.422856018316386, 0.283276201614248, -0.25976361227994 } },
    };
    double worst = 0;
    for (const auto& r : refs)
    {
        const auto c = eq3::design (48000, r.hz, r.g);
        const double got[5] = { c.b0, c.b1, c.b2, c.a1, c.a2 };
        for (int i = 0; i < 5; ++i) { worst = std::max (worst, std::fabs (got[i] - r.c[i])); CHECK_NEAR (got[i], r.c[i], 1e-12); }
    }
    MEASURE ("diferencia máxima de coeficientes frente a la referencia en Python: %.3g", worst);
}

TEST (eq3_cascade_response_matches_python_reference)
{
    Eq3Processor p;
    p.prepare (48000, 512);
    p.setParameter (Eq3Processor::LowFreq, 100);  p.setParameter (Eq3Processor::LowGain, 6);
    p.setParameter (Eq3Processor::MidFreq, 3000); p.setParameter (Eq3Processor::MidGain, -4);
    p.setParameter (Eq3Processor::HighFreq, 12500); p.setParameter (Eq3Processor::HighGain, 8);
    const double ref[][2] = { { 30, 0.330009783815 }, { 100, 5.99595506822 }, { 500, 0.0332201809236 }, { 3000, -3.70749692572 },
                              { 8000, 2.27482652375 }, { 12500, 7.85633733332 }, { 20000, 0.691462773639 } };
    for (const auto& r : ref) CHECK_NEAR (p.targetResponseDb (r[0]), r[1], 1e-9);
}

TEST (eq3_center_gain_is_exact_cut_mirrors_boost_and_is_always_stable)
{
    double worstCenter = 0, worstMirror = 0, worstPole = 0;
    for (double rate : { 44100.0, 48000.0, 96000.0 })
        for (int b = 0; b < eq3::kBands; ++b)
            for (float f : eq3::kFrequencies[b])
                for (float g = eq3::kMinGainDb; g <= eq3::kMaxGainDb; g += eq3::kGainStepDb)
                {
                    const auto c = eq3::design (rate, f, g);
                    worstCenter = std::max (worstCenter, std::fabs (eq3::responseDb (c, rate, f) - g));
                    const auto m = eq3::design (rate, f, -g);
                    for (double hz : { 20.0, 90.0, 1000.0, 7000.0, 18000.0 })
                        worstMirror = std::max (worstMirror, std::fabs (eq3::responseDb (c, rate, hz) + eq3::responseDb (m, rate, hz)));
                    // Polos dentro del círculo unidad: |a2| < 1 y |a1| < 1 + a2.
                    worstPole = std::max ({ worstPole, std::fabs (c.a2), std::fabs (c.a1) - c.a2 });
                    CHECK (std::fabs (c.a2) < 1.0 && std::fabs (c.a1) < 1.0 + c.a2);
                }
    MEASURE ("error máximo en la frecuencia central: %.3g dB; asimetría corte/realce: %.3g dB; |a2| máx: %.6f", worstCenter, worstMirror, worstPole);
    CHECK (worstCenter < 1e-9);
    CHECK (worstMirror < 1e-9);
}

TEST (eq3_flat_and_bypass_are_bit_exact_identity)
{
    std::mt19937 rng (5);
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    std::vector<float> x (48000);
    for (auto& v : x) v = d (rng);

    Eq3Processor flat;
    flat.prepare (48000, 512);
    CHECK (run (flat, x, 512) == x);

    // Con ajustes fuertes y bypass desde el principio: también idéntica.
    Eq3Processor byp;
    byp.setParameter (Eq3Processor::LowGain, 12); byp.setParameter (Eq3Processor::MidGain, -12); byp.setParameter (Eq3Processor::HighGain, 12);
    byp.setParameter (Eq3Processor::Bypass, 1);
    byp.prepare (48000, 512);
    CHECK (run (byp, x, 512) == x);

    // Tras una rampa de ida y vuelta a 0 dB la salida vuelve a ser la entrada exacta (el estado residual se agota).
    Eq3Processor back;
    back.prepare (48000, 512);
    auto y = run (back, x, 256, [&] (int s) {
        if (s == 0) back.setParameter (Eq3Processor::MidGain, 8);
        if (s == 9984) back.setParameter (Eq3Processor::MidGain, 0);
    });
    size_t firstExact = y.size();
    for (size_t i = y.size(); i-- > 0;) { if (y[i] != x[i]) break; firstExact = i; }
    MEASURE ("tras volver a 0 dB en la muestra 9984, identidad exacta desde la muestra %zu", firstExact);
    CHECK (firstExact < 30000);
}

TEST (eq3_measured_sine_gain_matches_design)
{
    struct Case { int param; float hz, g; };
    const Case cases[] = { { 0, 100, 6 }, { 0, 50, -12 }, { 2, 1500, -8 }, { 2, 800, 12 }, { 4, 10000, 12 }, { 4, 15000, -6 } };
    double worst = 0;
    for (double rate : { 44100.0, 48000.0 })
        for (const auto& k : cases)
        {
            Eq3Processor p;
            p.setParameter (k.param, k.hz);
            p.setParameter (k.param + 1, k.g);
            p.prepare (rate, 512);
            const auto x = sine ((int) rate, k.hz, rate, 0.1f);
            const auto y = run (p, x, 480);
            const double got = 20 * std::log10 (rms (y, (size_t) rate / 2, y.size()) / rms (x, (size_t) rate / 2, x.size()));
            const double expect = p.targetResponseDb (k.hz);
            worst = std::max (worst, std::fabs (got - expect));
            CHECK_NEAR (got, expect, 0.05);
            CHECK_NEAR (expect, k.g, 0.15); // las otras bandas, planas, casi no influyen
        }
    MEASURE ("error máximo entre ganancia medida con un seno y la de diseño: %.4f dB", worst);
}

TEST (eq3_parameter_jumps_are_click_free)
{
    // Un seno de 1 kHz; a mitad se salta de 0 a +12 dB y de 400 Hz a 1,5 kHz en la banda media (el peor caso).
    // Medida de clic: segunda diferencia máxima de la salida, comparada con la del estado estable final.
    const double rate = 48000;
    const auto x = sine (48000, 1000, rate, 0.25f);
    auto jump = [&] (AudioProcessor& p, int s) {
        if (s == 24000) { p.setParameter (Eq3Processor::MidGain, 12); p.setParameter (Eq3Processor::MidFreq, 1500); }
    };
    Eq3Processor p;
    p.setParameter (Eq3Processor::MidFreq, 400);
    p.prepare (rate, 256);
    const auto y = run (p, x, 256, [&] (int s) { jump (p, s); });
    const double steady = maxSecondDiff (y, 40000, 48000);
    const double transition = maxSecondDiff (y, 23900, 26000);

    // El mismo salto sin suavizado (coeficientes cambiados de golpe) para comprobar que la medida detecta clics.
    auto cOld = eq3::design (rate, 400, 0), cNew = eq3::design (rate, 1500, 12);
    std::vector<float> z = x;
    double s1 = 0, s2 = 0;
    for (size_t i = 0; i < z.size(); ++i)
    {
        const auto& c = i < 24000 ? cOld : cNew;
        const double in = z[i], out = c.b0 * in + s1;
        s1 = c.b1 * in - c.a1 * out + s2;
        s2 = c.b2 * in - c.a2 * out;
        z[i] = (float) out;
    }
    const double abrupt = maxSecondDiff (z, 23900, 26000);
    MEASURE ("segunda diferencia máx.: estable %.5f, con rampa %.5f, sin rampa %.5f", steady, transition, abrupt);
    CHECK (transition <= steady * 1.10);
    CHECK (abrupt > steady * 1.5); // la prueba sí distingue un clic
}

TEST (eq3_output_is_independent_of_block_size)
{
    std::mt19937 rng (8);
    std::uniform_real_distribution<float> d (-0.5f, 0.5f);
    std::vector<float> x (20000);
    for (auto& v : x) v = d (rng);
    std::vector<float> first;
    for (int block : { 1, 7, 64, 480, 4096 })
    {
        Eq3Processor p;
        p.setParameter (Eq3Processor::LowGain, 4); p.setParameter (Eq3Processor::MidGain, -6); p.setParameter (Eq3Processor::HighGain, 10);
        p.prepare (48000, 4096);
        const auto y = run (p, x, block);
        if (first.empty()) first = y;
        CHECK_MSG (y == first, "bloque " + std::to_string (block));
    }
}

TEST (eq3_process_does_not_allocate_even_while_changing_settings)
{
    Eq3Processor p;
    p.prepare (48000, 4096);
    std::vector<float> l (4096, 0.1f), r (4096, -0.1f);
    float* io[2] = { l.data(), r.data() };
    std::mt19937 rng (4);
    cstest::allocationCount.store (0);
    cstest::countAllocations.store (true);
    for (int i = 0; i < 3000; ++i)
    {
        p.setParameter ((int) (rng() % Eq3Processor::NumParams), (float) ((int) (rng() % 30000) - 15000) / 1000.0f * 1.0f);
        if (i % 7 == 0) p.setParameter (Eq3Processor::LowFreq, (float) (rng() % 500));
        std::fill (l.begin(), l.end(), 0.1f); // señal nueva en cada bloque (si no, se realzaría sin fin)
        std::fill (r.begin(), r.end(), -0.1f);
        p.process (io, 2, 1 + (int) (rng() % 4096));
        for (float v : l) if (! std::isfinite (v)) { CHECK (std::isfinite (v)); break; }
    }
    cstest::countAllocations.store (false);
    const long n = cstest::allocationCount.load();
    MEASURE ("reservas de memoria en 3000 bloques de process() con ajustes cambiando: %ld", n);
    CHECK (n == 0);
}

TEST (eq3_settings_snap_persist_and_reject_bad_state)
{
    Eq3Processor p;
    p.setParameter (Eq3Processor::LowGain, 5.1f);
    p.setParameter (Eq3Processor::LowFreq, 120);
    p.setParameter (Eq3Processor::MidFreq, 1100);  // más cerca (en octavas) de 1500 que de 800
    p.setParameter (Eq3Processor::HighGain, -40);
    p.setParameter (Eq3Processor::MidGain, -0.9f); // redondea a 0 (sin -0)
    CHECK (p.getParameter (Eq3Processor::LowGain) == 6.0f);
    CHECK (p.getParameter (Eq3Processor::LowFreq) == 100.0f);
    CHECK (p.getParameter (Eq3Processor::MidFreq) == 1500.0f);
    CHECK (p.getParameter (Eq3Processor::HighGain) == -12.0f);
    CHECK (p.getParameter (Eq3Processor::MidGain) == 0.0f && ! std::signbit (p.getParameter (Eq3Processor::MidGain)));
    p.setParameter (Eq3Processor::Bypass, 0.7f);
    CHECK (p.getParameter (Eq3Processor::Bypass) == 1.0f);
    p.setParameter (Eq3Processor::Bypass, 0.0f);
    const std::string saved = p.saveState();

    Eq3Processor q;
    CHECK (q.loadState (saved));
    for (int i = 0; i < Eq3Processor::NumParams; ++i) CHECK (q.getParameter (i) == p.getParameter (i));
    CHECK (! q.loadState ("{\"lowGain\": 99}"));
    CHECK (! q.loadState ("{\"lowGain\": \"x\"}"));
    CHECK (! q.loadState ("no json"));
    CHECK (q.getParameter (Eq3Processor::LowGain) == 6.0f); // un estado malo no cambia nada

    const auto ps = p.parameters();
    CHECK (ps.size() == (size_t) Eq3Processor::NumParams && ps[0].id == "lowFreq" && ps[0].minValue == 50.0f && ps[0].maxValue == 400.0f && ps[1].minValue == -12.0f);
    CHECK (createProcessor ("cs.eq3") != nullptr);
}

TEST (eq3_recovers_from_non_finite_input)
{
    Eq3Processor p;
    p.setParameter (Eq3Processor::LowGain, 6);
    p.prepare (48000, 256);
    std::vector<float> x (256, 0.1f);
    x[10] = std::nanf ("");
    float* io[2] = { x.data(), x.data() };
    p.process (io, 1, 256);
    std::vector<float> y (256, 0.1f);
    float* io2[1] = { y.data() };
    p.process (io2, 1, 256);
    for (float v : y) CHECK (std::isfinite (v));
}

TEST (session_eq_insert_changes_the_mix_persists_and_undoes)
{
    Engine engine;
    engine.prepare (48000, 1024);
    Session s (engine);
    const std::string dir = cstest::tempDir ("eq3_session");
    auto call = [&] (const nlohmann::json& q) { return nlohmann::json::parse (handleCommand (s, engine, q.dump())); };
    CHECK (call ({ { "cmd", "createProject" }, { "folder", dir + "/p" }, { "name", "EQ" } })["ok"] == true);
    const std::string t = call ({ { "cmd", "addTrack" }, { "name", "Bajo" } })["id"];

    AudioData a;
    a.sampleRate = 48000;
    a.allocate (1, 48000);
    for (Frame i = 0; i < 48000; ++i) a.channels[0][(size_t) i] = 0.05f * (float) std::sin (2 * kPi * 100 * (double) i / 48000);
    std::string err;
    writeWav (dir + "/in.wav", a, WavFormat::Float32, err);
    CHECK (call ({ { "cmd", "importWav" }, { "path", dir + "/in.wav" }, { "trackId", t }, { "at", 0 } })["ok"] == true);

    auto exportedDb = [&] (const std::string& name) {
        CHECK (call ({ { "cmd", "export" }, { "path", dir + "/" + name }, { "bits", 32 } })["ok"] == true);
        AudioData o;
        std::string e2;
        CHECK (readWav (dir + "/" + name, o, e2));
        const auto& L = o.channels[0];
        return 20 * std::log10 (rms (L, 24000, 47000));
    };
    const double dry = exportedDb ("dry.wav");

    CHECK (call ({ { "cmd", "processorTypes" } })["types"].size() >= 2);
    CHECK (call ({ { "cmd", "addInsert" }, { "trackId", t }, { "type", "cs.nope" } })["ok"] == false);
    const std::string ins = call ({ { "cmd", "addInsert" }, { "trackId", t }, { "type", "cs.eq3" } })["id"];
    CHECK (ins.rfind ("ins", 0) == 0);
    const double flat = exportedDb ("flat.wav");
    CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", ins }, { "param", "lowFreq" }, { "value", 100 } })["ok"] == true);
    CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", ins }, { "param", "lowGain" }, { "value", 12 } })["ok"] == true);
    CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", ins }, { "param", "nada" }, { "value", 1 } })["ok"] == false);
    CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", "ins_x" }, { "param", "lowGain" }, { "value", 1 } })["ok"] == false);
    const double boosted = exportedDb ("boost.wav");
    MEASURE ("exportación con seno de 100 Hz: sin efecto %.3f dB, EQ plano %.3f dB, grave +12 dB en 100 Hz %.3f dB", dry, flat, boosted);
    CHECK_NEAR (flat, dry, 1e-6);
    CHECK_NEAR (boosted - dry, 12.0, 0.1);

    // El estado de la interfaz lleva el efecto con sus ajustes.
    auto st = call ({ { "cmd", "state" } });
    const auto& jins = st["project"]["tracks"][0]["inserts"];
    CHECK (jins.size() == 1 && jins[0]["type"] == "cs.eq3");
    CHECK (nlohmann::json::parse (jins[0]["state"].get<std::string>())["lowGain"] == 12.0);

    // Guardar y reabrir conserva los ajustes.
    CHECK (call ({ { "cmd", "save" } })["ok"] == true);
    s.close();
    CHECK (s.openProject (dir + "/p").ok);
    CHECK_NEAR (exportedDb ("reopen.wav") - dry, 12.0, 0.1);

    // Quitar y deshacer: vuelve con los mismos ajustes; rehacer lo quita otra vez.
    CHECK (call ({ { "cmd", "removeInsert" }, { "insertId", ins } })["ok"] == true);
    CHECK_NEAR (exportedDb ("removed.wav"), dry, 1e-6);
    CHECK (call ({ { "cmd", "undo" } })["ok"] == true);
    CHECK_NEAR (exportedDb ("undo.wav") - dry, 12.0, 0.1);
    // Un ajuste tras el deshacer, y luego deshacer otra cosa: el ajuste (como la mezcla) se conserva.
    CHECK (call ({ { "cmd", "setInsertParam" }, { "insertId", ins }, { "param", "lowGain" }, { "value", 6 } })["ok"] == true);
    CHECK (call ({ { "cmd", "addTrack" }, { "name", "Otra" } })["ok"] == true);
    CHECK (call ({ { "cmd", "undo" } })["ok"] == true);
    CHECK_NEAR (exportedDb ("keep.wav") - dry, 6.0, 0.1);
    CHECK (call ({ { "cmd", "redo" } })["ok"] == true);
    CHECK (call ({ { "cmd", "removeInsert" }, { "insertId", "ins_x" } })["ok"] == false);
}
