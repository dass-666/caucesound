# Cauce Bridge Package 1.0: especificación

Estado: **implementado** en el exportador (`Session::exportDaw`, rama `claude/cauce-bridge`) y **probado automáticamente**
(pruebas de C++ `core/tests/TestBridge.cpp`, validador independiente `tools/bridge/`). **No probado todavía** en FL Studio,
Ableton, REAPER ni FrostBitten (ver `BRIDGE_ACCEPTANCE_WINDOWS.md`).

Cauce Bridge no es un formato nuevo: es el paquete para DAW de la 0.6 (`format: "cauce-daw"`) ampliado con campos que
**solo se añaden** (`formatVersion: 2`). Un lector hecho para la versión 1 sigue entendiendo `stems`, `mix`, `midi` y `project`.

## 1. Para qué sirve y para qué no

- Sirve para empezar una canción en CauceSound Mobile y seguirla en otro programa: audio por pista, notas editables y
  los datos para reconstruir las pistas, sin instalar CAUCESOUND.
- **No** es un proyecto de ningún DAW. No hay instrumentos ni efectos de CAUCESOUND dentro de otros programas: el audio
  ya los lleva renderizados y el MIDI lleva las notas.
- No hay automatizaciones, cambios de tempo ni compases distintos de x/4: el modelo de CAUCESOUND no los tiene todavía.

## 2. Estructura del ZIP

```
nombre-cauce-daw.zip
├── manifest.json                 obligatorio. Ver §3
├── README.txt                    informativo (pasos para humanos)
├── stems/
│   ├── 01_Drums.wav              un WAV por pista con contenido (role "track")
│   ├── 02_808.wav
│   ├── 06_retorno_Reverb.wav     retorno de un bus de efectos (role "busReturn"), solo en modo con efectos
│   └── drums/                    opcional (opción «piezas de batería»)
│       └── 01_Drums_Kick.wav     una pieza de batería sola (role "drumLane")
├── mix/Cancion_mezcla.wav        mezcla de referencia (role "mix")
├── midi/Cancion.mid              MIDI formato 1, todas las pistas de instrumento
└── project/Cancion.caucesound    proyecto original (ZIP con project.json y el audio que usa)
```

Cada parte se puede dejar fuera al exportar (`mix`, `stems`, `midi`, `project`, `drumStems`). Una parte ausente aparece
como `null` o lista vacía en el manifiesto; el lector debe tolerarlo. Los nombres de archivo son ASCII, sin espacios
ni separadores raros (`Melodía` → `Melodia`); el nombre real, con acentos, está en el manifiesto.

## 3. manifest.json

Codificación UTF-8. Un lector **debe ignorar los campos que no conozca**.

### 3.1 Campos de primer nivel

| Campo | Tipo | v1 | v2 | Contenido |
|---|---|---|---|---|
| `format` | texto | obligatorio | obligatorio | siempre `"cauce-daw"` |
| `formatVersion` | entero | 1 | 2 | `2` = Cauce Bridge 1.0. Un número mayor que el que conoces: no es compatible, avisa y no importes |
| `generator`, `generatorVersion` | texto | `generator` | ambos | quién lo creó (`CAUCESOUND`, `0.10.1+bridge.1`) |
| `createdUtc` | texto ISO 8601 | sí | sí | fecha de creación |
| `bridge` | objeto | – | sí | `name`, `version` ("1.0"), `spec`, `compatibility` |
| `mode` | `"wet"` \| `"dry"` | sí | sí | con efectos / sin efectos (§5) |
| `song` | objeto | sí | sí | §3.2 |
| `render` | objeto | – | sí | `effectsRendered`, `bitDepth`, `sampleRate`, `masterGainAppliedToMixOnly`, `clippedSamples`, `sumRule` |
| `alignment` | texto | sí | sí | frase para humanos |
| `stems` | lista | sí | sí | §3.3. Puede estar vacía |
| `mix` | objeto o `null` | sí | sí | como un stem, `role: "mix"`, más `masterDb` |
| `midi` | objeto o `null` | sí | sí | §3.4 |
| `project` | objeto o `null` | sí | sí | `file`, `sha256`, `bytes`, `formatVersion`, `audioFiles`, `missingAudio` |
| `tracks` | lista | – | **obligatorio** | pistas en el orden del proyecto (§3.5) |
| `skipped` | lista | sí | sí | pistas que no generaron archivo (`pista vacía`, `bus sin envíos`) |
| `notTranslated` | lista de textos | sí | sí | lo que no viaja (instrumentos, efectos, automatización) |

