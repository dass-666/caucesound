# Cauce Bridge en un DAW web / Safari de iPhone — notas técnicas

Estado: **investigación + mediciones en Linux. NADA de esto se probó en Safari ni en un iPhone.** Lo no verificado se marca "NO VERIFICADO".

## 1. Memoria al decodificar (hecho: aritmética; el límite real de iPhone NO se conoce)
`decodeAudioData` entrega `AudioBuffer` de **Float32**: bytes = segundos × frecuencia × canales × 4.

| Caso | Por stem | Total |
|---|---|---|
| Lite: 33,4 s, 48 kHz, estéreo | 12,8 MB | 6 stems + mezcla = **85,5 MB** (73,3 MB sin la mezcla) |
| Canción de 3 min, 16 pistas | 69 MB | **≈ 1,1 GB** |
| Canción de 4 min, 16 pistas | 92 MB | **≈ 1,5 GB** |

Cada stem decodificado pesa lo mismo con WAV de 16, 24 o 32 bits: la profundidad solo cambia la descarga, no la memoria decodificada.
Hecho citado de WebKit: el error [227636](https://bugs.webkit.org/show_bug.cgi?id=227636) (abierto desde 2021) describe que decodificar muchos archivos en paralelo mata la pestaña en iOS; un ingeniero de WebKit vio un cierre por memoria con más de 1,5 GB y dijo que no hay API de JavaScript para conocer el límite. Otro caso: [un MP3 de 9 MB cargado como ArrayBuffer cerró Safari en iOS](https://forum.babylonjs.com/t/large-audio-arraybuffers-crashing-ios-safari/35576) en el dispositivo del autor, aunque en un iPhone 12 con iOS 16.1.1 sonó bien. **Conclusión: el límite depende del dispositivo; hay que medirlo.**

## 2. Recomendaciones para el importador web (propuestas, sin probar en iPhone)
1. **Decodificar de a un archivo** (espera a que termine antes del siguiente; el informe de WebKit sugiere que un pequeño retardo entre llamadas evitó el fallo) y no en paralelo.
2. **No decodificar `stems/drums/*` (role `drumLane`)** en la primera integración: ya están dentro de la pista de batería (8 archivos menos).
3. **Liberar el ArrayBuffer comprimido** en cuanto se decodifica; evitar copias (`slice`, `concat`); usar `AudioBuffer` directamente en `AudioBufferSourceNode`.
4. **Carga progresiva**: mostrar la lista de pistas (del manifiesto) y la mezcla de referencia primero; cargar los stems al pulsar "importar".
5. **Alternativa de menor memoria**: conservar el PCM en 16 bits (`Int16Array`, 2 bytes/muestra) y convertir a Float32 por bloques al reproducir. Cuesta complejidad: solo si la medición en iPhone lo exige.
6. **Hashes**: WebCrypto (`crypto.subtle.digest`) no calcula SHA-256 incremental; verificar archivo por archivo, no el ZIP entero en memoria.
7. **Poner un tope** (p. ej. rechazar paquetes con memoria decodificada estimada superior a un presupuesto) usando los campos del manifiesto `frames`, `sampleRate`, canales: se puede calcular antes de descargar. El importador de referencia lo hace (`--max-decoded-mb`).

## 3. WAV de 16, 24 y 32 bits
- Descarga: 24 bits pesa 1,5× el de 16; 32 bits, 2×. Lite usa **16 bits** para ser pequeño (la mezcla y los stems comparten profundidad).
- Memoria decodificada: igual para los tres (Float32).
- Que Safari decodifique WAV de 24 o 32 bits con `decodeAudioData`: **NO VERIFICADO**. Si falla, el importador debe ofrecer el paquete de 16 bits.

## 4. Audio comprimido para transferencia (medido aquí con ffmpeg sobre los 7 WAV de Lite)
| Formato | Tamaño total | Calidad | Notas |
|---|---|---|---|
| WAV 16 bits | 44,9 MB | referencia | |
| **FLAC** | **13,4 MB (30 %)** | **idéntico bit a bit** (comprobado en un stem: PCM igual) | Safari lo reproduce en `<audio>` desde iOS 11 ([caniuse](https://caniuse.com/flac)); en `decodeAudioData`: **NO VERIFICADO** |
| AAC 256 kb/s (m4a) | 7,5 MB (17 %) | con pérdida | el stem decodificado midió 1 602 560 cuadros frente a 1 601 794 (766 de más, ~16 ms): hay relleno del codificador; ¿lo compensa Safari? **NO VERIFICADO** → riesgo de desalinear stems |
| Opus (WebM/Ogg) | no medido | con pérdida | el soporte WebM-Opus de Safari ha sido inconsistente ([ej. 238546](https://bugs.webkit.org/show_bug.cgi?id=238546)); no recomendado como base |

Recomendación: **WAV sigue siendo el contrato**; si la descarga pesa demasiado, un perfil de transporte **FLAC** (sin pérdida, cuadros idénticos) es lo más seguro para la sincronía. Un formato con pérdida solo para escucha previa, nunca para mezclar sin compensar retardos. Propuesta de contrato futuro: campo opcional `alternates` por archivo con `codec`, `sha256` del archivo y `pcmSha256` del PCM decodificado. No implementado.

## 5. Sincronización
Todos los stems tienen los mismos `frames` y `offsetFrames: 0`; con WAV/FLAC (cuadros exactos) basta programar todos los `AudioBufferSourceNode` con el mismo `start(when)`. Si el `AudioContext` del navegador corre a otra frecuencia (iOS suele usar 44,1 o 48 kHz), `decodeAudioData` remuestrea: comparar duración con `song.frames/sampleRate` y avisar si difiere.

## 6. Qué probar en iPhone (pendiente)
1. Abrir Lite (45 MB) y cargar los 7 archivos secuencialmente: ¿sin cierre de pestaña? Anotar modelo e iOS.
2. Repetir con Full completo y con un paquete de ≥3 min.
3. ¿Decodifica WAV 24 bits? ¿FLAC con `decodeAudioData`?
4. Comparar la mezcla reconstruida contra `mix/*.wav` (ver `docs/BRIDGE_REFERENCE_IMPORTER.md`).
