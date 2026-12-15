# Cauce Bridge: protocolo de aceptación en tu computadora (Windows) y en el teléfono

Estado de cada línea: **IMPLEMENTADO**, **PROBADO AUTOMÁTICAMENTE**, **PROBADO EN PROGRAMA REAL**, **PENDIENTE**.
Hoy ninguna de las pruebas de abajo está en «PROBADO EN PROGRAMA REAL». Esta hoja es para que lo estén.
Duración: unos 45 minutos. Material: un paquete `.zip` de Cauce Bridge (el de ejemplo `cauce-bridge-lite-demo.zip`, o uno
exportado desde tu Samsung con «Paquete para DAW»), FL Studio, Ableton Live (la versión de prueba sirve), REAPER (la de
evaluación sirve) y Python 3 (opcional, para el validador).

## 0. Validar el paquete (5 min, Windows)

1. Instala Python 3 desde python.org. Copia la carpeta `tools/bridge` del repositorio.
2. `python cauce_bridge_validate.py cauce-bridge-lite-demo.zip` → **se espera** `VÁLIDO (0 errores, 0 avisos)`.
   Anota el resultado: ______

## 1. FL Studio (15 min)

| # | Qué hacer | Se espera | Resultado (OK / FALLO + qué viste) |
|---|---|---|---|
| 1.1 | Tempo del proyecto = `song.bpm`. Arrastrar todos los WAV de `stems/` al compás 1 del Playlist | Todos empiezan y terminan en el mismo compás | |
| 1.2 | Reproducir los stems y, aparte, `mix/` | En modo con efectos suenan igual (con los retornos incluidos) | |
| 1.3 | `File → Import → MIDI file` con `midi/*.mid` | Una pista por instrumento; el tempo no cambia | |
| 1.4 | Batería: abrir FPC (o un kit GM), cargar el canal de batería | Kick, snare, clap, hats suenan como lo que son. **Si no**: anota la nota de cada pad de FPC | |
| 1.5 | Editar una nota del MIDI y volver a reproducir | La nota editada suena | |

## 2. Ableton Live (10 min)

| # | Qué hacer | Se espera | Resultado |
|---|---|---|---|
| 2.1 | Tempo y compás = manifiesto. WAV de `stems/` en 1.1.1, Warp apagado | Alineados, misma duración | |
| 2.2 | Arrastrar el `.mid` | Pistas MIDI; el diálogo de tempo coincide con el manifiesto | |
| 2.3 | Batería en un Drum Rack | Cada nota GM cae en el pad de la pieza correcta (o anotar cuáles no) | |

## 3. REAPER (si está implementado `.rpp`, ver `BRIDGE_REAPER_DAWPROJECT.md`) (10 min)

| # | Qué hacer | Se espera | Resultado |
|---|---|---|---|
| 3.1 | Abrir el `.rpp` del paquete desde su carpeta | Pistas con nombres, tempo y WAV en su sitio, sin «archivos no encontrados» | |
| 3.2 | Mover la carpeta a otro lugar y abrir otra vez | Sigue abriendo (rutas relativas) | |

## 4. Teléfono (Samsung) (5 min)

Exportar «Paquete para DAW» desde la app (la exportación de la 0.6 funcionaba en tu prueba inicial). **Aviso:** la APK
con Cauce Bridge **no existe todavía**: esta misión solo cambió el motor y la herramienta de escritorio. La exportación
desde el móvil seguirá dando el manifiesto v1 y el MIDI antiguo hasta que se compile una APK nueva (pendiente, ver informe).

## Cómo reportar un fallo

Qué paso, qué esperabas, qué pasó, versión del programa y, si puedes, una captura. Con eso se convierte en una prueba
automática para que no vuelva a ocurrir.

## Antes de abrir cualquier DAW (2 minutos, sin instalar nada más que Python)
    python cauce_bridge_validate.py cauce-bridge-lite-demo.zip      -> VÁLIDO (0 errores, 0 avisos)
    python cauce_bridge_import.py   cauce-bridge-lite-demo.zip --out salida   -> MEZCLA RECONSTRUIDA: EQUIVALENTE
(`cauce_bridge_import.py` necesita `numpy`: `pip install numpy`.) El Lite pesa 45 MB y es el paquete recomendado para la primera prueba; el Full (144 MB) trae las piezas de batería por separado.

## Tabla de resultados (rellenar; hoy todo está PENDIENTE: ningún DAW real se ha usado)
| Programa | Qué abrir | Resultado esperado | Resultado real |
|---|---|---|---|
| FL Studio | stems WAV en Playlist desde el compás 1 + `midi/*.mid` | los 6 stems suenan alineados a 140 BPM; el MIDI abre | PENDIENTE |
| Ableton Live | stems + MIDI (Warp apagado) | alineados, tempo 140 | PENDIENTE |
| REAPER | `.rpp` de `cauce_bridge_convert.py --reaper` | pistas, tempo y MIDI en su sitio, sin rutas absolutas | PENDIENTE |
| Bitwig / Studio One / Cubase | `.dawproject` de `cauce_bridge_convert.py --dawproject` | pistas, clips y tempo | PENDIENTE |
| FrostBitten (navegador y iPhone) | Lite | importa 6 pistas desde 0 s; la mezcla equivale al `mix/` | PENDIENTE |

Nota sobre el entorno de desarrollo: no se instaló ningún DAW de evaluación (la red de este entorno solo permite hosts de desarrollo y no se aceptan licencias en nombre de nadie), así que no hay evidencia de apertura en programas reales.
