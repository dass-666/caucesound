# Cauce Bridge: REAPER (.rpp) y DAWproject — estado

Herramienta: `tools/bridge/cauce_bridge_convert.py` (solo Python estándar).

    python3 tools/bridge/cauce_bridge_convert.py paquete.zip --reaper SALIDA/
    python3 tools/bridge/cauce_bridge_convert.py paquete.zip --dawproject cancion.dawproject

Opciones: `--drum-lanes` (usar las piezas de batería como pistas), `--no-midi`.

## Estado (estricto)

| Elemento | IMPLEMENTADO | PROBADO AUTOMÁTICAMENTE | PROBADO EN PROGRAMA REAL |
|---|---|---|---|
| REAPER `.rpp` (pistas, WAV, MIDI embebido, tempo, compás, volumen, pan, rutas relativas) | Sí | Sí: se lee con la biblioteca `rpp` y se comprueba que no hay rutas absolutas | **NO** (pendiente abrir en REAPER) |
| DAWproject (Tempo, compás, pistas audio/notas, clips, notas, volumen, pan) | Sí | Sí: valida contra el `Project.xsd` oficial (bitwig/dawproject, MIT) con `xmllint` | **NO** (pendiente Bitwig, Studio One o Cubase) |

## Límites conocidos
- FL Studio y Ableton **no** abren DAWproject (verificado 2026-12-15). Para ellos: stems + MIDI (ver guías).
- En paquetes "wet" los efectos ya están dentro del audio; el convertidor deja Volume=1 y Pan=0.5 para no aplicarlos dos veces.
- No se exportan plugins ni instrumentos Cauce: solo audio y notas. Si falta el instrumento en destino, se usa el WAV.
- Suposición sin comprobar: numeración de canal MIDI de las notas en DAWproject (0-based). Verificar al abrir.
- El `.rpp` silencia la mezcla de referencia a propósito (evita duplicar el sonido).

## Aceptación real
Ver `docs/BRIDGE_ACCEPTANCE_WINDOWS.md`. Hasta que alguien lo abra en el programa, el estado es PENDIENTE.
