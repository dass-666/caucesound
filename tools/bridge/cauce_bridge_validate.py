#!/usr/bin/env python3
"""Validador independiente de paquetes Cauce Bridge (formato «cauce-daw» formatVersion 1 y 2).

No usa el motor de CAUCESOUND ni ninguna de sus bibliotecas: solo la biblioteca estándar de Python 3.8+
(numpy es opcional y solo acelera la prueba de suma). Lee el ZIP, el manifiesto, los WAV y el MIDI con su propio
código, así que puede detectar errores que el exportador no vería.

Uso:
    python3 cauce_bridge_validate.py paquete.zip [--json] [--no-reconstruct] [--strict]

Salida: 0 = válido (puede haber avisos), 1 = avisos con --strict, 2 = hay errores.
Qué comprueba: ver docs/CAUCE_BRIDGE_SPEC.md §9 (lista de comprobaciones y su código, p. ej. E-HASH, W-EXTRA).
"""
import hashlib
import io
import json
import os
import struct
import sys
import zipfile

SUPPORTED_FORMAT = "cauce-daw"
SUPPORTED_VERSIONS = (1, 2)
MAX_MANIFEST_BYTES = 8 * 1024 * 1024
MAX_ENTRY_BYTES = 2 * 1024 ** 3
MAX_ENTRIES = 5000
GM_MIN, GM_MAX = 35, 81
FIRST_UNMAPPED = 82


class Report:
    def __init__(self):
        self.errors, self.warnings, self.info = [], [], []

    def error(self, code, msg):
        self.errors.append({"code": code, "message": msg})

    def warn(self, code, msg):
        self.warnings.append({"code": code, "message": msg})

    def note(self, msg):
        self.info.append(msg)

    @property
    def ok(self):
        return not self.errors


# ----------------------------------------------------------------------------------------------- rutas y ZIP
def unsafe_path(name):
    """Devuelve el motivo por el que una ruta de archivo no es segura, o None."""
    if not isinstance(name, str) or not name:
        return "ruta vacía o no es texto"
    if "\x00" in name:
        return "contiene un byte nulo"
    if "\\" in name:
        return "usa barra invertida"
    if name.startswith("/") or (len(name) > 1 and name[1] == ":"):
        return "ruta absoluta"
    parts = name.split("/")
    if any(p == ".." for p in parts):
        return "sale de la carpeta del paquete (..)"
    if any(p == "" for p in parts[:-1]) or any(p == "." for p in parts):
        return "segmentos vacíos o '.'"
    if any(ord(c) < 32 for c in name):
        return "caracteres de control"
    return None


def open_zip(path, rep):
    try:
        zf = zipfile.ZipFile(path)
    except (zipfile.BadZipFile, OSError) as e:
        rep.error("E-ZIP", "no es un ZIP válido o está incompleto: %s" % e)
        return None
    infos = zf.infolist()
    if len(infos) > MAX_ENTRIES:
        rep.error("E-ZIP-BIG", "demasiados archivos (%d)" % len(infos))
        return None
    seen = set()
    for i in infos:
        why = unsafe_path(i.filename.rstrip("/")) if i.filename != "" else "nombre vacío"
        if why:
            rep.error("E-PATH", "ruta peligrosa en el ZIP %r: %s" % (i.filename, why))
        if i.filename in seen:
            rep.error("E-DUP", "entrada repetida en el ZIP: %r" % i.filename)
        seen.add(i.filename)
        if (i.external_attr >> 16) & 0o170000 == 0o120000:
            rep.error("E-SYMLINK", "enlace simbólico en el ZIP: %r" % i.filename)
        if i.file_size > MAX_ENTRY_BYTES:
            rep.error("E-ZIP-BIG", "archivo demasiado grande: %r" % i.filename)
        if i.flag_bits & 0x1:
            rep.error("E-ZIP-ENC", "archivo cifrado: %r" % i.filename)
    if rep.errors:
        return zf
    bad = zf.testzip()  # CRC de todas las entradas
    if bad:
        rep.error("E-CRC", "CRC incorrecto (ZIP dañado o incompleto) en %r" % bad)
    return zf


