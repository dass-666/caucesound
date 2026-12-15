#!/usr/bin/env bash
# Prueba de punta a punta de Cauce Bridge, sin APK ni teléfono:
#   proyecto CAUCESOUND -> exportación Bridge (cauce daw) -> verificación de hashes (cauce verify)
#   -> validador independiente (Python, sin el motor) -> lector MIDI de terceros (mido) -> reconstrucción de la mezcla.
# Uso: check_pipeline.sh <ruta-a-cauce> [carpeta-de-trabajo]
# Salida: 0 todo bien; distinto de 0 si algo falla. Imprime «OMITIDA» (y sale 0) solo para la parte de mido si no está instalado.
set -u
CAUCE="${1:?falta la ruta al programa cauce}"
WORK="${2:-$(mktemp -d)}"
HERE="$(cd "$(dirname "$0")" && pwd)"
PY="${PYTHON:-python3}"
mkdir -p "$WORK"
fail=0
step() { echo; echo "== $*"; }

for templ in trap reggaeton hiphop; do
  step "plantilla $templ"
  "$CAUCE" new "$templ" "$WORK/$templ.caucesound" --solo >/dev/null || { echo "FALLO: cauce new $templ"; fail=1; continue; }
  for mode in wet dry; do
    flags="--bits 24 --drum-stems"; [ "$mode" = dry ] && flags="$flags --dry"
    "$CAUCE" daw "$WORK/$templ.caucesound" "$WORK/$templ-$mode.zip" $flags >/dev/null 2>&1 || { echo "FALLO: cauce daw $templ $mode"; fail=1; continue; }
    "$CAUCE" verify "$WORK/$templ-$mode.zip" | tail -1 || fail=1
    "$PY" -I "$HERE/cauce_bridge_validate.py" "$WORK/$templ-$mode.zip" --strict | tail -4 || { echo "FALLO: validador $templ $mode"; fail=1; }
    # Importador de referencia: reconstruye las pistas y la mezcla desde el paquete (sin efectos: solo aproximada).
    "$PY" -I "$HERE/cauce_bridge_import.py" "$WORK/$templ-$mode.zip" | tail -2 || { echo "FALLO: importador de referencia $templ $mode"; fail=1; }
    # Conversión a REAPER y DAWproject desde el paquete real, y comprobación contra el esquema oficial de DAWproject.
    "$PY" -I "$HERE/cauce_bridge_convert.py" "$WORK/$templ-$mode.zip" --reaper "$WORK/reaper-$templ-$mode" --dawproject "$WORK/$templ-$mode.dawproject" --drum-lanes | tail -2 || { echo "FALLO: conversión $templ $mode"; fail=1; }
    if command -v xmllint >/dev/null 2>&1; then
      rm -rf "$WORK/dp-$templ-$mode"; mkdir -p "$WORK/dp-$templ-$mode"
      "$PY" -I -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2], members=['project.xml','metadata.xml'])" "$WORK/$templ-$mode.dawproject" "$WORK/dp-$templ-$mode"
      xmllint --noout --schema "$HERE/third_party/dawproject/Project.xsd" "$WORK/dp-$templ-$mode/project.xml" || { echo "FALLO: project.xml no cumple Project.xsd"; fail=1; }
    else echo "OMITIDA: xmllint no disponible (esquema DAWproject sin comprobar)"; fi
    "$PY" -I "$HERE/check_midi_external.py" "$WORK/$templ-$mode.zip"; rc=$?
    if [ $rc -eq 77 ]; then echo "OMITIDA: lector externo no disponible"; elif [ $rc -ne 0 ]; then echo "FALLO: MIDI externo $templ $mode"; fail=1; fi
  done
done

step "el proyecto exportado no cambia: dos exportaciones seguidas dan los mismos stems"
"$CAUCE" daw "$WORK/trap.caucesound" "$WORK/again.zip" --bits 24 --drum-stems >/dev/null 2>&1
"$PY" -I - "$WORK/trap-wet.zip" "$WORK/again.zip" <<'PYEOF' || fail=1
import sys, zipfile, hashlib
a, b = (zipfile.ZipFile(p) for p in sys.argv[1:3])
bad = [n for n in a.namelist() if n.endswith(".wav") and hashlib.sha256(a.read(n)).digest() != hashlib.sha256(b.read(n)).digest()]
print("stems idénticos entre dos exportaciones" if not bad else "DIFIEREN: %s" % bad)
sys.exit(1 if bad else 0)
PYEOF

echo
[ $fail -eq 0 ] && echo "PIPELINE BRIDGE: OK" || echo "PIPELINE BRIDGE: FALLO"
exit $fail
