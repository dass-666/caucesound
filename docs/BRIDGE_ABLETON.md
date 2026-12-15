# Cauce Bridge → Ableton Live: guía de importación

**Estado: SIN PROBAR en Ableton Live.** Misma advertencia que para FL Studio: los archivos están validados con
herramientas independientes; el comportamiento de Live es lo que se espera y debe confirmarse con
`BRIDGE_ACCEPTANCE_WINDOWS.md`. Live no abre `.dawproject`; el camino es WAV + MIDI.

## Preparar el proyecto

1. Descomprime el ZIP. Lee en `manifest.json`: `song.bpm`, `song.beatsPerBar`, `song.sampleRate`.
2. Nuevo Set de Live. Pon el tempo (control TEMPO) y el compás (Time Signature) igual que el manifiesto.
3. Si el Set es de otra frecuencia (Preferencias → Audio), Live reconvertirá los WAV al reproducirlos; para un chequeo
   exacto usa la misma `sampleRate` que el manifiesto.

## Stems

1. Pasa a la vista **Arrangement** (Tab). Arrastra todos los WAV de `stems/` a pistas distintas y suéltalos en
   **1.1.1** (el principio del compás 1). Todos empiezan y terminan juntos.
2. **Warp:** los stems ya están al tempo del Set. Para que Live no los toque, desactiva **Warp** en cada clip (selecciona
   todos los clips y pulsa el botón *Warp*). Con Warp activo y el tempo igual, el audio debe sonar igual, pero con Warp
   apagado el resultado es exacto y verificable. Si cambias el tempo del Set después, con Warp apagado el audio **no**
   sigue al tempo: es lo esperado.
3. Pon `mix/*_mezcla.wav` en una pista silenciada como referencia. Comparación: activa/desactiva los stems frente a la
   mezcla; en modo *con efectos* la suma de stems es la mezcla (sin el volumen de master). Mantén los `retorno_*`.

## MIDI

1. Arrastra `midi/*.mid` al Arrangement. **Se espera** que Live ofrezca importar el tempo/compás del archivo y que cree
   una pista MIDI por pista del archivo. Acepta solo si coincide con el manifiesto.
2. Pistas melódicas: sin Program Change. Carga el instrumento que prefieras (Wavetable, Operator, Analog…).
3. **Batería:** canal 10, notas General MIDI (kick 36, snare 38, clap 39, closed hat 42, open hat 46, rim 37, cowbell 56,
   tom 45; los carriles sin equivalente en GM, desde la 82). Un **Drum Rack** tiene un pad por nota: la primera página
   cubre normalmente las notas 36-51 (a verificar en tu versión); 52 en adelante (cowbell 56, etc.) están en otras
   páginas del rack. Opciones: (a) cargar un kit de Live y comparar la nota de cada pad con la tabla de `drumMap`, o
   (b) usar `stems/drums/` (opción «piezas de batería») como audio.
4. Los sonidos de **Cauce Drums / Cauce Synth** no existen en Live: el MIDI sonará con el instrumento que elijas.

## Duración y sincronía

El WAV dura `song.seconds`; un clip que cae en 1.1.1 y termina en el compás N coincide con el de la mezcla de referencia.
Si no, medir con el validador (`E-ALIGN`) antes de culpar a Live.

## Qué NO viaja

Instrumentos y efectos Cauce (van dentro del audio), automatización y cambios de tempo (no existen en el modelo).