### 3.2 `song`

| Campo | Tipo | Obligatorio | Significado |
|---|---|---|---|
| `id`, `name` | texto | sí | identificador estable del proyecto y nombre visible |
| `bpm` | número | **sí** (20 a 400) | tempo único de la canción |
| `beatsPerBar`, `beatUnit` | entero | **sí** | compás = `beatsPerBar/beatUnit`; `beatUnit` es siempre 4 |
| `timeSignature` | `{numerator, denominator}` | v2 | lo mismo, listo para usar |
| `sampleRate` | entero | **sí** | Hz de **todos** los WAV |
| `frames` | entero | **sí** | duración de **cada** WAV en frames (muestras por canal) |
| `framesPerFile` | entero | v2 | igual que `frames` (explícito para lectores que solo miran este campo) |
| `startFrame`, `startSeconds` | número | v2 | siempre 0: todos los WAV empiezan en el compás 1 |
| `seconds` | número | sí | `frames / sampleRate` |
| `contentFrames` | entero | sí | dónde termina el último clip (el resto es la cola de reverbs/efectos) |
| `masterDb`, `masterAppliedToStems` | número, booleano | sí | el volumen de master **solo** está aplicado en `mix/`, nunca en los stems |
| `projectFormatVersion`, `createdAtMs`, `modifiedAtMs` | número | v2, opcional | datos del proyecto original |

### 3.3 Entradas de `stems` (y `mix`)

| Campo | Obligatorio | Significado |
|---|---|---|
| `file`, `sha256`, `bytes` | **sí** | ruta relativa, hash SHA-256 en hexadecimal minúscula y tamaño exacto |
| `role` | sí | `track` (una pista), `busReturn` (retorno de un bus de efectos), `drumLane` (una pieza de batería), `mix` |
| `name`, `trackId` | sí | nombre visible e id estable de la pista (para `drumLane`, `trackId` es la batería) |
| `channels`, `sampleRate`, `bitDepth`, `frames`, `offsetFrames` | sí | 2 canales; 16, 24 o 32 (float); `frames` = `song.frames`; `offsetFrames` = 0 |
| `inMix` | sí | el stem suena en la mezcla (respeta mute y solo) |
| `excludeFromSum` | v2, solo `drumLane` | `true`: no lo sumes (ya está dentro del stem de la batería) |
| `volumeAndPanApplied` | sí | `true`: el fader y el panorama de la pista están dentro del audio |
| `volumeDb`, `pan`, `muted`, `solo` | sí | valores originales de la pista |
| `insertsApplied`, `insertsNotApplied` | sí | tipos de efecto que están (o no) renderizados en el audio |
| `sends`, `fedBy` | sí / solo retornos | envíos de la pista a buses; qué pistas alimentan un retorno |
| `peakDb`, `clippedSamples` | sí | pico y muestras recortadas al escribir |
| `parentTrackId`, `lane`, `laneName`, `laneRole`, `internalNote`, `gmNote` | solo `drumLane` | a qué pieza corresponde |

### 3.4 `midi`

`file`, `sha256`, `bytes`, `format` (siempre 1), `ticksPerQuarter` (960), `notes` (total), `drumChannel` (10, en base 1),
`drumMapping` (`"gm"`), `programChangeWritten` (booleano) y `tracks[]`:

