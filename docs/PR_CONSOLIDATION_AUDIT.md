# Auditoría de la cadena de 10 PR y propuesta de consolidación segura

Fecha: 2026-12-15. Solo lectura: no se fusionó, no se cerró ningún PR, no se borró ninguna rama. Datos sacados con
`git merge-base --is-ancestor`, `git diff --shortstat`, `git rev-list --count` y la API de GitHub (estado de los PR y de
la CI de cada cabeza de rama), sobre el repositorio `dass-666/caucesound` (público, sin licencia declarada, rama por
defecto `main` = `dbdd93b`, que solo contiene la fase 1).

## 1. Resultado en una frase

Los 10 PR forman **una sola línea de historia sin bifurcaciones reales ni commits duplicados**: la cabeza del PR #10
(`e56b1d2`, 0.10.1) contiene todas las demás cabezas, y `main` es su ancestro, así que `main` puede avanzar a
`e56b1d2` con un **fast-forward** (sin conflictos posibles). El riesgo no está en Git, está en que **nada de lo que va entre
la 0.6.0 y la 0.10.1 se ha probado nunca en un teléfono**.

## 2. Mapa de PR (hechos comprobados)

| PR | Rama (`claude/…`) | Base | Versión (versionCode) | Commits propios | Cambio propio | CI de su cabeza |
|---|---|---|---|---|---|---|
| #1 | project-thread-w0xy20 | `main` | 0.3.0-polish (3) | 28 | 74 archivos, +13 910 / −800 | success |
| #2 | project-thread-hxmmji | rama de #1 | 0.6.0-production (8) | 25 | 96 archivos, +15 471 / −303 | success |
| #3 | project-thread-03ida9 | **`main`** | 0.7.0-rack-mixer (9) | 5 propios (58 contra `main`) | 50 archivos, +6 752 / −151 | success |
| #4 | project-thread-nhte0l | rama de #3 | 0.8.0-studio-flow (10) | 5 | 42 archivos, +1 808 / −100 | success |
| #5 | project-thread-180ot7 | rama de #4 | 0.8.1-vocalshift-ui (11) | 1 | 10 archivos, +1 669 / −160 | success |
| #6 | project-thread-y494z5 | rama de #4 | 0.9.0-signature-sounds (12) | 3 | 52 archivos, +11 492 / −40 | success |
| #7 | project-thread-d4hr9u | rama de #4 | 0.9.1 (13) | 5 (un commit de fusión de #5 y #6) | 60 archivos desde #4 | success |
| #8 | project-thread-sol38i | rama de #7 | 0.9.2-hotfix (14) | 2 | 36 archivos, +2 034 / −144 | success |
| #9 | mission-010-sound-engine | rama de #8 | 0.10.0-sound-engine (15) | 7 | 53 archivos, +4 098 / −138 | success |
| #10 | project-thread-cc9x6c | rama de #9 | 0.10.1-audit (16) | 2 | 17 archivos, +518 / −12 | success |

Todos están abiertos; todos son borrador salvo #1 y #3. Total acumulado de `main` a #10: **201 archivos, +56 747 / −843 líneas**.
«CI success» = las comprobaciones `core` (Release + ASan/UBSan, suite completa) y `android` (compilar, pruebas JVM, lint)
terminaron en verde para el commit de cabeza, según la API de GitHub. La CI **no** instala la app ni suena nada.

## 3. Preguntas concretas

**¿Cuáles son dependencias de otros?** Todos, en cadena: cada rama contiene a la anterior (matriz de ancestros en el
anexo A). #2 contiene a #1; #3 **también** contiene a #1 y #2 (su base declarada es `main`, pero 53 de sus 58 commits son
los de #1 y #2); #4 contiene a #3; #7 contiene a #4, #5 y #6; #8 a #7; #9 a #8; #10 a #9.

**¿Cuáles son ramas alternativas?** #5 (rediseño de VocalShift) y #6 (Signature Sounds) son **hermanas**: parten del
mismo commit de #4 y se tocan en dos archivos (`build.gradle.kts` y `StudioScreen.kt`). Las reúne #7 con un commit de
fusión (`9561376`, padres `6dc59e2` y `7abe3dc`). Mientras no se fusione #7, #5 y #6 son alternativas entre sí; una vez en
`main` #7, son historia.

