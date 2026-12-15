# Estudio: plugins Cauce para PC (VST3 / CLAP) — solo investigación

Estado: **estudio documental. No se construyó ningún plugin.** Datos de licencias a re-verificar antes de decidir.

## Formatos
- **VST3** (Steinberg): el SDK se publica con licencia MIT (según lo indicado por Diego; verificar la versión concreta del SDK y el LICENSE del repositorio antes de usarlo). Usan VST3 FL Studio, Ableton, Cubase, Bitwig, REAPER, Studio One.
- **CLAP** (licencia MIT): soportado por Bitwig, REAPER y otros; **no** por FL Studio ni Ableton (a verificar por versión). Es más simple de implementar.
- Un marco como JUCE o un envoltorio (clap-wrapper) puede producir ambos, pero JUCE tiene licencia propia (GPL/comercial): evaluar antes. Alternativa sin marco: C++ puro + SDK directo.

## Qué reutilizar
El motor `cs_core` es C++17 sin JUCE, con DSP portable (Drums, Synth, efectos). Un plugin pequeño (p. ej. Cauce Drums o un efecto) envolvería un solo módulo, sin tocar el motor móvil.

## Fases distintas (no mezclar)
1. **Compilación**: CMake en Windows (MSVC) o cross-compilación; gratuito.
2. **Pruebas locales**: `pluginval` (gratuito) y abrir en REAPER (prueba gratuita) / hosts reales.
3. **Distribución**: ZIP con la carpeta `.vst3` en `C:\Program Files\Common Files\VST3`; instalador opcional (Inno Setup, gratuito).
4. **Firma de código**: no es obligatoria para que el plugin funcione. Sin firma, Windows SmartScreen mostrará advertencias; el certificado se evalúa solo si se distribuye públicamente. **No se compra nada ahora.**
5. **Compatibilidad por host**: cada DAW requiere prueba propia (automatización, estado, latencia, tamaño de bloque variable).

## Riesgos
- Mantener dos bases (móvil y plugin) divergentes si no se aísla el DSP.
- Presets/muestras: solo con derechos de redistribución.
- Estado y versionado de parámetros desde el día uno.

## Recomendación
No empezar ahora. Primero validar la exportación en FL/Ableton/REAPER. Luego, prueba de viabilidad: un efecto simple como CLAP, probado en REAPER, ~1–2 días. Decisión de Diego.
