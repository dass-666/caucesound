# Contrato técnico CauceSound Mobile → FrostBitten Studio (para revisión de Ronaldo)

Estado: **propuesta para revisar**. Escrito solo con lo que CAUCESOUND exporta hoy. No se ha accedido al código, al
repositorio ni al servidor de FrostBitten, y no se ha modificado nada suyo. No se asume que FrostBitten tenga pistas
MIDI, sampler ni soporte de DAWproject: **el primer objetivo es importar stems de audio**, todo lo demás es opcional.

Referencia completa del formato: `docs/CAUCE_BRIDGE_SPEC.md`. Dos paquetes de demostración generados con el motor de
CAUCESOUND, sin material de terceros (33 s, 140 BPM, 4/4): **Lite** `cauce-bridge-lite-demo.zip` (45 MB, WAV 16 bits,
6 stems + mezcla de referencia + MIDI; es el que debe usar para la primera prueba, también en iPhone) y **Full**
`cauce-bridge-full-demo.zip` (144 MB, 24 bits, con las 8 piezas de batería por separado y el proyecto original).
Hay un importador de referencia que hace exactamente lo de este documento: `tools/bridge/cauce_bridge_import.py`
(ver `docs/BRIDGE_REFERENCE_IMPORTER.md`); si su importador y el nuestro difieren, el nuestro es el que hay que corregir
o discutir. Notas para Safari/iPhone (memoria, formatos): `docs/BRIDGE_WEB_IPHONE_NOTES.md`.
Validador sin dependencias: `tools/bridge/cauce_bridge_validate.py`.

## Lo mínimo que tiene que hacer FrostBitten (nivel 1)

1. Abrir el ZIP y leer `manifest.json`.
2. Comprobar `format == "cauce-daw"` y `formatVersion` ∈ {1, 2}.
3. Fijar el tempo y el compás del proyecto con `song.bpm` y `song.beatsPerBar`/4.
4. Por cada stem de `stems[]` con `role` = `track` o `busReturn`: decodificar el WAV y crear una pista, colocando el
   clip en el tiempo 0.
5. (Opcional) crear una pista silenciada con `mix` como referencia para comparar.
6. Ignorar todo lo demás (`midi`, `project`, `tracks[].instrument`, `inserts`…). Un lector que haga solo esto ya es
   conforme.

Niveles posteriores, a decidir por ustedes: 2 = respetar nombre/orden/color/volumen/panorama de `tracks[]`; 3 = importar
el MIDI como datos (solo si FrostBitten tiene editor de notas); 4 = piezas de batería (`stems/drums/`).

## 1. Estructura exacta del ZIP

```
nombre-cauce-daw.zip            (ZIP con método «stored»: sin compresión, con CRC-32; no hace falta inflar nada)
├── manifest.json               obligatorio, UTF-8
├── README.txt                  informativo
├── stems/NN_<Pista>.wav        role "track"          — un archivo por pista con contenido
├── stems/NN_retorno_<Bus>.wav  role "busReturn"      — retorno de un efecto compartido (reverb); solo modo "wet"
├── stems/drums/NN_<Bateria>_<Pieza>.wav   role "drumLane" — opcional: una pieza de batería sola
├── mix/<Cancion>_mezcla.wav    role "mix"            — referencia
├── midi/<Cancion>.mid          MIDI formato 1        — opcional
└── project/<Cancion>.caucesound  proyecto original   — opcional, solo para volver a CAUCESOUND
```

Nombres de archivo: solo ASCII (sin espacios ni acentos), rutas con `/`. Los nombres reales (con acentos) están en el
manifiesto. Cada parte puede faltar: su entrada en el manifiesto será `null` o una lista vacía.

## 2. Ejemplo de manifiesto (ilustrativo, abreviado)

