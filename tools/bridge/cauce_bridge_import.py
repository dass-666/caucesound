#!/usr/bin/env python3
"""Importador de referencia (nivel 1) de Cauce Bridge.

Es la "prueba de reconstrucción": muestra, con código independiente del motor de CAUCESOUND y sin tocar ningún DAW, que
OTRO programa puede recibir un paquete y reconstruir la canción. Es el modelo que debería seguir un importador real
(por ejemplo el de FrostBitten Studio). Solo usa la biblioteca estándar y numpy.

Pasos (los números corresponden a la lista de la misión):
  1. Lee el ZIP con límites de seguridad (rutas, enlaces, tamaño, tasa de compresión, memoria estimada).
  2. Valida el manifiesto y los hashes SHA-256 (reutiliza cauce_bridge_validate sin la prueba de suma).
  3. Elige las pistas que pertenecen a la mezcla: role track/busReturn con inMix=true y sin excludeFromSum.
     Las piezas de batería (role drumLane) NO se importan como pistas: ya están dentro de la pista de batería.
  4. Reconstruye nombres y orden con tracks[].order (y respaldo en el orden de stems).
  5. Respeta BPM y compás; 6. coloca todos los clips en el cuadro 0 (+ offsetFrames, que es 0 en Bridge 1.0).
  7. Aplica volumen y panorama SOLO si volumeAndPanApplied es false (modo sin efectos); nunca dos veces.
  8. Mantiene los retornos de efectos (stems role busReturn) y los suma una sola vez.
  9. Reproduce (renderiza) una mezcla y la compara con la mezcla de referencia del paquete.

Uso:
  python3 -I cauce_bridge_import.py paquete.zip [--out CARPETA] [--max-total-mb 2048] [--max-decoded-mb 1536]
Salida: session.json (modelo de sesión), reconstructed.wav y compare.json en --out. Código de salida 0 = importado y la
mezcla coincide dentro de la tolerancia; 1 = el paquete se importó pero la mezcla no coincide; 2 = paquete rechazado.
"""
import json
import os
import struct
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cauce_bridge_validate as V  # noqa: E402

DEFAULT_MAX_TOTAL_MB = 2048     # suma de tamaños descomprimidos declarados
DEFAULT_MAX_DECODED_MB = 1536   # memoria estimada de los stems ya decodificados (float32)
MAX_RATIO = 500                 # tasa de compresión sospechosa en archivos grandes (bomba ZIP); los paquetes Bridge van sin comprimir


class ImportRefused(Exception):
    def __init__(self, code, message):
        super().__init__("%s: %s" % (code, message))
        self.code, self.message = code, message


def _limits_check(path, max_total_mb, max_decoded_mb):
    try:
        zf = zipfile.ZipFile(path)
    except (zipfile.BadZipFile, OSError) as e:
        raise ImportRefused("E-ZIP", "no es un ZIP válido o está incompleto: %s" % e)
    total = 0
    with zf:
        for i in zf.infolist():
            total += i.file_size
            if i.compress_size and i.file_size / i.compress_size > MAX_RATIO and i.file_size > (16 << 20):
                raise ImportRefused("E-BOMB", "tasa de compresión sospechosa en %r" % i.filename)
    if total > max_total_mb * (1 << 20):
        raise ImportRefused("E-LIMIT", "el paquete descomprimido pesa %.0f MB (límite %d MB)" % (total / 2 ** 20, max_total_mb))
    return max_decoded_mb


def _estimate_decoded_mb(manifest, only_mix_members):
    bytes_ = 0
    for s in manifest.get("stems", []):
        if isinstance(s, dict) and s in only_mix_members:
            bytes_ += int(s.get("frames", 0)) * min(2, int(s.get("channels", 2))) * 4
    return bytes_ / 2 ** 20


def _mix_members(manifest):
    out = []
    for s in manifest["stems"]:
        if s.get("role") in ("track", "busReturn") and s.get("inMix") and not s.get("excludeFromSum"):
            out.append(s)
    return out


def _order_key(manifest):
    order = {}
    for t in manifest.get("tracks", []) or []:
        if isinstance(t, dict):
            for a in t.get("audioFiles", []) or []:
                order.setdefault(a.get("file"), t.get("order", 10 ** 6))
    return lambda s: (order.get(s["file"], 10 ** 6), manifest["stems"].index(s))


