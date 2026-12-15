#!/usr/bin/env python3
"""Convierte un paquete Cauce Bridge (formatVersion 1 o 2) en un proyecto de REAPER (.rpp) o en un archivo DAWproject.

Solo biblioteca estándar. No usa el motor de CAUCESOUND: lee el ZIP, el manifiesto, los WAV y el MIDI del paquete con el
mismo código independiente que el validador. Antes de convertir valida el paquete y se niega si tiene errores.

    python3 cauce_bridge_convert.py paquete.zip --reaper  CARPETA            # CARPETA/<Cancion>.rpp + stems/ + midi/
    python3 cauce_bridge_convert.py paquete.zip --dawproject cancion.dawproject
    opciones: --drum-lanes  incluye también las piezas de batería como pistas silenciadas (stems/drums/)
              --no-midi     no escribe notas

Estado: IMPLEMENTADO y PROBADO AUTOMÁTICAMENTE (esquema oficial Project.xsd de DAWproject con xmllint; análisis del
.rpp con un lector de terceros). NO PROBADO en REAPER, Bitwig, Studio One ni Cubase. Ver docs/BRIDGE_REAPER_DAWPROJECT.md.
Rutas: siempre relativas al archivo de proyecto, nunca rutas absolutas del equipo.
"""
import io
import json
import os
import sys
import zipfile
from xml.sax.saxutils import quoteattr

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cauce_bridge_validate as V  # noqa: E402

GENERATOR = "CAUCESOUND Cauce Bridge converter"


def load(path):
    rep = V.validate(path, reconstruct=False)
    if not rep.ok:
        raise SystemExit("El paquete no es válido, no se convierte:\n" + "\n".join("  [%s] %s" % (e["code"], e["message"]) for e in rep.errors))
    zf = zipfile.ZipFile(path)
    return zf, json.loads(zf.read("manifest.json").decode("utf-8"))


def audio_items(m, drum_lanes):
    """Lista ordenada de (nombre, stem) que se convierten en pistas de audio, en el orden del proyecto original."""
    stems = [s for s in m["stems"] if s.get("role") in ("track", "busReturn")]
    order = [t["trackId"] for t in m.get("tracks", [])]
    stems.sort(key=lambda s: (s.get("role") == "busReturn", order.index(s["trackId"]) if s.get("trackId") in order else 0))
    out = [(s["name"] if s.get("role") == "track" else "Retorno " + s["name"], s) for s in stems]  # name es obligatorio (lo exige el validador)
    if drum_lanes:
        out += [(s["name"], s) for s in m["stems"] if s.get("role") == "drumLane"]
    return out


def midi_tracks(zf, m, no_midi):
    """[(nombre, canal_base0, es_bateria, [(tick, duracion, canal, nota, velocity)])] leído con el parser independiente."""
    mid = m.get("midi")
    if no_midi or not isinstance(mid, dict) or not mid.get("file"):
        return [], 960
    smf = V.parse_midi(zf.read(mid["file"]))
    out = []
    for t in mid["tracks"]:
        out.append((t["name"], t["drums"], smf["tracks"][t["smfTrack"]]["notes"]))
    return out, smf["division"]


def gain_pan(stem, m):
    """Volumen lineal y panorama (-1..1) que debe llevar el canal del otro programa: si el audio ya trae el fader y el
    panorama aplicados (modo con efectos), 0 dB y centro; si no (modo sin efectos), los valores originales."""
    if stem.get("volumeAndPanApplied"):
        return 1.0, 0.0
    vdb = float(stem.get("volumeDb", 0.0))
    return (0.0 if vdb <= -143 else 10 ** (vdb / 20.0)), max(-1.0, min(1.0, float(stem.get("pan", 0.0))))


def safe_extract(zf, names, dest):
    os.makedirs(dest, exist_ok=True)
    for n in names:
        if V.unsafe_path(n):
            raise SystemExit("ruta peligrosa: %r" % n)
        target = os.path.normpath(os.path.join(dest, *n.split("/")))
        if not target.startswith(os.path.abspath(dest) + os.sep) and os.path.abspath(target) != os.path.abspath(dest):
            raise SystemExit("ruta fuera de la carpeta de destino: %r" % n)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as f:
            f.write(zf.read(n))


def file_stem_name(name):
    out = "".join(c if c.isalnum() or c in "-_ ." else "_" for c in name).strip(" .")
    return out[:60] or "cancion"


