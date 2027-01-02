#pragma once
// Ecualizador de tres bandas (grave, medio, agudo) con frecuencias y ganancias por pasos y "Q proporcional":
// cuanto mayor es la ganancia de una banda, más estrecha es su campana.
//
// Es la versión de tiempo real de la referencia en Python aprobada (biquad de campana por transformada bilineal,
// ancho = 8 / (|g| + 2) octavas con compensación de la deformación de la bilineal). Diferencias deliberadas:
//  - funciona a cualquier frecuencia de muestreo (la referencia solo a 48 kHz);
//  - los cambios de ajuste se suavizan (rampa de 20 ms en dB y en octavas, coeficientes recalculados cada
//    kChunk muestras) para que no haya clics;
//  - 0 dB no se trata como caso especial: con A = 1 el numerador y el denominador son idénticos y la salida es
//    la entrada exacta (bit a bit) mientras el filtro esté en reposo, sin saltos al pasar por 0 dB.
//  - "bypass" lleva las tres ganancias a 0 dB con la misma rampa (comparar con/sin ecualizador sin clics).
#include "cs/Processor.h"

#include <array>
#include <atomic>

namespace cs
{
namespace eq3
{
constexpr int kBands = 3;            // 0 = grave, 1 = medio, 2 = agudo
constexpr int kFreqSteps = 5;
constexpr float kMinGainDb = -12.0f, kMaxGainDb = 12.0f, kGainStepDb = 2.0f;
extern const float kFrequencies[kBands][kFreqSteps]; // Hz
extern const float kDefaultFrequency[kBands];        // el valor central de cada lista

struct Coefs
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; // normalizados (a0 = 1)
};

float snapFrequency (int band, float hz); // al valor permitido más cercano (en octavas)
float snapGain (float db);                // a -12..12 en pasos de 2 dB
double bandwidthOctaves (double gainDb);  // 8 / (|g| + 2)
Coefs design (double sampleRate, double hz, double gainDb);
double responseDb (const Coefs& c, double sampleRate, double hz);
} // namespace eq3

class Eq3Processor final : public AudioProcessor
{
public:
    // Índices de parámetro (estables: se guardan en el proyecto por id).
    enum Param { LowFreq, LowGain, MidFreq, MidGain, HighFreq, HighGain, Bypass, NumParams };
    static constexpr int kChunk = 16;       // muestras entre recálculos de coeficientes durante una rampa
    static constexpr int kMaxChannels = 8;

    Eq3Processor();
    std::string typeId() const override { return "cs.eq3"; }
    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process (float* const* io, int numChannels, int numFrames) override;
    std::vector<ParameterInfo> parameters() const override;
    void setParameter (int index, float value) override;
    float getParameter (int index) const override;

    // Respuesta en dB de la cascada con los ajustes de destino (para pruebas y para dibujar la curva).
    double targetResponseDb (double hz) const;

private:
    struct Band
    {
        double gain = 0, logFreq = 0;        // valores actuales (dB, log2 Hz)
        double targetGain = 0, targetLogFreq = 0;
        double gainStep = 0, logFreqStep = 0; // por muestra
        int remaining = 0;                    // muestras de rampa pendientes
        eq3::Coefs c;
        std::array<std::array<double, 2>, kMaxChannels> s {}; // estado DF-II transpuesta por canal
    };
    void readTargets (double& g, double& lf, int band) const;
    void redesign (Band& b) const;

    std::array<std::atomic<float>, NumParams> params;
    std::array<Band, eq3::kBands> bands {};
    double rate = 48000;
    int rampSamples = 960;
};
} // namespace cs