| Campo de `tracks[]` | Significado |
|---|---|
| `trackId`, `name`, `midiName` | id de la pista, nombre real (UTF-8) y nombre dentro del MIDI (ASCII) |
| `smfTrack` | número de pista dentro del archivo MIDI (la 0 es la de tempo y compás) |
| `channel` | canal MIDI **en base 1** (la batería es 10) |
| `notes`, `drums` | cantidad de notas; si es batería |
| batería: `drumMapping`, `drumBaseNote`, `laneNames`, `drumMap` | §6 |
| melódicas: `gmProgramWritten`, `gmProgramSuggestion` | §6.3 |

### 3.5 `tracks[]` (v2): reconstruir la sesión

Una entrada por pista del proyecto, **en el orden del proyecto**, con `order` 1..N sin saltos:

`trackId` (estable), `name`, `kind` (`audio` \| `synth` \| `drums` \| `bus`), `volumeDb`, `pan`, `muted`, `solo`, `color`
(`#RRGGBB`), `instrument` (`type`, `preset`; en batería también `kitId`, `kitName`, `kitSource`, `identityKnown`),
`inserts` (lista de `{id, type, bypass}`), `sends` (`{busId, level}`), `audioFiles` (`{file, role}` de cada stem de esa
pista), `midiTrack` (índice en el MIDI o `null`) y `hasContent`.

## 4. Tiempo, tempo y duración

- Unidad de tiempo del audio: **frames** a `song.sampleRate`. `song.frames` es igual para todos los WAV, sin excepción.
- Todos los WAV empiezan en el frame 0 = inicio del compás 1. Una pista que empieza a sonar más tarde lleva silencio
  delante. Colócalos todos en la posición 0 de la línea de tiempo del destino.
- Tempo único `song.bpm`, compás único `beatsPerBar/4`. El MIDI lleva ese mismo tempo y compás en su pista 0.
- El MIDI usa 960 ticks por negra. Con tempo `bpm`, el tick *t* cae en el frame `t · 60 · sampleRate / (bpm · 960)`.
- La duración incluye la cola de los efectos (reverbs) y se recorta donde todos los archivos bajan de −100 dB, más un
  cuarto de segundo, siempre en el mismo punto para todos.

## 5. Con efectos y sin efectos

| | `mode: "wet"` | `mode: "dry"` |
|---|---|---|
| Stems de pista | con efectos de la pista, **fader y panorama aplicados**, sin envíos | sin efectos, **0 dB y centrados** |
| Retornos de bus | un stem `busReturn` por bus con envíos (el efecto compartido sale una sola vez) | no hay |
| Cómo distinguirlo | `stems[].volumeAndPanApplied == true`, `insertsApplied` con tipos | `volumeAndPanApplied == false`, `insertsNotApplied` con tipos |
| Suma | los stems con `inMix` y sin `excludeFromSum`, sumados, son la mezcla **antes del volumen de master** | no hay prueba de suma: `mix/` lleva los niveles que los stems no llevan |
| Para qué | continuar con el sonido de CAUCESOUND | mezclar desde cero (el manifiesto dice qué volumen, panorama y efectos tenía cada pista) |

Límite de la regla de suma: el volumen de master solo multiplica (ganancia lineal), así que la suma de stems por el
master es la mezcla (diferencia medida: 4e-7 con WAV de 24 bits). Si en el futuro el master tuviera un procesador no
lineal (limitador), la suma dejaría de ser exacta y `render.sumRule` lo dirá.

**Piezas de batería (`drumLane`).** Se renderizan con el instrumento solo: sin efectos de pista, sin fader ni
panorama de la pista, sin canal propio de mezclador. Sus volúmenes y panoramas internos de carril sí van dentro. El
charles abierto conserva el corte que le hace el cerrado (comportamiento del instrumento). Medido: la suma de las piezas
de una batería es el stem limpio de la batería con una diferencia de 1e-7 (prueba `bridge_drum_stems_sum_to_the_dry_drum_track...`).
En modo `wet` **no** suman al stem de la batería si ésta tiene efectos de pista: por eso `excludeFromSum`.