```json
{
  "format": "cauce-daw", "formatVersion": 2, "generator": "CAUCESOUND", "generatorVersion": "0.10.1+bridge.1",
  "createdUtc": "2026-12-15T07:17:00Z", "mode": "wet",
  "bridge": { "name": "Cauce Bridge Package", "version": "1.0" },
  "song": {
    "id": "prj_582d2e1a755d", "name": "Ejemplo trap", "bpm": 140.0, "beatsPerBar": 4, "beatUnit": 4,
    "timeSignature": { "numerator": 4, "denominator": 4 }, "sampleRate": 48000,
    "frames": 1601794, "framesPerFile": 1601794, "startFrame": 0, "startSeconds": 0.0, "seconds": 33.3707,
    "contentFrames": 1398857, "masterDb": -1.0, "masterAppliedToStems": false
  },
  "stems": [
    { "file": "stems/01_Drums.wav", "sha256": "…64 hex…", "bytes": 6407220, "role": "track",
      "trackId": "trk_bd8bd643a07c", "name": "Drums", "kind": "drums", "channels": 2, "sampleRate": 48000,
      "bitDepth": 16, "frames": 1601794, "offsetFrames": 0, "inMix": true, "volumeDb": -3.0, "pan": 0.0,
      "volumeAndPanApplied": true, "insertsApplied": ["cs.compressor"], "insertsNotApplied": [],
      "muted": false, "solo": false, "peakDb": -3.8, "clippedSamples": 0 },
    { "file": "stems/06_retorno_Reverb.wav", "role": "busReturn", "name": "Reverb", "inMix": true, "…": "…" },
    { "file": "stems/drums/01_Drums_Kick.wav", "role": "drumLane", "parentTrackId": "trk_bd8bd643a07c",
      "lane": 0, "laneName": "Kick", "gmNote": 36, "inMix": false, "excludeFromSum": true, "…": "…" }
  ],
  "mix": { "file": "mix/Ejemplo_trap_mezcla.wav", "role": "mix", "masterDb": -1.0, "sha256": "…", "bytes": 6407220, "…": "…" },
  "tracks": [
    { "order": 1, "trackId": "trk_bd8bd643a07c", "name": "Drums", "kind": "drums", "color": "#3B82F6",
      "volumeDb": -3.0, "pan": 0.0, "muted": false, "solo": false,
      "instrument": { "type": "cs.drums", "kitName": "Cauce Trap", "identityKnown": true },
      "audioFiles": [ { "file": "stems/01_Drums.wav", "role": "track" } ], "midiTrack": 1, "hasContent": true },
    { "order": 5, "trackId": "trk_44ad82d56be1", "name": "Voz", "kind": "audio", "audioFiles": [], "midiTrack": null, "hasContent": false }
  ],
  "midi": { "file": "midi/Ejemplo_trap.mid", "format": 1, "ticksPerQuarter": 960, "notes": 508, "drumChannel": 10,
            "tracks": [ { "name": "Drums", "channel": 10, "drums": true, "smfTrack": 1, "notes": 320, "drumMapping": "gm", "…": "…" } ] },
  "project": { "file": "project/Ejemplo_trap.caucesound", "…": "…" },
  "skipped": [], "notTranslated": [ "…" ]
}
```

(Los `…` abrevian campos. Los identificadores, las fechas y los hashes cambian en cada exportación; el manifiesto real y completo está en el ZIP de ejemplo.)

## 3. Campos obligatorios y opcionales para un importador de stems

| Obligatorio | Para qué |
|---|---|
| `format`, `formatVersion` | saber si lo entiendes |
| `song.bpm`, `song.beatsPerBar`, `song.sampleRate`, `song.frames` | tempo, compás, frecuencia y duración |
| `stems[].file`, `.sha256`, `.bytes`, `.role`, `.name`, `.inMix` | qué cargar, comprobar y si suena en la mezcla |

| Opcional (ignorable) | Para qué sirve si lo usas |
|---|---|
| `tracks[]` | orden, color y nivel original de cada pista |
| `stems[].volumeDb`, `.pan`, `.muted`, `.solo`, `.volumeAndPanApplied` | mostrar los ajustes originales (¡ya están aplicados en el audio si `volumeAndPanApplied` es true!) |
| `mix` | pista de referencia |
| `midi`, `project`, `skipped`, `notTranslated`, `render` | datos para niveles posteriores o informativos |

Regla de oro: **un campo desconocido se ignora, un campo obligatorio ausente rechaza el paquete.**

## 4. Cómo reconstruir las pistas

