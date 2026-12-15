# Cauce Bridge: informe de tamaños y recursos (paquetes de demostración)

Mismo proyecto (plantilla Trap, 33,4 s, 140 BPM, 4/4, 48 kHz estéreo). Medido el 2026-12-15 con el motor de escritorio.

| | **Lite** | **Full** |
|---|---|---|
| Archivo | `cauce-bridge-lite-demo.zip` | `cauce-bridge-full-demo.zip` |
| Tamaño del ZIP | 44,9 MB | 144,3 MB |
| WAV | 16 bits | 24 bits |
| Archivos | 11 | 19 |
| Stems de pista y retorno (6) | 36,7 MB | 55,0 MB |
| Piezas de batería (8) | no incluidas | 73,3 MB |
| Mezcla de referencia | 6,1 MB | 9,2 MB |
| MIDI + proyecto original + manifiesto | ~0,2 MB | ~0,2 MB |
| Memoria si se decodifican solo las 6 pistas (Float32) | 73,3 MB | 73,3 MB |
| Memoria si se decodifica todo, mezcla incluida | 85,5 MB | 183,3 MB |
| SHA-256 del ZIP | `90d1d637…521857e` | `e709538b…918723` |

(Los SHA-256 completos están en `SHA256SUMS.txt` junto a los archivos.)

Comparación de transporte del Lite (medida): WAV 44,9 MB; FLAC 13,4 MB (idéntico bit a bit); AAC 256 kb/s 7,5 MB (con pérdida). Ver `BRIDGE_WEB_IPHONE_NOTES.md`.

Reconstrucción con el importador de referencia: ver `BRIDGE_REFERENCE_IMPORTER.md`. Tiempo en este contenedor: ~0,6 s para el Lite.