def import_package(path, max_total_mb=DEFAULT_MAX_TOTAL_MB, max_decoded_mb=DEFAULT_MAX_DECODED_MB, render=True):
    """Devuelve (sesión, mezcla_reconstruida | None, comparación | None). Lanza ImportRefused si el paquete se rechaza."""
    _limits_check(path, max_total_mb, max_decoded_mb)
    rep = V.validate(path, reconstruct=False)
    if not rep.ok:
        e = rep.errors[0]
        raise ImportRefused(e["code"], e["message"] + (" (+%d errores más)" % (len(rep.errors) - 1) if len(rep.errors) > 1 else ""))
    zf = zipfile.ZipFile(path)
    with zf:
        m = json.loads(zf.read("manifest.json"))
        song = m["song"]
        members = sorted(_mix_members(m), key=_order_key(m))
        if not members:
            raise ImportRefused("E-NOSTEMS", "el paquete no tiene pistas que formen la mezcla")
        decoded = _estimate_decoded_mb(m, members)
        if decoded > max_decoded_mb:
            raise ImportRefused("E-LIMIT", "decodificar los stems necesitaría ~%.0f MB (límite %d MB)" % (decoded, max_decoded_mb))
        frames, rate = int(song["frames"]), int(song["sampleRate"])
        wet = m.get("mode") == "wet"
        solo_any = any(s.get("solo") for s in members)
        tracks, notes = [], []
        for s in members:
            applied = bool(s.get("volumeAndPanApplied"))
            gain_db, pan = float(s.get("volumeDb", 0.0)), float(s.get("pan", 0.0))
            audible = not s.get("muted") and (not solo_any or bool(s.get("solo")) or s.get("role") == "busReturn")
            tracks.append({"trackId": s.get("trackId"), "name": s.get("name"), "role": s.get("role"), "file": s["file"],
                           "startFrame": int(s.get("offsetFrames", 0)), "frames": int(s["frames"]),
                           "applyGainDb": 0.0 if applied else gain_db, "applyPan": 0.0 if applied else pan,
                           "originalVolumeDb": gain_db, "originalPan": pan, "audible": audible})
        if not wet:
            notes.append("modo sin efectos: se aplican volumen y panorama originales, pero faltan efectos y retornos; la mezcla es aproximada")
        session = {
            "importer": "cauce-bridge-reference-importer", "level": 1, "name": song.get("name"), "bpm": float(song["bpm"]),
            "timeSignature": song.get("timeSignature") or {"numerator": song.get("beatsPerBar", 4), "denominator": song.get("beatUnit", 4)},
            "sampleRate": rate, "frames": frames, "seconds": frames / rate, "startFrame": int(song.get("startFrame", 0)),
            "masterDb": float(m.get("mix", {}).get("masterDb", song.get("masterDb", 0.0))),
            "tracks": tracks, "ignoredDrumLaneStems": [s["file"] for s in m["stems"] if s.get("role") == "drumLane"],
            "referenceMix": (m.get("mix") or {}).get("file"), "mode": m.get("mode"), "notes": notes,
            "midiFile": (m.get("midi") or {}).get("file"), "bridgeFormatVersion": m.get("formatVersion"),
        }
        if not render:
            return session, None, None
        import numpy as np

        def decode(name):
            data = zf.read(name)
            h = V.parse_wav(data)
            chans = [np.asarray(V.decode_wav_channel(data, h, c), dtype=np.float32) for c in range(min(2, h["channels"]))]
            if len(chans) == 1:
                chans.append(chans[0])
            return np.stack(chans, axis=1), h

        out = np.zeros((frames, 2), dtype=np.float32)
        for t in tracks:
            if not t["audible"]:
                continue
            x, h = decode(t["file"])
            if h["rate"] != rate:
                raise ImportRefused("E-RATE", "%s: frecuencia %d distinta de la canción (%d)" % (t["file"], h["rate"], rate))
            g = 10 ** (t["applyGainDb"] / 20.0)
            pan = t["applyPan"]
            gl, gr = g * (1.0 - pan if pan > 0 else 1.0), g * (1.0 + pan if pan < 0 else 1.0)
            n = min(len(x), max(0, frames - t["startFrame"]))
            out[t["startFrame"]:t["startFrame"] + n, 0] += x[:n, 0] * gl
            out[t["startFrame"]:t["startFrame"] + n, 1] += x[:n, 1] * gr
        out *= np.float32(10 ** (session["masterDb"] / 20.0))
        cmp_ = None
        if session["referenceMix"]:
            ref, rh = decode(session["referenceMix"])
            n = min(len(ref), len(out))
            d = out[:n] - ref[:n]
            peak = float(np.max(np.abs(ref))) or 1.0
            rms_ref = float(np.sqrt(np.mean(ref[:n].astype(np.float64) ** 2))) or 1e-12
            cmp_ = {"frames": n, "referenceFrames": len(ref), "reconstructedFrames": len(out),
                    "maxAbsDiff": float(np.max(np.abs(d))), "rmsDiff": float(np.sqrt(np.mean(d.astype(np.float64) ** 2))),
                    "diffVsRefRmsDb": 20 * float(np.log10(max(float(np.sqrt(np.mean(d.astype(np.float64) ** 2))), 1e-12) / rms_ref)),
                    "referencePeak": peak, "bits": rh["bits"], "mode": m.get("mode"),
                    "tolerance": 4.0 * 2.0 ** -(min(rh["bits"], 24) - 1) * (len(tracks) + 2) + 1e-5}
            cmp_["matches"] = bool(len(ref) == len(out) and cmp_["maxAbsDiff"] <= cmp_["tolerance"]) if wet else None
        return session, out, cmp_