```js
// pseudocódigo (JavaScript)
const m = JSON.parse(manifestText);
if (m.format !== 'cauce-daw' || ![1, 2].includes(m.formatVersion)) throw new Error('paquete no compatible');
project.setTempo(m.song.bpm); project.setTimeSignature(m.song.beatsPerBar, 4);
const order = m.tracks ? m.tracks.map(t => t.trackId) : null;           // v2: orden del proyecto original
const stems = m.stems.filter(s => s.role === 'track' || s.role === 'busReturn');   // nivel 1
stems.sort((a, b) => (order ? order.indexOf(a.trackId) : 0) - (order ? order.indexOf(b.trackId) : 0)); // los retornos van al final
for (const s of stems) {
  const bytes = await readZipEntry(s.file);
  if (await sha256Hex(bytes) !== s.sha256 || bytes.byteLength !== s.bytes) throw new Error('archivo dañado: ' + s.file);
  const buffer = await audioContext.decodeAudioData(bytes.slice(0).buffer);
  project.addTrack({ name: s.name, clipAt: 0, buffer, muted: !s.inMix });   // siempre en el tiempo 0
}
```

`sha256Hex` puede usar `crypto.subtle.digest('SHA-256', bytes)`. Como los stems están sin comprimir en el ZIP, basta
leer el directorio central y cortar los bytes del archivo; no hace falta inflar.

## 5. Tempo y duración

- Todos los WAV: `song.sampleRate` Hz, 2 canales, **exactamente** `song.frames` frames cada uno, empezando en el compás 1.
  No hay desplazamientos (`offsetFrames` = 0, `startFrame` = 0).
- Duración en segundos = `frames / sampleRate`. Incluye la cola de los efectos. No «cortes» los clips al final del
  contenido (`contentFrames`): la cola de la reverb está dentro de `frames`.
- Tempo único `song.bpm`, compás único `beatsPerBar/4`. No hay cambios de tempo ni automatización.
- Cuidado con el decodificador del navegador: `decodeAudioData` remuestrea a la frecuencia del `AudioContext`. Si el
  contexto no está a `song.sampleRate`, la longitud en muestras cambia. Para comparar con el manifiesto, crea el contexto
  con `new AudioContext({ sampleRate: m.song.sampleRate })` o compara en segundos, con tolerancia de 1 ms.
- WAV de 16, 24 o 32 bits (float): comprueba `stems[].bitDepth`. **A verificar por ustedes** que Safari de iPhone
  decodifique los tres (no se ha probado).

## 6. Validar integridad

