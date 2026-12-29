# Cauce Bridge para el navegador (`web/bridge`)

Exportador del **paquete Cauce Bridge v2** (`formatVersion 2`, [especificación](../../docs/CAUCE_BRIDGE_SPEC.md)) escrito en
JavaScript sin dependencias, para que **FrostBitten Studio** (web e iOS con Capacitor) saque una canción hacia FL Studio,
Ableton, REAPER, DAWproject o de vuelta a CAUCESOUND con el **mismo paquete** que exporta la app Android.

Produce: stems WAV estéreo alineados (16/24/32 bits), retornos de bus, piezas de batería opcionales, mezcla de
referencia, MIDI formato 1 a 960 ppq con la batería en el canal 10 y notas General MIDI, manifiesto con SHA-256 y README.

## Uso

```js
import { buildBridgePackage } from './web/bridge/src/index.js';

const { zip, manifest, fileName } = await buildBridgePackage({
  song: { id, name, bpm, beatsPerBar: 4, sampleRate: 48000, masterDb: 0 },
  mode: 'wet',            // con efectos (fader, paneo e inserts dentro del audio) | 'dry'
  bitDepth: 24,
  tracks: [
    { trackId, name, kind: 'drums', instrument: { kitIndex: 5 }, audio: [L, R],
      notes: [{ startBeat: 0, lengthBeats: 0.25, key: 0 /* carril */, velocity: 110 }] },
    { trackId, name, kind: 'synth', audio: [L, R], notes: [{ startBeat: 0, lengthBeats: 1, key: 36, velocity: 100 }] },
    { trackId, name, kind: 'audio', audio: [L, R], sends: [{ busId: 'bus1', level: 0.3 }] },
    { trackId: 'bus1', name: 'Reverb', kind: 'bus', audio: [L, R] },  // retorno del bus
  ],
  // mix opcional: si falta, la mezcla es la suma exacta de los stems en la mezcla × master
});
```

Para no tener todos los stems en memoria a la vez, `audio` puede ser una función `async () => [L, R]` que se llama
de una en una (entonces `mix` es obligatoria). `patternNotes` y `clipNotes` convierten un patrón de Cauce Drums o las
notas de un clip en notas absolutas exactamente como `cs::clipNotesAbsolute`.

El módulo **no renderiza**: recibe el audio que el estudio ya produce con su render sin conexión (en FrostBitten,
idéntico a la reproducción). Las notas pueden ir en ticks (`start`/`end`), negras (`startBeat`/`lengthBeats`) o segundos.
SHA-256 usa `crypto.subtle` y, si no existe (WebView no seguro), una implementación JS con el mismo resultado.

## Qué está comprobado (automático, Node 22 en Linux)

`node --test web/bridge/test/*.test.mjs` → 17/17 (también en la CI, trabajo `bridge-web`):

- Patrón (swing, redobles, recorte) y notas de clip → notas: **idéntico** a `cs::clipNotesAbsolute`.
- Mapa de batería → GM **idéntico** al de `cs::resolveDrumMap` en los 11 kits y en el kit desconocido
  (referencia generada con el propio C++: `test/fixtures/drummap-golden.cpp`).
- Paquetes con y sin efectos, 16 y 24 bits, con piezas de batería: **VÁLIDOS** para `tools/bridge/cauce_bridge_validate.py`
  (hashes, alineación, MIDI, mapa GM, prueba de suma de stems).
- `tools/bridge/cauce_bridge_import.py` reconstruye la mezcla: diferencia máxima ≈1.6e-7 (tolerancia 1.2e-5).
- MIDI leído por un lector de terceros (`mido`) con su propia tabla GM.
- Byte alterado → rechazo (`E-CRC`/`E-HASH`); salida reproducible byte a byte; entradas inválidas rechazadas.

**No comprobado:** dentro de FrostBitten (falta acceso al repositorio), en Safari/iPhone, en Chrome Android ni en un DAW real.

## Regenerar la referencia del mapa GM

```
cmake -S . -B build && cmake --build build --target cs_core
g++ -std=c++17 -Icore/include -Ithird_party web/bridge/test/fixtures/drummap-golden.cpp \
    build/core/libcs_core.a build/core/libcs_solo.a build/core/libcs_vocalshift.a -lz -lpthread -o /tmp/dump
/tmp/dump > web/bridge/test/fixtures/drummap-golden.json
```

## Límites

ZIP clásico sin ZIP64 (< 4 GiB). Los WAV se arman en memoria: 3 min a 48 kHz son ≈52 MB por stem a 24 bits
(≈35 MB a 16 bits), así que 16 pistas + mezcla ≈ 880 MB a 24 bits. En el teléfono usar `output: 'blob'` (no copia el
paquete otra vez) y 16 bits («Lite», como en Android). Consumo real en el S23: **sin medir**.
