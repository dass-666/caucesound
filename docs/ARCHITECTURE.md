# Arquitectura de CAUCESOUND

Fecha: 2026-11-12 · Fase 1 (prototipo Android).

Leyenda usada en todo el repositorio:
- **Implementado**: el código existe y compila.
- **Probado automáticamente**: hay una prueba reproducible que pasa (en este entorno: Linux x86-64 y ARM64 emulado con QEMU).
- **Validado físicamente**: comprobado en un teléfono real. **En esta fase no hay nada validado físicamente**, porque
  este entorno no tiene ningún dispositivo Android ni emulador (no hay KVM).

## 1. Comparación de alternativas

Criterios: rendimiento de audio en tiempo real, complejidad, licencias comerciales, portabilidad Android/iOS y
facilidad para integrar los plugins propios (cuyos núcleos ya son C++17 sin JUCE, ver [PLUGINS.md](PLUGINS.md)).

| Opción | Audio en tiempo real | UI táctil | Licencia / coste | Portabilidad | Integrar plugins propios | Valoración |
|---|---|---|---|---|---|---|
| **A. JUCE completo** (motor + UI JUCE en ambas plataformas) | Bueno (usa Oboe en Android y Core Audio en iOS) | Débil: JUCE dibuja sus propios controles; accesibilidad, teclado, texto, gestos y aspecto nativo requieren mucho trabajo extra | AGPLv3 o EULA comercial. Según la verificación registrada en `vocalshift-ai-studio/docs/TECH_EVALUATION.md` (05-11-2026, **no re-verificada hoy**): Starter gratis hasta 20 000 USD de ingresos anuales, Indie hasta 300 000 USD (40 USD/mes u 800 USD perpetuo), Pro sin límite | Muy alta (un solo código) | Directa | Viable, pero condiciona el producto a una UI poco nativa y a una licencia que crece con los ingresos |
| **B. Núcleo C++ propio + E/S nativa (Oboe / Core Audio) + UI nativa** (Compose en Android, SwiftUI o Compose Multiplatform en iOS) | Máximo control; lo que usan las apps de referencia del sector | Excelente: componentes nativos, accesibilidad, rendimiento de la UI | Oboe: Apache 2.0. Núcleo propio. Sin regalías | Núcleo 100 % compartido; UI se escribe por plataforma (o se comparte con Compose Multiplatform) | Directa: los núcleos de los plugins son C++17 puro | **Recomendada** |
| **C. JUCE solo como biblioteca DSP/formatos dentro de B** | Igual que B | Igual que B | Arrastra la licencia de JUCE aunque se use poco | Alta | Directa | Posible más adelante si se necesita algo concreto de JUCE (p. ej. hospedar AUv3 con su wrapper); hoy no aporta lo suficiente |
| **D. Flutter / React Native + motor C++ por FFI** | El audio sigue en C++; bien | Buena y compartida | BSD / MIT | Alta | Directa por FFI | Añade un tercer lenguaje y un puente más; las vistas de timeline/piano roll de alto rendimiento acaban siendo canvas a medida igualmente |
| **E. Kotlin/Swift puro (sin C++)** | Insuficiente: recolector de basura y JNI en el camino crítico; no hay cómo compartir el motor | Excelente | — | Nula para el motor | Habría que reescribir los plugins | Descartada |

### Decisión

**Opción B.** Motivos:
1. **Los plugins ya están preparados para ella.** VocalShift y Solo AI tienen núcleos C++17 sin JUCE (`vs_core`,
   `solo_core`); compilé ambos para ARM64 sin cambios (ver PLUGINS.md). JUCE solo está en sus capas de plugin VST3.
2. **Licencia**: sin dependencia de una licencia comercial que escala con los ingresos. Todo lo incorporado es
   Apache 2.0 / MIT (ver [LICENSES.md](LICENSES.md)).
3. **Calidad de UI**: un DAW móvil compite por la experiencia táctil; Compose y SwiftUI dan eso sin pelear con el framework.
4. **Riesgo contenido**: el contrato entre UI y motor es un único API de comandos JSON (`core/include/cs/Api.h`)
   más tres lecturas directas de alta frecuencia. La UI de iOS consumirá exactamente el mismo contrato.

Inconveniente aceptado: la UI se escribe dos veces (Compose y SwiftUI) salvo que adoptemos Compose Multiplatform en
iOS. **Decisión pendiente para la fase iOS** (ver [IOS.md](IOS.md)); no afecta al motor.

## 2. Estructura