## 6. MIDI

### 6.1 Archivo

Formato 1. Pista 0: nombre, compás y tempo. Después, una pista por instrumento con notas, con su nombre (ASCII).
Los patrones de batería repetidos y los redobles salen como notas expandidas, exactamente como suenan. Sin controladores
ni pitch bend. Instrumentos melódicos: un canal por pista (1-9, 11-16). **Batería: canal 10** (índice 9 en el cable).

### 6.2 Batería: de carril a nota General MIDI

Dentro de CAUCESOUND el carril *n* suena con la nota 36+*n*; eso es interno. Al exportar, la función de cada carril se
deduce de su **nombre** (no de su posición, porque cada kit pone cosas distintas en cada carril) y se lleva a la nota
de General MIDI nivel 1 de esa función:

| Función | Nota GM | Coincidencia |
|---|---|---|
| Kick / Kick 808 | 36 (Bass Drum 1) | exacta |
| Snare | 38 (Acoustic Snare) | exacta; «Snare + Rim», «Snare + Clap» y «Brush Snare»: aproximada |
| Clap | 39 (Hand Clap) | exacta |
| Rim / Cross-stick | 37 (Side Stick) | exacta |
| Closed Hat | 42 (Closed Hi-Hat) | exacta |
| Open Hat | 46 (Open Hi-Hat) | exacta |
| Cowbell | 56 | exacta |
| Tom / Low Tom | 45 (Low Tom) | exacta |
| Crash 49, Ride 51, Tambourine 54, Timbal Hi 65, Timbal Lo 66 | | exacta |
| Open Ride 59, Shaker 70 (Maracas), Conga 63, Timbal 65, Güira 69 (Cabasa), Snap 39 | | aproximada |
| Perc, Brush y cualquier nombre desconocido | **82, 83…** | `unmapped` |

Reglas: dos carriles nunca comparten nota (el que llega segundo, si su nota está tomada, usa su alternativa o pasa a
`unmapped`). Un carril sin equivalente usa notas **82 en adelante**, que General MIDI no define, para que no suene como
otra pieza por casualidad. Si el kit no se conoce (instrumento personalizado, paquete no instalado), los carriles se
llaman «Carril 1…8» con `nameSource: "fallback"`, `namesKnown: false`, y **no** se les inventa equivalencia GM.
Los números de nota GM se comprobaron contra una fuente pública (Wikipedia, «General MIDI»); algunos nombres varían
entre fuentes (36 se llama «Bass Drum 1» en el estándar de MMA y «Electric Bass Drum» en la Wikipedia). El estándar
primario de MMA no se consultó.

En el manifiesto, `midi.tracks[].drumMap.lanes[]` trae por carril: `lane`, `name`, `nameSource` (`kit` \| `pack` \|
`fallback`), `role`, `internalNote`, `gmNote`, `gmName`, `match` (`exact` \| `approximate` \| `unmapped`) y `midiNote`
(la nota que **realmente** está en el archivo). `laneNames` siempre tiene 8 nombres no vacíos.

### 6.3 Program Change

Por defecto **no se escribe**. Cauce Synth no existe fuera de CAUCESOUND y un Program Change puede cambiar de preset
dentro de un plugin; inventar «piano» o «bajo» sugeriría un sonido que el destino no tiene. El manifiesto trae
`gmProgramSuggestion` (`program` 0-127, `basis` = categoría del preset: bajo 38, lead 80, teclas 4, pad 89) como pista
para elegir instrumento. Con la opción `programChange` se escribe en el MIDI (útil solo para oír el MIDI en un
reproductor GM). Bateria: nunca lleva Program Change.

## 7. Efectos y plugins ausentes

Los efectos y los instrumentos de CAUCESOUND no se convierten en plugins. Si el destino no tiene un equivalente:
(1) usa los stems tal como vienen (los efectos ya están dentro, en modo `wet`), (2) ignora `inserts` y `instrument`, que
son informativos, y (3) no intentes recrear el sonido a partir de `preset`. Para cambiar el sonido de una pista, usa el
MIDI con un instrumento del destino o el stem `dry`.