**¿Cuáles contienen cambios ya incorporados?** #1, #2, #4, #5, #6, #7, #8 y #9 quedan **completamente contenidos en #10**.
Fusionar #10 equivale a fusionar los diez. `git cherry` no encuentra parches duplicados con otro hash (no hubo
`cherry-pick` ni squash entre ramas): la duplicación sería solo de PR, no de commits.

**¿Cuáles podrían provocar duplicaciones?** (a) Fusionar #1 y luego #3 por separado en `main`: **no duplica**, porque son
los mismos commits, pero el historial de #1 aparecería «ya fusionado» en #3 y GitHub marcaría #1 como fusionado. (b) Fusionar
con *squash* cada PR contra su base apilada: **sí** duplicaría o reescribiría el historial (cada squash crea un commit
nuevo y la rama siguiente queda con padres que ya no coinciden). Por eso: **no hacer squash**. (c) Retargetear los PR
manualmente a `main` uno por uno: innecesario y arriesgado.

**¿Conflictos?** Ninguno hacia `main`: es un avance directo. Entre #5 y #6 hay dos archivos tocados por ambos; ya están
resueltos en el commit de fusión de #7 (CI en verde).

## 4. Riesgos reales (en orden de gravedad)

| Gravedad | Riesgo | Evidencia | Qué lo resuelve |
|---|---|---|---|
| **Alta** | Siete versiones (0.7 a 0.10.1) **nunca se probaron en un teléfono**. Lo último probado en el Samsung fue la 0.6.0 | Memoria del proyecto y `docs/STATUS.md` («Nada probado en teléfono») | Probar la APK de #10 (`docs/SAMSUNG_ACCEPTANCE_0.10.md`) **antes** de fusionar |
| Alta | La APK de producción firma con la **clave de depuración**; no hay clave de subida | `build.gradle.kts`: `release` → `signingConfig = debug`; `preview` usa una clave persistente de prueba (fuera de git) | Decisión tuya: clave de subida y Play App Signing, antes de publicar. No afecta a fusionar |
| Media | La APK exige los paquetes de sonidos externos (`CAUCE_PACKS`); sin ellos el build falla a propósito | `build.gradle.kts` (`failPacks`) | Documentar y guardar los paquetes preparados; no afecta a Git |
| Media | Formato de proyecto v2 → v3 (y v4 opcional con sampler). Los proyectos de la fase 1/0.3 deben seguir abriendo | `kProjectFormatVersion` 2 en #1/#2, 3 desde #3; `docs/FORMAT_V3.md`; pruebas del motor `v1_project_opens_unchanged_and_is_migrated_with_backup` y `channel_rack_v2_project_opens_unchanged_and_keeps_its_original` | Probar abrir un proyecto antiguo del Samsung con la APK de #10 |
| Media | Submódulos: `solo-ai-studio` y `vocalshift-ai-studio` apuntan a repos de `dass-666` (commits fijados); `signalsmith-*` a terceros | `.gitmodules`; la CI hace checkout recursivo y pasa | Mantener esos repos accesibles; si pasan a privados, la CI y los clones fallan |
| Media | El repositorio es **público** y no tiene `LICENSE`: código y sonidos quedan legibles sin permiso de uso declarado | API de GitHub: `private:false`, `license:null` | Decisión tuya (hacerlo privado o añadir licencia) |
| Baja | Cambio grande de una vez (201 archivos) | `git diff --shortstat` | Se mitiga con la prueba en teléfono y con etiquetas por versión (abajo) |
| Baja | La rama `main` queda con la fase 1 hasta fusionar: cualquiera que clone `main` hoy ve el producto de hace un mes | `main` = `dbdd93b` | La propia consolidación |

No se encontraron archivos de claves, `.jks`, `.keystore` ni secretos en el árbol de #10 (búsqueda por nombre; no se
buscó el contenido de todos los archivos).