# ------------------------------------------------------------------------------------------------- REAPER
def rpp_text(s):
    return '"' + s.replace('"', "'").replace("\r", " ").replace("\n", " ") + '"'


def midi_source_lines(notes, division):
    """Líneas «E delta estado d1 d2» (hexadecimal) de una fuente MIDI de REAPER, notas off antes que on en el mismo tick."""
    ev = []
    for tick, ln, ch, key, vel in notes:
        ev.append((tick, 1, 0x90 | ch, key, vel))
        ev.append((tick + ln, 0, 0x80 | ch, key, 0))
    ev.sort()
    lines, last = [], 0
    for tick, _, st, d1, d2 in ev:
        lines.append("E %d %02x %02x %02x" % (tick - last, st, d1, d2))
        last = tick
    return lines


def write_reaper(zf, m, folder, drum_lanes=False, no_midi=False):
    song = m["song"]
    secs = song["frames"] / float(song["sampleRate"])
    name = file_stem_name(song["name"])
    need = [s["file"] for _, s in audio_items(m, drum_lanes)]
    if isinstance(m.get("mix"), dict) and m["mix"].get("file"):
        need.append(m["mix"]["file"])
    mid_tracks, division = midi_tracks(zf, m, no_midi)
    if mid_tracks:
        need.append(m["midi"]["file"])
    safe_extract(zf, need, folder)

    L = ['<REAPER_PROJECT 0.1 "6.83/win64" 0', "  RIPPLE 0", "  GROUPOVERRIDE 0 0 0", "  AUTOXFADE 1",
         "  SAMPLERATE %d 0 0" % song["sampleRate"], "  TEMPO %s %d %d" % (repr(float(song["bpm"])), song["beatsPerBar"], 4),
         "  PLAYRATE 1 0 0.25 4", "  MASTERAUTOMODE 0", "  MASTER_VOLUME 1 0 -1 -1 1"]
    n = 0

    def track(title, source_block, vol=1.0, pan=0.0, mute=False, color=None):
        nonlocal n
        n += 1
        L.append("  <TRACK")
        L.append("    NAME %s" % rpp_text(title))
        L.append("    VOLPAN %s %s -1 -1 1" % (repr(round(vol, 9)), repr(round(pan, 9))))
        L.append("    MUTESOLO %d 0 0" % (1 if mute else 0))
        L.append("    NCHAN 2")
        L.append("    <ITEM")
        L.append("      POSITION 0")
        L.append("      LENGTH %s" % repr(round(secs, 9)))
        L.append("      LOOP 0")
        L.append("      NAME %s" % rpp_text(title))
        L.extend("      " + x for x in source_block)
        L.append("    >")
        L.append("  >")

    for title, s in audio_items(m, drum_lanes):
        vol, pan = gain_pan(s, m)
        track(title, ["<SOURCE WAVE", '  FILE %s' % rpp_text(s["file"]), ">"], vol, pan, mute=not s.get("inMix", True) or s.get("role") == "drumLane")
    mix = m.get("mix")
    if isinstance(mix, dict) and mix.get("file"):
        track("Mezcla de referencia (silenciada)", ["<SOURCE WAVE", '  FILE %s' % rpp_text(mix["file"]), ">"], mute=True)
    for title, drums, notes in mid_tracks:
        src = ["<SOURCE MIDI", "  HASDATA 1 %d QN" % division] + ["  " + x for x in midi_source_lines(notes, division)] + [">"]
        track(title + " (MIDI)" + (" - bateria canal 10" if drums else ""), src)
    L.append(">")
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, name + ".rpp")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    return path, n