```
core/                      C++17 puro, sin dependencias de plataforma (compartido Android / iOS / escritorio)
  include/cs/Engine.h      motor en tiempo real (hilo de audio)
  include/cs/Session.h     proyecto abierto: edición, deshacer, grabación, guardado, exportación (hilo de control)
  include/cs/Project.h     modelo de proyecto + JSON versionado + guardado atómico
  include/cs/Processor.h   interfaz modular de efectos e instrumentos (plugins internos)
  include/cs/Api.h         API de comandos JSON para las interfaces
  include/cs/Wav.h         lectura/escritura WAV, escritura incremental y reparación
  include/cs/Resampler.h   conversión de frecuencia (importación)
  tests/                   28 pruebas + bench
android/                   app Android (Kotlin + Compose) y puente nativo (JNI + Oboe)
  app/src/main/cpp/        AudioIO (Oboe dúplex), JniBridge
third_party/nlohmann/      JSON (MIT, un solo archivo)
docs/
```

## 3. Hilos y reglas de tiempo real

```
 UI (Compose)  ──comandos JSON──►  hilo de control  ──publish(RenderGraph)──►  [atómico]  ──►  hilo de audio (Oboe)
      ▲                              Session                                                    Engine::process
      │                                 │  atómicos: volumen, pan, mute, solo, transporte ────────────►│
      └── posición / medidores ◄────────┼──────────────────────── atómicos ◄────────────────────────────┘
                                        │                                   cola SPSC (entrada de micrófono)
                                   hilo de disco (Recorder) ◄───────────────────────────────────────────┘
```

- El hilo de audio **no reserva memoria, no bloquea, no toca disco ni red**. Comprobado: la prueba
  `engine_process_does_not_allocate` sustituye `operator new` y cuenta 0 reservas en 2000 bloques con 16 pistas,
  metrónomo, grabación y monitorización.
- El estado estructural (pistas, clips, inserciones) se publica como un `RenderGraph` inmutable mediante un
  intercambio atómico. El grafo anterior nunca se libera en el hilo de audio: va a una cola de basura que vacía el
  hilo de control (`engine_graph_swap_stress_is_safe`: 3000 publicaciones con el audio en marcha, sin fugas; TSan limpio).
- Parámetros continuos por atómicos con rampa de 10 ms (sin clics; `engine_mute_solo_and_balance_pan`).
- La grabación pasa por una cola SPSC sin bloqueo hacia un hilo de disco que escribe un WAV float32 incremental y
  actualiza el encabezado cada segundo, más un archivo auxiliar `.rec.json` con la posición. Tras un cierre
  inesperado, abrir el proyecto recupera la toma (`recording_is_recovered_after_unexpected_close`).
- IA y procesamiento offline: irán en hilos de trabajo propios y entregarán resultados (audio o MIDI) como nuevas
  fuentes/clips por la misma vía que una importación. Nunca en el callback.

## 4. Decisiones de la fase 1 (reversibles)

| Decisión | Motivo | Coste / cuándo revisar |
|---|---|---|
| Frecuencia de proyecto fija 48 kHz; Oboe convierte si el hardware difiere | Es la frecuencia nativa habitual en Android; simplifica todo el motor | Si un dispositivo no es 48 kHz, Oboe añade algo de latencia. Medir en el Samsung |
| Audio de las fuentes en memoria (float) | Simple y sin E/S en el callback | ~11,5 MB por minuto mono, 23 MB estéreo. **Limita la duración total del proyecto**. Fase 2: lectura en streaming desde disco con hilo de precarga |
| Fuentes guardadas como WAV float32 dentro del proyecto | Sin pérdidas, sin licencias de códecs | Ocupa más que FLAC. Revisar si el espacio molesta |
| Ley de pan de balance (centro = 0 dB) | Predecible y sin pérdida de nivel en estéreo | Añadir ley de potencia constante como opción |
| Fundidos lineales | Exactos y comprobables | Añadir curvas (igual potencia, exponencial) |
| Mezcla (volumen, pan, mute, solo) fuera de deshacer | Evita llenar el historial al mover deslizadores | Preguntar preferencia de producto |
| Una sola pista armada; grabación mono | Alcance de la fase 1 | Multi-entrada con interfaces USB en fase 2 |
| Sin servicio en primer plano: salir de la app detiene y guarda la grabación | Evita grabaciones perdidas si el sistema mata el proceso | Fase 2: servicio `microphone` para grabar con la pantalla apagada |
| Compensación de latencia de grabación manual (ms) | No hay medición física disponible | Fase 2: calibración automática por bucle (altavoz→micrófono o cable de loopback) |

## 5. Interfaz modular de plugins