## 5. Propuesta de consolidación segura

Objetivo: dejar `main` con el estado de la 0.10.1 **conservando cada commit original** (para saber cuándo se introdujo
cada cambio) y sin reescribir nada.

1. **Rama candidata** (hecha en esta misión, sin tocar las originales): `claude/integration-candidate` apunta al mismo
   commit que la cabeza de #10 (`e56b1d2`). Es lo que se fusionaría. No se creó ningún commit nuevo.
2. **Prueba en teléfono antes de fusionar** (tuya, ~30 min): instalar la APK 0.10.1
   (`/mnt/project-files/caucesound/caucesound-0.10.1-audit-preview.apk`) con `docs/SAMSUNG_ACCEPTANCE_0.10.md`; en
   especial abrir un proyecto creado con la 0.3.0/0.6.0 y reproducir (Play entre proyectos).
3. **Un solo PR nuevo** `claude/integration-candidate` → `main`, **fusión con commit de merge o avance rápido, nunca
   squash**. Con avance rápido, `main` queda apuntando a `e56b1d2` y GitHub marca como fusionados #1, #2, #4 a #10 y #3
   a la vez, sin duplicar nada.
4. **Etiquetas por versión** (reversibles y baratas) antes o después de fusionar, para encontrar cada versión sin leer
   el historial: `v0.3.0` = `ecdd51a`, `v0.6.0` = `3ea8f90`, `v0.7.0` = `9eb4ffe`, `v0.8.0` = `38441e0`, `v0.8.1` =
   `7abe3dc`, `v0.9.0` = `6dc59e2`, `v0.9.1` = `9561376`, `v0.9.2` = `248c6f4`, `v0.10.0` = `b7bd8d8`, `v0.10.1` = `e56b1d2`.
5. **Después, con tu permiso:** cerrar los PR que GitHub no marque como fusionados (con un comentario que enlace al PR de
   consolidación) y, solo si quieres, borrar las ramas antiguas. Hasta entonces, no se tocan.
6. **Cauce Bridge va aparte:** la rama `claude/cauce-bridge` parte de `e56b1d2` y se propone como PR siguiente (borrador),
   así que se puede fusionar **después** de la consolidación, o a la vez si ya la probaste.

Alternativa descartada: fusionar los PR uno por uno de abajo arriba. Son 10 operaciones, #1 y #3 apuntan los dos a
`main`, y cada paso reescribe la base del siguiente PR; el resultado final es idéntico a un avance rápido. Más pasos,
más posibilidades de error, el mismo estado final.

## 6. Qué falta verificar (no se hizo)

- Que la APK de #10 abra proyectos de la 0.3.0 sin pérdida (hay pruebas automáticas de migración en el motor, no una
  prueba en teléfono).
- Pruebas de regresión de la consolidación **en un teléfono**. Aquí solo se pueden ejecutar las del motor, la JVM y la CI.
- Que los repos de los submódulos sigan accesibles tras cualquier cambio de visibilidad.

## Anexo A: matriz de ancestros (1 = la fila está contenida en la columna)

| | #1 | #2 | #3 | #4 | #5 | #6 | #7 | #8 | #9 | #10 |
|---|---|---|---|---|---|---|---|---|---|---|
| #1 | – | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| #2 | 0 | – | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| #3 | 0 | 0 | – | 1 | 1 | 1 | 1 | 1 | 1 | 1 |
| #4 | 0 | 0 | 0 | – | 1 | 1 | 1 | 1 | 1 | 1 |
| #5 | 0 | 0 | 0 | 0 | – | 0 | 1 | 1 | 1 | 1 |
| #6 | 0 | 0 | 0 | 0 | 0 | – | 1 | 1 | 1 | 1 |
| #7 | 0 | 0 | 0 | 0 | 0 | 0 | – | 1 | 1 | 1 |
| #8 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | – | 1 | 1 |
| #9 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | – | 1 |

(El PR #10 de este cuadro es la rama `claude/project-thread-cc9x6c`; la rama de Cauce Bridge no figura porque es posterior.)