Antes de usar un archivo: SHA-256 y tamaño del manifiesto. Rechazar el paquete entero si: falta `manifest.json`, el JSON
no se parsea, una ruta tiene `..`, empieza por `/`, tiene `\` o una letra de unidad, un archivo listado falta o su hash
no coincide, o los WAV no tienen todos `song.frames` frames. La lista completa de comprobaciones y sus códigos de error
está en la especificación §9 y la implementa `tools/bridge/cauce_bridge_validate.py`.

## 7. Plugins, instrumentos y efectos ausentes

No existen en FrostBitten y no hace falta que existan: `tracks[].instrument` e `inserts` son informativos. Los efectos
ya están renderizados dentro de los stems cuando `mode == "wet"`. No intenten recrear el sonido a partir de `preset`.

## 8. Stems con efectos y sin efectos

| Campo | `mode: "wet"` | `mode: "dry"` |
|---|---|---|
| `stems[].volumeAndPanApplied` | true: el fader y el panorama ya están en el audio | false: audio a 0 dB y centrado |
| `stems[].insertsApplied` / `insertsNotApplied` | tipos de efecto que están dentro del audio / vacío | vacío / tipos que **no** se aplicaron |
| `busReturn` | hay un stem por efecto compartido; **son parte de la mezcla, no los quiten** | no hay |
| Suma | stems con `inMix` y sin `excludeFromSum`, sumados = mezcla antes del master (diferencia medida 4e-7 en 24 bits) | no aplica |

Si FrostBitten aplica sus propios efectos, el modo `dry` es el adecuado; en modo `wet` no apliquen de nuevo el fader ni
el panorama de la pista (ya están dentro).

## 9. Compatibilidad entre versiones

`formatVersion` 1 (paquete para DAW de la 0.6) y 2 (Cauce Bridge 1.0) son compatibles: la 2 solo añade campos. Un
importador que haga el nivel 1 funciona con ambas. Si aparece `formatVersion` 3 o mayor: avisar y no importar (no se
sabe qué cambió). Los campos nuevos de futuras versiones 2.x se ignoran.

## 10. Casos de prueba y resultados esperados

Todos se pueden ejecutar sin FrostBitten con `tools/bridge/test_validator.py` (los 19 casos negativos y positivos del
validador) o con el ZIP de ejemplo.

| # | Entrada | Resultado esperado de un importador |
|---|---|---|
| T1 | `cauce-bridge-lite-demo.zip` | Importa 6 pistas de audio (Drums, 808, Melodía, Pad, Solo AI, retorno Reverb), todas desde 0 s, duración 33.37 s a 140 BPM, 4/4 |
| T2 | T1, comparar suma | Con los 6 stems sonando y sin la pista de mezcla suena igual que `mix/` (salvo −1 dB de master que solo lleva `mix/`) |
| T3 | ZIP con un stem alterado | Rechazo por hash (`E-HASH`) |
| T4 | ZIP con un stem de otra duración | Rechazo por desalineado (`E-ALIGN`) |
| T5 | ZIP con una ruta `../x.wav` | Rechazo por ruta peligrosa (`E-PATH`) |
| T6 | ZIP sin `manifest.json` o con JSON roto | Rechazo (`E-MANIFEST`) |
| T7 | `formatVersion: 99` | Rechazo con mensaje de versión (`E-VERSION`) |
| T8 | Manifiesto v1 (sin `tracks`) | Importa igual, usando `stems[]` |
| T9 | Paquete en modo `dry` | 5 pistas sin retorno de bus; no hay prueba de suma |
| T10 | Stems `drumLane` | Se importan opcionalmente; si no se usan, **no** se suman al resto (`excludeFromSum`) |
| T11 | Paquete sin `mix` ni `midi` | Importa igual |

## 11. Qué necesitamos saber de FrostBitten (preguntas para Ronaldo)

1. ¿Qué formatos de audio decodifica en Safari iPhone: WAV de 16, 24 y 32 bits?
2. ¿Cómo carga archivos: selector local, arrastrar y soltar, o subida al servidor? ¿Hay límite de tamaño (el ejemplo
   pesa 92 MB con 14 stems; sin piezas de batería, unos 45 MB)?
3. ¿Qué modelo de proyecto usa: pistas con clips en tiempo absoluto, o en compases/beats? ¿Soporta tempo fijo por proyecto?
4. ¿Tiene pistas MIDI o editor de notas? Si no, el nivel 3 queda fuera.
5. ¿Qué librería usa para ZIP (o prefiere que el paquete salga como carpeta + ZIP sin comprimir)?
6. ¿Cómo guarda los proyectos y si prefiere intercambiar `.dawproject` (formato abierto de Bitwig/PreSonus, licencia MIT)
   en lugar de nuestro manifiesto? Hoy **no** se asume que lo soporte.
7. ¿Cuánta memoria permite una pestaña en iPhone? (15 archivos de 33 s en float32 estéreo ocupan unos 190 MB decodificados.)
8. ¿Quiere un importador de referencia en JavaScript escrito por nosotros? Tendría que revisarlo y alojarlo él.

## 12. Resultado esperado del importador de referencia (medido)

| Paquete | Pistas en la mezcla | Diferencia máxima vs `mix/` | Resultado |
|---|---|---|---|
| Lite (16 bits) | 6 (Drums, 808, Melodía, Pad, Reverb, Solo AI) | 2,0e-4 (tolerancia 9,9e-4; 1 LSB de 16 bits = 3,1e-5) | EQUIVALENTE |
| Full (24 bits) | 6 (8 piezas de batería ignoradas) | 3,4e-7 | EQUIVALENTE |
| Modo sin efectos (`dry`) | 5 (sin retorno) | no se exige | aproximada: faltan efectos |

Reglas que un importador NO debe romper: no sumar `drumLane`; no volver a aplicar volumen/panorama si
`volumeAndPanApplied` es `true`; sumar el retorno de efectos una sola vez; arrancar todo en el cuadro 0.
**No verificado:** que FrostBitten (o Safari en iPhone) pueda decodificar estos archivos; ver las notas de iPhone.