`cs::AudioProcessor` (efectos) y `cs::Instrument` (instrumentos MIDI) en `core/include/cs/Processor.h`. Las pistas
tienen una cadena de inserciones persistente en el proyecto (`inserts`: tipo + estado JSON). Procesadores integrados:
`cs.gain` (valida la cadena, prueba `processor_gain_insert_in_chain`) y `cs.eq3`, el ecualizador de tres bandas
(sección 5.1). Cómo encajan los plugins propios:
ver [PLUGINS.md](PLUGINS.md). Pendiente: compensación de latencia de inserciones (necesaria para VocalShift, 150 ms).

Comandos de la API para efectos: `addInsert {trackId, type}` (entra en deshacer), `removeInsert {insertId}` (entra en
deshacer), `setInsertParam {insertId, param, value}` (al instante, como la mezcla: no entra en deshacer, sí se guarda)
y `processorTypes`. El estado (`state`) de cada inserción viaja en `project.tracks[].inserts[].state`.

### 5.1 Ecualizador de tres bandas (`cs.eq3`)

`core/src/Eq3.cpp`. Tres biquads de campana en cascada (grave → medio → agudo), forma directa II transpuesta en
`double`, un estado por canal.

| Banda | Frecuencias (Hz) | Ganancia |
|-------|------------------|----------|
| Grave (`lowFreq`, `lowGain`) | 50, 100, 200, 300, 400 | -12 a +12 dB, pasos de 2 dB |
| Medio (`midFreq`, `midGain`) | 400, 800, 1500, 3000, 5000 | ídem |
| Agudo (`highFreq`, `highGain`) | 5000, 7000, 10000, 12500, 15000 | ídem |

Más `bypass` (0/1). Cualquier valor se ajusta al paso permitido más cercano (frecuencia: el más cercano en octavas).

- **Q proporcional:** ancho = 8 / (|g| + 2) octavas entre los puntos de media ganancia (2 oct a ±2 dB, 0,57 oct a
  ±12 dB), con compensación de la deformación de la transformada bilineal. El corte es la inversa exacta del realce.
- **Origen:** es la versión en tiempo real de una referencia en Python aprobada; los coeficientes coinciden con
  ella a 48 kHz (diferencia < 1e-14, prueba `eq3_coefficients_match_python_reference`). Aquí funciona a cualquier
  frecuencia de muestreo.
- **Sin clics:** cada cambio de ajuste (o el bypass) hace una rampa de 20 ms en dB y en octavas; los coeficientes se
  recalculan cada 16 muestras durante la rampa. La prueba `eq3_parameter_jumps_are_click_free` mide la segunda
  diferencia de la salida y comprueba que también detectaría el clic de un cambio de golpe.
- **0 dB = identidad exacta:** con A = 1 numerador y denominador coinciden; en reposo la banda se salta. Con todo a
  0 dB o en bypass la salida es la entrada bit a bit.
- **Tiempo real:** `process()` no reserva memoria ni bloquea (prueba con el contador de reservas); los ajustes llegan
  por atómicos. Una entrada NaN/inf no deja el filtro inservible.
- **Interfaz Android:** botón «EQ» en la cabecera de cada pista (resaltado si está activo) → diálogo con las tres
  bandas (frecuencia por botones, ganancia con deslizador por pasos), interruptor de activo/bypass, «Plano» y «Quitar».


### 5.2 Ecualizador de consola de cuatro bandas (`cs.eq4`, motor de Ice EQ)
- 12 parámetros: `lowFreq lowGain lowShape lmFreq lmGain hmFreq hmGain highFreq highGain highShape output bypass`.
- Cada banda tiene 7 frecuencias fijas:
  - grave: 30–400 Hz;
  - medio grave: 75 Hz–1 kHz;
  - medio agudo: 800 Hz–12,5 kHz;
  - agudo: 2,5–20 kHz.
- Ganancias de ±12 dB en pasos de 2 dB. Salida de ±12 dB en pasos de 0,5 dB.
- La campana es la misma que en `cs.eq3` (Q proporcional). El grave y el agudo pueden ser campana o estante (estante
  bilineal de pendiente S = 1: ganancia completa en el extremo y la mitad en la esquina).
- Los cambios se suavizan igual que en `cs.eq3`. Al cambiar de forma, la banda pasa por 0 dB, donde las dos formas
  son la identidad, así que no suena un clic (prueba `eq4_shape_switch_and_output_changes_are_click_free`).
- Con 0 dB en todo, la salida es exactamente la entrada.
- Pruebas: `core/tests/TestEq4.cpp`. La app de Android sigue usando `cs.eq3`. FrostBitten Studio usa `cs.eq4` como Ice EQ.