def write_wav(path, samples, rate, bits=24):
    import numpy as np
    x = np.clip(samples, -1.0, 1.0)
    if bits == 16:
        pcm = np.round(x * 32767).astype("<i2").tobytes()
    else:
        v = np.round(x * 8388607).astype("<i4")
        pcm = v.astype("<i4").view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
    ch, align = x.shape[1], x.shape[1] * bits // 8
    hdr = b"RIFF" + struct.pack("<I", 36 + len(pcm)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, ch, rate, rate * align, align, bits)
    with open(path, "wb") as f:
        f.write(hdr + b"data" + struct.pack("<I", len(pcm)) + pcm)


def main(argv):
    import argparse
    ap = argparse.ArgumentParser(description="Importador de referencia de Cauce Bridge (nivel 1)")
    ap.add_argument("package")
    ap.add_argument("--out", default=None)
    ap.add_argument("--max-total-mb", type=int, default=DEFAULT_MAX_TOTAL_MB)
    ap.add_argument("--max-decoded-mb", type=int, default=DEFAULT_MAX_DECODED_MB)
    a = ap.parse_args(argv)
    try:
        session, out, cmp_ = import_package(a.package, a.max_total_mb, a.max_decoded_mb)
    except ImportRefused as e:
        print("PAQUETE RECHAZADO [%s]: %s" % (e.code, e.message))
        return 2
    print("Importado: %s · %.2f BPM · %d/%d · %d pistas en la mezcla · %.1f s" % (
        session["name"], session["bpm"], session["timeSignature"]["numerator"], session["timeSignature"]["denominator"], len(session["tracks"]), session["seconds"]))
    for i, t in enumerate(session["tracks"], 1):
        print("  %d. %-28s %-9s inicio %d  %s" % (i, t["name"], t["role"], t["startFrame"], "" if t["audible"] else "(silenciada)"))
    if session["ignoredDrumLaneStems"]:
        print("  Piezas de batería ignoradas en la suma (ya están en la pista de batería): %d" % len(session["ignoredDrumLaneStems"]))
    for n in session["notes"]:
        print("  Nota:", n)
    if a.out:
        os.makedirs(a.out, exist_ok=True)
        with open(os.path.join(a.out, "session.json"), "w", encoding="utf-8") as f:
            json.dump(session, f, ensure_ascii=False, indent=1)
        write_wav(os.path.join(a.out, "reconstructed.wav"), out, session["sampleRate"], 24)
        with open(os.path.join(a.out, "compare.json"), "w", encoding="utf-8") as f:
            json.dump(cmp_, f, indent=1)
    if cmp_:
        print("Comparación con la mezcla de referencia: diferencia máxima %.2e (tolerancia %.2e), RMS %.1f dB bajo la referencia" % (
            cmp_["maxAbsDiff"], cmp_["tolerance"], -cmp_["diffVsRefRmsDb"]))
        if cmp_["matches"] is None:
            print("Modo sin efectos: mezcla aproximada (sin efectos ni retornos); no se exige coincidencia.")
            return 0
        print("MEZCLA RECONSTRUIDA: %s" % ("EQUIVALENTE" if cmp_["matches"] else "NO COINCIDE"))
        return 0 if cmp_["matches"] else 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
