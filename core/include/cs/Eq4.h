#pragma once
// Ecualizador de consola de cuatro bandas (grave, medio grave, medio agudo, agudo) con frecuencias y ganancias por
// pasos. Es el motor de "Ice EQ" en FrostBitten Studio. Contrato de parámetros: 12 ajustes (ver Param).
//
//  - Campana con "Q proporcional" (la misma que cs.eq3: ancho = 8 / (|g| + 2) octavas, eq3::design).
//  - Grave y agudo pueden ser campana o estante (estante de pendiente suave, S = 1, fórmulas de la bilineal).
//  - Salida general de -12 a +12 dB en pasos de 0,5 dB.
//  - Los cambios se suavizan en 20 ms (dB y octavas, coeficientes cada kChunk muestras). Cambiar campana <-> estante
//    lleva esa banda a 0 dB, cambia la forma allí (donde las dos formas son la identidad) y vuelve: sin clics.
//  - 0 dB es la identidad exacta (bit a bit) en reposo, sea cual sea la forma; "bypass" lleva todo a 0 dB con rampa.
#include "cs/Eq3.h"
#include "cs/Processor.h"

#include <array>
#include <atomic>

namespace cs
{
namespace eq4
{
constexpr int kBands = 4;            // 0 = grave, 1 = medio grave, 2 = medio agudo, 3 = agudo
constexpr int kFreqSteps = 7;
constexpr float kMinGainDb = -12.0f, kMaxGainDb = 12.0f, kGainStepDb = 2.0f;
constexpr float kMinOutputDb = -12.0f, kMaxOutputDb = 12.0f, kOutputStepDb = 0.5f;
extern const float kFrequencies[kBands][kFreqSteps]; // Hz
extern const float kDefaultFrequency[kBands];

enum Shape { Bell = 0, Shelf = 1 };

float snapFrequency (int band, float hz); // al valor permitido más cercano (en octavas)
float snapGain (float db);                // -12..12 en pasos de 2 dB
float snapOutput (float db);              // -12..12 en pasos de 0,5 dB
// Estante: grave (lowShelf = true) o agudo. hz es la frecuencia de esquina (mitad de la ganancia en dB).
eq3::Coefs designShelf (double sampleRate, double hz, double gainDb, bool lowShelf);
// Diseño de una banda: campana (eq3::design) o estante según la forma; el estante solo existe en grave y agudo.
eq3::Coefs designBand (double sampleRate, int band, int shape, double hz, double gainDb);
} // namespace eq4

class Eq4Processor final : public AudioProcessor
{
public:
    // Índices de parámetro (estables; el proyecto los guarda por id).
    enum Param
    {
        LowFreq, LowGain, LowShape, LmFreq, LmGain, HmFreq, HmGain, HighFreq, HighGain, HighShape, Output, Bypass,
        NumParams
    };
    static constexpr int kChunk = 16;
    static constexpr int kMaxChannels = 8;

    Eq4Processor();
    std::string typeId() const override { return "cs.eq4"; }
    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (float* const* io, int numChannels, int numFrames) override;
    std::vector<ParameterInfo> parameters() const override;
    void setParameter (int index, float value) override;
    float getParameter (int index) const override;

    // Respuesta en dB (bandas + salida) con los ajustes de destino: para pruebas y para dibujar la curva real.
    double targetResponseDb (double hz) const;

    static int freqParam (int band);
    static int gainParam (int band);
    static int shapeParam (int band); // -1 si la banda no tiene forma (medios)

private:
    struct Band
    {
        double gain = 0, logFreq = 0;
        double targetGain = 0, targetLogFreq = 0;
        double gainStep = 0, logFreqStep = 0;
        int remaining = 0;
        int shape = eq4::Bell, targetShape = eq4::Bell;
        eq3::Coefs c;
        std::array<std::array<double, 2>, kMaxChannels> s {};
    };
    bool bypassed() const;
    int readShape (int band) const;
    void redesign (int band);

    std::array<std::atomic<float>, NumParams> params;
    std::array<Band, eq4::kBands> bands {};
    double outDb = 0, outTarget = 0, outStep = 0;
    int outRemaining = 0;
    double rate = 48000;
    int rampSamples = 960;
};
} // namespace cs