# ------------------------------------------------------------------------------------------------- DAWproject
def write_dawproject(zf, m, out_path, drum_lanes=False, no_midi=False):
    song = m["song"]
    bpm, sr = float(song["bpm"]), song["sampleRate"]
    secs = song["frames"] / float(sr)
    beats_total = secs * bpm / 60.0
    mid_tracks, division = midi_tracks(zf, m, no_midi)
    a = quoteattr
    X = ['<?xml version="1.0" encoding="UTF-8"?>', '<Project version="1.0">',
         "  <Application name=%s version=%s/>" % (a("CAUCESOUND"), a(str(m.get("generatorVersion", "")) or "1"))]
    X.append('  <Transport><Tempo unit="bpm" value=%s/><TimeSignature numerator="%d" denominator="4"/></Transport>' % (a(repr(bpm)), song["beatsPerBar"]))
    X.append("  <Structure>")
    items = audio_items(m, drum_lanes)
    track_ids, audio_files = [], []
    for i, (title, s) in enumerate(items, 1):
        vol, pan = gain_pan(s, m)
        tid, cid = "t%d" % i, "c%d" % i
        track_ids.append(tid)
        audio_files.append(s["file"])
        mute = (not s.get("inMix", True)) or s.get("role") == "drumLane"
        X.append('    <Track contentType="audio" loaded="true" id="%s" name=%s%s>' % (tid, a(title), ' color=%s' % a(m["tracks"][0]["color"]) if False else ""))
        X.append('      <Channel audioChannels="2" destination="master" id="%s" role="regular" solo="false">' % cid)
        X.append('        <Mute value="%s"/><Pan unit="normalized" value="%s"/><Volume unit="linear" value="%s"/>' % ("true" if mute else "false", repr(round((pan + 1) / 2.0, 9)), repr(round(vol, 9))))
        X.append("      </Channel>")
        X.append("    </Track>")
    mid_ids = []
    for j, (title, drums, notes) in enumerate(mid_tracks, 1):
        tid = "n%d" % j
        mid_ids.append(tid)
        X.append('    <Track contentType="notes" loaded="true" id="%s" name=%s/>' % (tid, a(title + " (MIDI)")))
    X.append('    <Track contentType="audio" loaded="true" id="mastertrack" name="Master">')
    X.append('      <Channel audioChannels="2" id="master" role="master"><Volume unit="linear" value="1.0"/></Channel>')
    X.append("    </Track>")
    X.append("  </Structure>")
    X.append('  <Arrangement id="arr"><Lanes timeUnit="beats" id="lanes">')
    for i, (title, s) in enumerate(items, 1):
        X.append('    <Lanes track="t%d" id="l%d"><Clips id="k%d"><Clip time="0" duration=%s contentTimeUnit="seconds" name=%s>' % (i, i, i, a(repr(round(beats_total, 9))), a(title)))
        X.append('      <Audio timeUnit="seconds" id="a%d" sampleRate="%d" channels="2" duration=%s><File path=%s/></Audio>' % (i, sr, a(repr(round(secs, 9))), a("audio/" + os.path.basename(s["file"]))))
        X.append("    </Clip></Clips></Lanes>")
    for j, (title, drums, notes) in enumerate(mid_tracks, 1):
        X.append('    <Lanes track="n%d" id="nl%d"><Clips id="nk%d"><Clip time="0" duration=%s name=%s><Notes id="nn%d">' % (j, j, j, a(repr(round(beats_total, 9))), a(title), j))
        for tick, ln, ch, key, vel in notes:
            X.append('        <Note time=%s duration=%s channel="%d" key="%d" vel=%s/>' % (a(repr(tick / float(division))), a(repr(ln / float(division))), ch, key, a(repr(round(vel / 127.0, 6)))))
        X.append("      </Notes></Clip></Clips></Lanes>")
    X.append("  </Lanes></Arrangement>")
    X.append("</Project>")
    meta = '<?xml version="1.0" encoding="UTF-8"?>\n<MetaData><Title>%s</Title><Comment>%s</Comment></MetaData>\n' % (
        song["name"].replace("&", "&amp;").replace("<", "&lt;"), "Exportado desde un paquete Cauce Bridge (%s)." % GENERATOR)
    with zipfile.ZipFile(out_path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("metadata.xml", meta)
        z.writestr("project.xml", "\n".join(X) + "\n")
        for f in dict.fromkeys(audio_files):
            z.writestr(zipfile.ZipInfo("audio/" + os.path.basename(f)), zf.read(f), zipfile.ZIP_STORED)
    return out_path, len(items) + len(mid_tracks)


def main(argv):
    flags = [a for a in argv[1:] if a.startswith("--")]
    pos = [a for a in argv[1:] if not a.startswith("--")]
    def opt(name):
        if name in argv:
            i = argv.index(name)
            return argv[i + 1] if i + 1 < len(argv) else None
    if not pos or ("--reaper" not in flags and "--dawproject" not in flags):
        print(__doc__)
        return 2
    zf, m = load(pos[0])
    drum, nomidi = "--drum-lanes" in flags, "--no-midi" in flags
    if "--reaper" in flags:
        path, n = write_reaper(zf, m, opt("--reaper"), drum, nomidi)
        print("REAPER: %s (%d pistas)" % (path, n))
    if "--dawproject" in flags:
        path, n = write_dawproject(zf, m, opt("--dawproject"), drum, nomidi)
        print("DAWproject: %s (%d pistas)" % (path, n))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