# ----------------------------------------------------------------------------------------------- WAV
def parse_wav(data):
    """Cabecera de un WAV: dict con channels, rate, bits, float, frames. Lanza ValueError si está mal formado."""
    if len(data) < 44 or data[0:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError("no es un WAV RIFF/WAVE")
    pos, fmt, data_off, data_len = 12, None, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = pos + 8
        if cid == b"fmt ":
            if size < 16 or body + 16 > len(data):
                raise ValueError("bloque fmt truncado")
            tag, ch, rate, _, align, bits = struct.unpack("<HHIIHH", data[body:body + 16])
            if tag == 0xFFFE and size >= 26 and body + 26 <= len(data):
                tag = struct.unpack("<H", data[body + 24:body + 26])[0]
            fmt = (tag, ch, rate, align, bits)
        elif cid == b"data":
            data_off, data_len = body, size
            break
        pos = body + size + (size & 1)
    if fmt is None or data_off is None:
        raise ValueError("falta el bloque fmt o data")
    tag, ch, rate, align, bits = fmt
    if tag not in (1, 3) or ch < 1 or bits not in (16, 24, 32) or align != ch * bits // 8:
        raise ValueError("formato WAV no admitido (tag=%d, canales=%d, bits=%d)" % (tag, ch, bits))
    if tag == 3 and bits != 32:
        raise ValueError("float solo de 32 bits")
    if data_off + data_len > len(data):
        raise ValueError("WAV truncado: el bloque data declara %d bytes y solo hay %d" % (data_len, len(data) - data_off))
    return {"channels": ch, "rate": rate, "bits": bits, "float": tag == 3, "frames": data_len // align, "offset": data_off, "length": data_len}


def decode_wav_channel(data, h, channel):
    """Una lista (o array numpy) con las muestras de un canal, entre -1 y 1."""
    ch, bits, off, n = h["channels"], h["bits"], h["offset"], h["frames"]
    try:
        import numpy as np
        raw = np.frombuffer(data, dtype=np.uint8, count=n * ch * bits // 8, offset=off)
        if h["float"]:
            return np.frombuffer(raw.tobytes(), dtype="<f4").reshape(-1, ch)[:, channel].astype(np.float64)
        if bits == 16:
            return np.frombuffer(raw.tobytes(), dtype="<i2").reshape(-1, ch)[:, channel].astype(np.float64) / 32768.0
        b = raw.reshape(-1, ch, 3)[:, channel, :].astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v & 0x800000, v - 0x1000000, v)
        return v.astype(np.float64) / 8388608.0
    except ImportError:
        step = bits // 8
        out = []
        for i in range(n):
            p = off + (i * ch + channel) * step
            if h["float"]:
                out.append(struct.unpack_from("<f", data, p)[0])
            elif bits == 16:
                out.append(struct.unpack_from("<h", data, p)[0] / 32768.0)
            else:
                v = data[p] | (data[p + 1] << 8) | (data[p + 2] << 16)
                out.append((v - 0x1000000 if v & 0x800000 else v) / 8388608.0)
        return out


# ----------------------------------------------------------------------------------------------- MIDI
def read_varlen(d, p, end):
    v = 0
    for _ in range(5):
        if p >= end:
            raise ValueError("número de longitud variable truncado")
        c = d[p]
        p += 1
        v = (v << 7) | (c & 0x7F)
        if not c & 0x80:
            return v, p
    raise ValueError("número de longitud variable demasiado largo")


def parse_midi(d):
    """Parser SMF propio. Devuelve dict con format, division, tracks[{name, notes[(tick,len,ch,key,vel)], programs, events}], tempo, ts."""
    if len(d) < 14 or d[0:4] != b"MThd":
        raise ValueError("falta la cabecera MThd")
    hlen, fmt, ntrk, div = struct.unpack(">IHHH", d[4:14])
    if hlen != 6:
        raise ValueError("cabecera MThd con longitud %d" % hlen)
    if fmt not in (0, 1):
        raise ValueError("formato SMF %d no admitido" % fmt)
    if div & 0x8000 or div == 0:
        raise ValueError("división SMPTE o cero no admitida")
    p, tracks, tempo, ts = 14, [], None, None
    for _ in range(ntrk):
        if p + 8 > len(d) or d[p:p + 4] != b"MTrk":
            raise ValueError("falta un bloque MTrk (¿archivo truncado?)")
        n = struct.unpack(">I", d[p + 4:p + 8])[0]
        p += 8
        end = p + n
        if end > len(d):
            raise ValueError("bloque MTrk más largo que el archivo")
        tick, run, name, ended = 0, None, "", False
        open_notes, notes, programs, n_events = {}, [], [], 0
        while p < end:
            delta, p = read_varlen(d, p, end)
            tick += delta
            if p >= end:
                raise ValueError("evento truncado")
            st = d[p]
            if st & 0x80:
                p += 1
            elif run is not None:
                st = run
            else:
                raise ValueError("dato sin estado previo")
            n_events += 1
            if st == 0xFF:
                if p >= end:
                    raise ValueError("meta truncado")
                mtype = d[p]
                p += 1
                ln, p = read_varlen(d, p, end)
                if p + ln > end:
                    raise ValueError("meta más largo que la pista")
                body = d[p:p + ln]
                p += ln
                if mtype == 0x03:
                    name = body.decode("latin-1")
                elif mtype == 0x51 and ln == 3 and tempo is None:
                    tempo = 60000000.0 / int.from_bytes(body, "big")
                elif mtype == 0x58 and ln == 4 and ts is None:
                    ts = (body[0], 1 << body[1])
                elif mtype == 0x2F:
                    ended = True
                    if p != end:
                        raise ValueError("datos después del fin de pista")
                continue
            if st in (0xF0, 0xF7):
                ln, p = read_varlen(d, p, end)
                p += ln
                continue
            run = st
            hi, ch = st & 0xF0, st & 0x0F
            nd = 1 if hi in (0xC0, 0xD0) else 2
            if p + nd > end:
                raise ValueError("evento de canal truncado")
            d1 = d[p]
            d2 = d[p + 1] if nd == 2 else 0
            p += nd
            if d1 > 127 or d2 > 127:
                raise ValueError("dato MIDI fuera de 0..127")
            if hi == 0x90 and d2 > 0:
                open_notes.setdefault((ch, d1), []).append((tick, d2))
            elif hi == 0x80 or (hi == 0x90 and d2 == 0):
                lst = open_notes.get((ch, d1))
                if not lst:
                    raise ValueError("Note Off sin Note On (canal %d, nota %d)" % (ch + 1, d1))
                t0, vel = lst.pop(0)
                notes.append((t0, tick - t0, ch, d1, vel))
            elif hi == 0xC0:
                programs.append((ch, d1))
        if not ended:
            raise ValueError("pista sin fin de pista (0x2F)")
        if any(v for v in open_notes.values()):
            raise ValueError("notas sin cerrar en la pista %r" % name)
        tracks.append({"name": name, "notes": sorted(notes), "programs": programs, "events": n_events})
        p = end
    if p != len(d):
        raise ValueError("bytes sobrantes después de la última pista")
    return {"format": fmt, "division": div, "tracks": tracks, "tempo": tempo, "ts": ts}


# ----------------------------------------------------------------------------------------------- comprobaciones
def sha(data):
    return hashlib.sha256(data).hexdigest()


def read_entry(zf, name):
    try:
        return zf.read(name)
    except KeyError:
        return None


def check_manifest_shape(m, rep):
    if not isinstance(m, dict):
        rep.error("E-MANIFEST", "manifest.json no es un objeto JSON")
        return False
    if m.get("format") != SUPPORTED_FORMAT:
        rep.error("E-FORMAT", "format = %r (se esperaba %r)" % (m.get("format"), SUPPORTED_FORMAT))
        return False
    v = m.get("formatVersion")
    if not isinstance(v, int) or isinstance(v, bool):
        rep.error("E-VERSION", "formatVersion falta o no es un entero")
        return False
    if v not in SUPPORTED_VERSIONS:
        rep.error("E-VERSION", "formatVersion %s no compatible con este validador (admite %s)" % (v, ", ".join(map(str, SUPPORTED_VERSIONS))))
        return False
    song = m.get("song")
    if not isinstance(song, dict):
        rep.error("E-MANIFEST", "falta el objeto song")
        return False
    for k, t in (("bpm", (int, float)), ("beatsPerBar", int), ("sampleRate", int), ("frames", int), ("name", str)):
        if not isinstance(song.get(k), t) or isinstance(song.get(k), bool):
            rep.error("E-MANIFEST", "song.%s falta o tiene un tipo inválido" % k)
    if isinstance(song.get("bpm"), (int, float)) and not (20 <= song["bpm"] <= 400):
        rep.error("E-MANIFEST", "song.bpm fuera de rango: %r" % song["bpm"])
    if isinstance(song.get("sampleRate"), int) and not (8000 <= song["sampleRate"] <= 384000):
        rep.error("E-MANIFEST", "song.sampleRate fuera de rango: %r" % song["sampleRate"])
    if isinstance(song.get("frames"), int) and song["frames"] <= 0:
        rep.error("E-MANIFEST", "song.frames debe ser positivo")
    for k in ("stems",):
        if not isinstance(m.get(k), list):
            rep.error("E-MANIFEST", "%s debe ser una lista" % k)
    if v >= 2:
        if not isinstance(m.get("tracks"), list):
            rep.error("E-MANIFEST", "formatVersion 2 exige la lista tracks")
        elif [t.get("order") for t in m["tracks"] if isinstance(t, dict)] != list(range(1, len(m["tracks"]) + 1)):
            rep.error("E-MANIFEST", "tracks[].order debe ser 1..N sin saltos")
        ids = [t.get("trackId") for t in m.get("tracks", []) if isinstance(t, dict)]
        if len(set(ids)) != len(ids):
            rep.error("E-MANIFEST", "trackId repetido en tracks")
    return not rep.errors


def resource_list(m):
    out = []
    for s in m.get("stems", []):
        if isinstance(s, dict):
            out.append(("stem", s))
    for k in ("mix", "midi", "project"):
        if isinstance(m.get(k), dict):
            out.append((k, m[k]))
    return out


def validate(path, reconstruct=True):
    rep = Report()
    zf = open_zip(path, rep)
    if zf is None or any(e["code"] in ("E-ZIP", "E-ZIP-BIG") for e in rep.errors):
        return rep
    names = {i.filename for i in zf.infolist() if not i.filename.endswith("/")}
    if "manifest.json" not in names:
        rep.error("E-MANIFEST", "falta manifest.json")
        return rep
    raw = read_entry(zf, "manifest.json")
    if len(raw) > MAX_MANIFEST_BYTES:
        rep.error("E-MANIFEST", "manifest.json demasiado grande")
        return rep
    try:
        m = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, ValueError) as e:
        rep.error("E-MANIFEST", "manifest.json no es JSON válido: %s" % e)
        return rep
    if not check_manifest_shape(m, rep):
        return rep
    v, song = m["formatVersion"], m["song"]
    rep.note("formato cauce-daw v%d · %s · %.2f BPM · %d/%d · %d Hz · %d frames" % (
        v, song.get("name"), song["bpm"], song.get("beatsPerBar", 4), 4, song["sampleRate"], song["frames"]))

    for s_ in m["stems"]:
        if not isinstance(s_, dict) or not isinstance(s_.get("name"), str) or not s_.get("name") or s_.get("role") not in ("track", "busReturn", "drumLane"):
            rep.error("E-MANIFEST", "cada stem necesita name y un role conocido (track, busReturn, drumLane): %r" % (s_.get("file") if isinstance(s_, dict) else s_))
    # recursos: ruta segura, existencia, hash y tamaño
    listed = {"manifest.json"}
    wavs = {}
    for kind, r in resource_list(m):
        f = r.get("file")
        why = unsafe_path(f)
        if why:
            rep.error("E-PATH", "%s: ruta del manifiesto peligrosa %r: %s" % (kind, f, why))
            continue
        listed.add(f)
        data = read_entry(zf, f)
        if data is None:
            rep.error("E-MISSING", "falta en el ZIP: %s" % f)
            continue
        if sha(data) != r.get("sha256"):
            rep.error("E-HASH", "hash SHA-256 distinto en %s (archivo dañado o modificado)" % f)
        if len(data) != r.get("bytes"):
            rep.error("E-SIZE", "tamaño distinto en %s: manifiesto %r, real %d" % (f, r.get("bytes"), len(data)))
        if f.lower().endswith(".wav"):
            wavs[f] = (kind, r, data)
    for n in sorted(names - listed - {"README.txt"}):
        rep.warn("W-EXTRA", "archivo en el ZIP que el manifiesto no lista: %s" % n)

    # WAV: formato, alineación, duración
    frames = song["frames"]
    parsed = {}
    for f, (kind, r, data) in wavs.items():
        try:
            h = parse_wav(data)
        except ValueError as e:
            rep.error("E-WAV", "%s: %s" % (f, e))
            continue
        parsed[f] = h
        if h["rate"] != song["sampleRate"]:
            rep.error("E-RATE", "%s: frecuencia %d Hz (la canción es %d Hz)" % (f, h["rate"], song["sampleRate"]))
        if h["frames"] != frames:
            rep.error("E-ALIGN", "%s: %d frames, la canción tiene %d (stems desalineados o de distinta duración)" % (f, h["frames"], frames))
        if r.get("frames") is not None and r["frames"] != h["frames"]:
            rep.error("E-ALIGN", "%s: el manifiesto dice %r frames y el WAV tiene %d" % (f, r["frames"], h["frames"]))
        if r.get("offsetFrames", 0) != 0:
            rep.error("E-ALIGN", "%s: offsetFrames = %r (todos los stems deben empezar en 0)" % (f, r.get("offsetFrames")))
        if r.get("bitDepth") is not None and r["bitDepth"] != h["bits"]:
            rep.error("E-WAV", "%s: bitDepth del manifiesto %r, real %d" % (f, r["bitDepth"], h["bits"]))
        if h["channels"] != 2:
            rep.warn("W-CHANNELS", "%s: %d canales (se esperaban 2)" % (f, h["channels"]))
    if song.get("framesPerFile") not in (None, frames):
        rep.error("E-ALIGN", "song.framesPerFile (%r) distinto de song.frames (%d)" % (song.get("framesPerFile"), frames))
    if song.get("startFrame", 0) != 0:
        rep.error("E-ALIGN", "song.startFrame debe ser 0")

    # MIDI
    mid = m.get("midi")
    if isinstance(mid, dict) and mid.get("file") in names:
        check_midi(zf, m, mid, rep)
    elif mid not in (None, {}):
        pass  # ya informado como faltante

    # proyecto original
    pr = m.get("project")
    if isinstance(pr, dict) and pr.get("file") in names:
        try:
            inner = zipfile.ZipFile(io.BytesIO(zf.read(pr["file"])))
            if "project.json" not in inner.namelist():
                rep.error("E-PROJECT", "%s no contiene project.json" % pr["file"])
            else:
                pj = json.loads(inner.read("project.json").decode("utf-8"))
                if not isinstance(pj, dict) or "tracks" not in pj:
                    rep.error("E-PROJECT", "project.json del proyecto original no tiene el formato esperado")
            for n in inner.namelist():
                why = unsafe_path(n)
                if why:
                    rep.error("E-PATH", "ruta peligrosa dentro de %s: %r (%s)" % (pr["file"], n, why))
        except (zipfile.BadZipFile, ValueError) as e:
            rep.error("E-PROJECT", "el proyecto original no se puede abrir: %s" % e)

    # pistas (v2): referencias cruzadas
    if v >= 2:
        stem_files = {s.get("file") for s in m["stems"] if isinstance(s, dict)}
        for t in m["tracks"]:
            if not isinstance(t, dict):
                rep.error("E-MANIFEST", "tracks contiene un elemento que no es objeto")
                continue
            for a in t.get("audioFiles", []):
                if a.get("file") not in stem_files:
                    rep.error("E-MANIFEST", "tracks[%s] apunta a un stem que no está en stems: %r" % (t.get("trackId"), a.get("file")))
        for s in m["stems"]:
            if s.get("role") == "drumLane":
                if not s.get("excludeFromSum") or s.get("inMix"):
                    rep.error("E-MANIFEST", "%s: un stem de pieza de batería debe tener excludeFromSum=true e inMix=false" % s.get("file"))
                if not s.get("parentTrackId"):
                    rep.error("E-MANIFEST", "%s: falta parentTrackId" % s.get("file"))

    if reconstruct and m.get("mode") == "wet" and not rep.errors:
        reconstruct_mix(m, wavs, parsed, rep)
    elif reconstruct and m.get("mode") == "dry":
        rep.note("modo sin efectos: no hay prueba de suma (los stems salen a 0 dB y centrados, la mezcla lleva sus niveles)")
    return rep


def check_midi(zf, m, mid, rep):
    f = mid["file"]
    try:
        smf = parse_midi(zf.read(f))
    except ValueError as e:
        rep.error("E-MIDI", "%s: %s" % (f, e))
        return
    song = m["song"]
    if smf["format"] != mid.get("format", 1):
        rep.error("E-MIDI", "%s: formato SMF %d, el manifiesto dice %r" % (f, smf["format"], mid.get("format")))
    if smf["division"] != mid.get("ticksPerQuarter", smf["division"]):
        rep.error("E-MIDI", "%s: división %d, el manifiesto dice %r" % (f, smf["division"], mid.get("ticksPerQuarter")))
    if smf["tempo"] is None or abs(smf["tempo"] - song["bpm"]) > 0.05:
        rep.error("E-TEMPO", "%s: tempo del MIDI %r, manifiesto %r BPM" % (f, smf["tempo"], song["bpm"]))
    if smf["ts"] != (song["beatsPerBar"], 4):
        rep.error("E-TEMPO", "%s: compás del MIDI %r, manifiesto %d/4" % (f, smf["ts"], song["beatsPerBar"]))
    tl = mid.get("tracks", [])
    if len(smf["tracks"]) != len(tl) + 1:
        rep.error("E-MIDI", "%s: %d pistas MIDI y el manifiesto lista %d (+1 de tempo)" % (f, len(smf["tracks"]), len(tl)))
        return
    total = 0
    for t in tl:
        idx = t.get("smfTrack")
        if not isinstance(idx, int) or not (1 <= idx < len(smf["tracks"])):
            rep.error("E-MIDI", "smfTrack inválido para %r" % t.get("name"))
            continue
        st = smf["tracks"][idx]
        if len(st["notes"]) != t.get("notes"):
            rep.error("E-MIDI", "%s: %d notas en el archivo y el manifiesto dice %r" % (t.get("name"), len(st["notes"]), t.get("notes")))
        total += len(st["notes"])
        chans = {n[2] for n in st["notes"]}
        if t.get("drums"):
            if chans - {9}:
                rep.error("E-GM", "%s: la batería debe ir solo en el canal 10 (índice 9); usa %s" % (t.get("name"), sorted(c + 1 for c in chans)))
            dm = t.get("drumMap")
            if isinstance(dm, dict) and t.get("drumMapping") == "gm":
                allowed = {l.get("midiNote") for l in dm.get("lanes", [])}
                used = {n[3] for n in st["notes"]}
                if used - allowed:
                    rep.error("E-GM", "%s: notas %s no están en el mapa de batería del manifiesto" % (t.get("name"), sorted(used - allowed)))
                for l in dm.get("lanes", []):
                    nt = l.get("gmNote")
                    if l.get("match") in ("exact", "approximate") and not (GM_MIN <= nt <= GM_MAX):
                        rep.error("E-GM", "%s/%s: nota %r fuera de General MIDI (35..81)" % (t.get("name"), l.get("name"), nt))
                    if l.get("match") == "unmapped" and nt < FIRST_UNMAPPED:
                        rep.error("E-GM", "%s/%s: carril sin equivalencia GM con nota %r (<82): sonaría como otra pieza" % (t.get("name"), l.get("name"), nt))
                notes_only = [l.get("midiNote") for l in dm.get("lanes", [])]
                if len(set(notes_only)) != len(notes_only):
                    rep.error("E-GM", "%s: dos carriles comparten nota MIDI" % t.get("name"))
                names = t.get("laneNames")
                if not (isinstance(names, list) and len(names) == 8 and all(isinstance(x, str) and x for x in names)):
                    rep.error("E-LANES", "%s: laneNames debe tener 8 nombres no vacíos" % t.get("name"))
        elif 9 in chans:
            rep.error("E-GM", "%s: una pista melódica usa el canal 10 (batería)" % t.get("name"))
        for tick, ln, ch, key, vel in st["notes"]:
            if ln <= 0 or vel < 1:
                rep.error("E-MIDI", "%s: nota con duración o velocity inválida" % t.get("name"))
                break
    if mid.get("notes") not in (None, total):
        rep.error("E-MIDI", "total de notas: archivo %d, manifiesto %r" % (total, mid.get("notes")))
    rep.note("MIDI: %d pistas, %d notas, formato %d, %d ticks por negra" % (len(tl), total, smf["format"], smf["division"]))


def reconstruct_mix(m, wavs, parsed, rep):
    """Suma los stems que están en la mezcla y la compara con mix/ (antes del volumen de master)."""
    mix = m.get("mix")
    if not isinstance(mix, dict) or mix.get("file") not in parsed:
        return
    try:
        import numpy as np
    except ImportError:
        np = None
    members = [(f, r) for f, (k, r, d) in wavs.items() if k == "stem" and r.get("inMix") and not r.get("excludeFromSum") and f in parsed]
    if not members:
        rep.warn("W-SUM", "ningún stem está marcado inMix: no se puede reconstruir la mezcla")
        return
    mh, mdata = parsed[mix["file"]], wavs[mix["file"]][2]
    master = 10 ** (float(mix.get("masterDb", m["song"].get("masterDb", 0.0))) / 20.0)
    bits = {parsed[f]["bits"] for f, _ in members} | {mh["bits"]}
    int_bits = min([b for b in bits if b < 32] or [32])
    tol = 2e-5 if int_bits >= 32 else (len(members) + 2) * 2.0 ** -(int_bits - 1) * 1.01 + 1e-5
    worst = 0.0
    for ch in range(min(2, mh["channels"])):
        ref = decode_wav_channel(mdata, mh, ch)
        if np is not None:
            total = np.zeros(len(ref))
            for f, _ in members:
                total += decode_wav_channel(wavs[f][2], parsed[f], ch)
            worst = max(worst, float(np.max(np.abs(total * master - ref))))
        else:
            step = 7  # sin numpy: una de cada 7 muestras (más rápido; documentado)
            total = [0.0] * len(ref)
            for f, _ in members:
                s = decode_wav_channel(wavs[f][2], parsed[f], ch)
                for i in range(0, len(ref), step):
                    total[i] += s[i]
            worst = max(worst, max(abs(total[i] * master - ref[i]) for i in range(0, len(ref), step)))
    rep.note("suma de %d stems frente a la mezcla: diferencia máxima %.2e (tolerancia %.2e)%s" % (len(members), worst, tol, "" if np is not None else " [submuestreada, sin numpy]"))
    if worst > tol:
        rep.error("E-SUM", "la suma de los stems no reproduce la mezcla (diferencia máxima %.2e > %.2e)" % (worst, tol))


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    if len(args) != 1:
        print(__doc__)
        return 2
    rep = validate(args[0], reconstruct="--no-reconstruct" not in argv)
    if "--json" in argv:
        print(json.dumps({"ok": rep.ok, "errors": rep.errors, "warnings": rep.warnings, "info": rep.info}, indent=2, ensure_ascii=False))
    else:
        for i in rep.info:
            print("  ·", i)
        for w in rep.warnings:
            print("  AVISO  [%s] %s" % (w["code"], w["message"]))
        for e in rep.errors:
            print("  ERROR  [%s] %s" % (e["code"], e["message"]))
        print("%s: %s (%d errores, %d avisos)" % (args[0], "VÁLIDO" if rep.ok else "NO VÁLIDO", len(rep.errors), len(rep.warnings)))
    if rep.errors:
        return 2
    return 1 if (rep.warnings and "--strict" in argv) else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
