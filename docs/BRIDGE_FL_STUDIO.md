# Cauce Bridge → FL Studio: guía de importación

**Estado: SIN PROBAR en FL Studio.** Esta guía se escribió sin acceso a FL Studio. Lo que sí está comprobado son los
archivos (validador independiente, lector MIDI de terceros, prueba de suma). Los pasos de FL Studio son lo que se espera;
la hoja de aceptación `BRIDGE_ACCEPTANCE_WINDOWS.md` convierte cada «se espera» en un hecho o en un defecto.
FL Studio **no** abre `.dawproject` ni lee proyectos de otros programas: el camino es WAV + MIDI.

## Antes de empezar

1. Descomprime el ZIP en una carpeta propia (no lo abras dentro del ZIP).
2. Abre `manifest.json` y apunta `song.bpm` y `song.beatsPerBar` (por ejemplo 140 BPM, 4/4).
3. En FL Studio pon ese tempo en la barra superior **antes** de importar nada.

## Paso 1: los stems (audio)

1. Con el tempo ya puesto, abre el Navegador de FL (carpeta donde descomprimiste) y arrastra cada WAV de `stems/` al
   **Playlist**, soltándolo en la **primera pista, en el compás 1**. Todos empiezan en el mismo punto y duran lo mismo:
   no hace falta alinear a mano.
2. Para colocar varios de una vez: selecciona los WAV en el navegador, arrástralos al compás 1 (FL pone cada uno en una
   pista).
3. Comprobación: cada clip termina en el mismo compás; pon `mix/*_mezcla.wav` en una pista aparte, silenciada, como
   referencia. Con los stems del modo *con efectos* sonando juntos (sin la pista de mezcla) la mezcla debe sonar igual.
   Los archivos `retorno_*` son el reverb compartido: no los quites.
4. Si un clip suena a otro tono o velocidad: FL no debe estirar los clips (en las propiedades del clip, *Stretch*/
   *Time-stretch* en «Off»). El WAV está a `song.sampleRate` y dura `song.seconds`.

## Paso 2: el MIDI (notas editables)

1. `File → Import → MIDI file…` y elige `midi/*.mid`. **Se espera** una pista del Playlist/canal por cada pista MIDI.
2. Las pistas melódicas traen canales 1-9 y 11-16, sin Program Change (a propósito, ver la especificación §6.3): asigna
   tú un instrumento de FL (FLEX, Sytrus, FL Keys…). `gmProgramSuggestion` del manifiesto dice una categoría orientativa.
3. **Tempo.** Comprueba que el tempo del proyecto sigue siendo el del manifiesto después de importar. El MIDI lleva el
   tempo en su pista 0; si FL lo cambió, vuelve a poner el valor del manifiesto.

## Paso 3: la batería

La batería viene en el **canal 10 con notas General MIDI**: kick 36, snare 38, clap 39, closed hat 42, open hat 46, rim 37,
cowbell 56, tom 45 (los carriles sin equivalente en GM usan 82 en adelante; `manifest.json` → `midi.tracks[].drumMap`
dice qué es cada nota).

- **FPC** (el sampler de batería de FL): **no se prometió ni se comprobó** que su preset por defecto interprete General
  MIDI. Cada pad de FPC tiene su propia nota MIDI; abre FPC, mira la nota de cada pad y compárala con la tabla del
  manifiesto. Si no coinciden, reasigna las notas de los pads (clic derecho en el pad → propiedades) o mueve las notas en
  el Piano Roll.
- **Alternativa sin depender de FPC:** usa `stems/drums/` (opción «piezas de batería» al exportar): un WAV por pieza
  (kick, snare…) ya con su golpe renderizado; arrástralos como audio o cárgalos en canales *Sampler*.
- Lo que no puede hacer esta ruta: los sonidos de **Cauce Drums** no existen en FL. Las notas MIDI sonarán con el kit que
  tú pongas; solo el stem lleva el sonido original.

## Qué NO viaja

Instrumentos Cauce, efectos Cauce (van dentro de los stems), automatizaciones y cambios de tempo (no existen en el modelo).

## Si algo no cuadra

Corre `python3 tools/bridge/cauce_bridge_validate.py paquete.zip`. Si dice «VÁLIDO» y aun así FL se comporta distinto,
es un hallazgo de importación: anótalo en la hoja de aceptación (qué hiciste, qué viste, versión de FL).