## 8. Integridad y seguridad

- Cada archivo listado lleva `sha256` y `bytes`: compruébalos antes de usar nada.
- Rutas: relativas, con `/`, sin `..`, sin letra de unidad, sin barra invertida, sin segmentos vacíos. Un paquete con una
  ruta peligrosa se rechaza entero (protección contra «zip slip»).
- El ZIP usa método *stored* (sin compresión) con CRC; los lectores ZIP normales sirven.
- Un archivo del ZIP que el manifiesto no lista es un aviso, no un error.

## 9. Validación

`tools/bridge/cauce_bridge_validate.py paquete.zip` (Python 3.8+, solo biblioteca estándar; numpy opcional). Códigos:

| Código | Qué detecta |
|---|---|
| `E-ZIP`, `E-CRC`, `E-DUP`, `E-ZIP-BIG`, `E-ZIP-ENC`, `E-SYMLINK` | ZIP incompleto, dañado, entradas repetidas, enormes, cifradas o enlaces |
| `E-PATH` | ruta peligrosa en el ZIP, en el manifiesto o dentro del proyecto empaquetado |
| `E-MANIFEST`, `E-FORMAT`, `E-VERSION` | manifiesto ausente, JSON inválido, campos obligatorios o de tipo erróneo, versión no compatible |
| `E-MISSING`, `E-HASH`, `E-SIZE` | archivo faltante, SHA-256 o tamaño distintos |
| `E-WAV`, `E-RATE`, `E-ALIGN` | WAV mal formado, frecuencia distinta, stems desalineados o de distinta duración |
| `E-MIDI`, `E-TEMPO`, `E-GM`, `E-LANES` | MIDI mal formado, tempo o compás distintos del manifiesto, batería fuera del canal 10 o con notas fuera del mapa, `laneNames` vacío |
| `E-SUM` | en modo `wet`, la suma de los stems no reproduce la mezcla |
| `E-PROJECT` | el proyecto original no se puede abrir |
| `W-EXTRA`, `W-CHANNELS`, `W-SUM` | avisos |

Evidencia: `tools/bridge/test_validator.py` (19 pruebas con paquetes fabricados y rotos a propósito) y
`tools/bridge/check_pipeline.sh` (proyecto → exportación → validador → lector MIDI de terceros `mido` → suma de stems).

## 10. Compatibilidad entre versiones

- `formatVersion` sube **solo** cuando cambia el significado de un campo existente o se quita uno. Añadir campos no
  cambia el número: un lector debe ignorar lo que no conoce.
- v1 → v2 solo añade: `bridge`, `generatorVersion`, `render`, `tracks`, `song.timeSignature/startFrame/startSeconds/framesPerFile/...`,
  `stems[].role = "drumLane"`, `midi.drumChannel/drumMapping/programChangeWritten`, `midi.tracks[].drumMap/gmProgram*`.
  Cambió una cosa observable: **las notas de la batería del MIDI ya no son 36+carril, son General MIDI**. Un lector v1
  que dependiera del orden de carriles debe leer `drumMap`.
- Un lector v2 debe aceptar paquetes v1 (sin `tracks`: usa `stems` y `midi.tracks`). El validador acepta ambas.
- Proyectos: el `.caucesound` de `project/` mantiene su propio `formatVersion` (3 o 4); Cauce Bridge no lo cambia.

## 11. Limitaciones conocidas

- Un solo tempo, un solo compás, sin automatización (el modelo de CAUCESOUND no los tiene).
- Los 8 carriles de batería son un límite del instrumento.
- Stems estéreo siempre (2 canales).
- Piezas de batería: sin efectos de pista; si la pista usa «canal propio» (Channel Rack), ese canal además sale como `busReturn`.
- Verificado solo con archivos propios. **Sin probar en FL Studio, Ableton, REAPER, FrostBitten, Windows ni Safari.**
