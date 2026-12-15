#!/usr/bin/env python3
"""Lectura del MIDI de un paquete Cauce Bridge con un lector MIDI de terceros (mido), distinto del código de CAUCESOUND
y de cauce_bridge_validate.py. Comprueba además el mapa General MIDI con una tabla escrita aquí, independiente de la
del motor. Si mido no está instalado, sale con código 77 (omitida) y el script de la prueba lo cuenta como omitida.

Uso: python3 -I check_midi_external.py paquete.zip
"""
import io
import json
import sys
import zipfile

try:
    import mido
except ImportError:
    print("mido no está instalado: comprobación externa omitida")
    sys.exit(77)

# Tabla independiente nombre de pieza -> nota GM esperada, SOLO para equivalencias que el manifiesto declara «exact».
EXPECT = {"kick": 36, "kick 808": 36, "snare": 38, "clap": 39, "closed hat": 42, "open hat": 46, "rim": 37,
          "cowbell": 56, "tom": 45, "low tom": 45, "crash": 49, "ride": 51, "tambourine": 54, "cross-stick": 37,
          "timbal hi": 65, "timbal lo": 66}


def main(path):
    z = zipfile.ZipFile(path)
    m = json.loads(z.read("manifest.json"))
    mid = m["midi"]
    mf = mido.MidiFile(file=io.BytesIO(z.read(mid["file"])))
    errors = []
    if mf.type != 1:
        errors.append("tipo SMF %d" % mf.type)
    if mf.ticks_per_beat != mid["ticksPerQuarter"]:
        errors.append("ticks por negra %d" % mf.ticks_per_beat)
    meta = {x.type: x for x in mf.tracks[0] if x.is_meta}
    bpm = mido.tempo2bpm(meta["set_tempo"].tempo)
    if abs(bpm - m["song"]["bpm"]) > 0.05:
        errors.append("tempo %.3f" % bpm)
    ts = meta["time_signature"]
    if (ts.numerator, ts.denominator) != (m["song"]["beatsPerBar"], 4):
        errors.append("compás %d/%d" % (ts.numerator, ts.denominator))
    checked_notes = 0
    for t in mid["tracks"]:
        trk = mf.tracks[t["smfTrack"]]
        if trk.name != t["midiName"]:
            errors.append("nombre de pista %r != %r" % (trk.name, t["midiName"]))
        on, off, open_ = 0, 0, {}
        for msg in trk:
            if msg.type == "note_on" and msg.velocity > 0:
                on += 1
                if not 1 <= msg.velocity <= 127:
                    errors.append("velocity fuera de rango")
                open_.setdefault((msg.channel, msg.note), []).append(1)
            elif msg.type in ("note_off", "note_on"):
                off += 1
                if not open_.get((msg.channel, msg.note)):
                    errors.append("Note Off sin Note On en %s" % t["name"])
                else:
                    open_[(msg.channel, msg.note)].pop()
        if on != off or any(open_.values()):
            errors.append("%s: %d Note On y %d Note Off" % (t["name"], on, off))
        if on != t["notes"]:
            errors.append("%s: %d notas leídas, el manifiesto dice %d (notas perdidas)" % (t["name"], on, t["notes"]))
        checked_notes += on
        chans = {x.channel for x in trk if x.type == "note_on"}
        if t["drums"]:
            if chans != {9}:
                errors.append("%s: la batería debe estar en el canal 10, usa %s" % (t["name"], sorted(c + 1 for c in chans)))
            used = {x.note for x in trk if x.type == "note_on"}
            for lane in t["drumMap"]["lanes"]:
                if lane["match"] == "exact" and lane["name"].lower() in EXPECT and lane["midiNote"] != EXPECT[lane["name"].lower()]:
                    errors.append("%s/%s: nota %d, el estándar GM pide %d" % (t["name"], lane["name"], lane["midiNote"], EXPECT[lane["name"].lower()]))
            allowed = {l["midiNote"] for l in t["drumMap"]["lanes"]}
            if used - allowed:
                errors.append("%s: notas fuera del mapa: %s" % (t["name"], sorted(used - allowed)))
        elif 9 in chans:
            errors.append("%s: pista melódica en el canal 10" % t["name"])
    print("mido %s: %d pistas, %d notas, %.2f BPM, %d/%d" % (mido.__name__, len(mid["tracks"]), checked_notes, bpm, ts.numerator, ts.denominator))
    for e in errors:
        print("  ERROR", e)
    print("MIDI externo:", "OK" if not errors else "FALLO")
    return 0 if not errors else 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
