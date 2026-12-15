# Importador de referencia Cauce Bridge (nivel 1)

`tools/bridge/cauce_bridge_import.py` (Python estándar + numpy). Modelo para que otro programa (p. ej. FrostBitten) reconstruya una canción.

    python3 -I tools/bridge/cauce_bridge_import.py paquete.zip --out SALIDA/

Genera `session.json` (pistas, orden, tempo, compás, inicio 0), `reconstructed.wav` y `compare.json`. Códigos de salida: 0 equivalente, 1 no coincide, 2 paquete rechazado.

## Reglas (las 10 de la misión)
1. Lee el ZIP con límites (rutas, enlaces, entradas duplicadas/cifradas, tamaño total, tasa de compresión, memoria decodificada).
2. Valida manifiesto y SHA-256 (con el validador independiente).
3. Mezcla = stems con `role` `track` o `busReturn`, `inMix: true` y sin `excludeFromSum`.
4. Nombre y orden: `tracks[].order`; el orden de la lista `stems` no manda.
5. BPM y compás: `song.bpm`, `song.timeSignature`.
6. Todos los clips arrancan en `startFrame` + `offsetFrames` (0 en Bridge 1.0).
7. Las piezas de batería (`drumLane`) **no** se suman: ya están dentro de la pista de batería.
8. Volumen y panorama solo se aplican si `volumeAndPanApplied` es `false` (modo sin efectos). En modo con efectos ya están dentro del audio.
9. Los retornos (`busReturn`) se suman una sola vez.
10. Mezcla = suma × ganancia de master; se compara con `mix/…wav`.

Limitación: en modo sin efectos faltan efectos y retornos, así que la mezcla es **aproximada** y no se exige coincidencia.

## Pruebas negativas (`tools/bridge/test_import.py`, 18 casos)
Archivo corrupto, stem faltante, rutas `../`, absolutas y `C:/`, manifiesto que apunta fuera, ZIP truncado, no-ZIP, versión futura, paquete demasiado grande, memoria decodificada excesiva, bomba de compresión, stem desalineado, batería duplicada, fader/pan aplicado dos veces, retorno una sola vez, orden por manifiesto.
