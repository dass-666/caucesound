#!/usr/bin/env python3
"""Pruebas del validador de Cauce Bridge con paquetes fabricados aquí mismo (sin el motor de CAUCESOUND).

Cada prueba parte de un paquete válido mínimo y le introduce UN defecto; el validador debe darlo por no válido con el
código de error esperado. También comprueba que un manifiesto v1 antiguo se sigue aceptando.
Ejecutar:  python3 -I tools/bridge/test_validator.py
"""
import hashlib
import io
import json
import os
import struct
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cauce_bridge_validate as V  # noqa: E402

SR, FRAMES, BPM = 8000, 800, 120.0


def wav(frames=FRAMES, bits=16, value=1000, rate=SR, channels=2):
    n = frames * channels
    body = struct.pack("<%dh" % n, *([value] * n)) if bits == 16 else b"".join(struct.pack("<i", value << 8)[:3] for _ in range(n))
    fmt = struct.pack("<HHIIHH", 1, channels, rate, rate * channels * bits // 8, channels * bits // 8, bits)
    return b"RIFF" + struct.pack("<I", 36 + len(body)) + b"WAVEfmt " + struct.pack("<I", 16) + fmt + b"data" + struct.pack("<I", len(body)) + body


def varlen(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    return bytes(reversed(out))


def midi(drum_key=36, bpm=BPM, num=4, melodic_channel=0, drums_channel=9, truncate=False, unbalanced=False):
    def trk(body):
        return b"MTrk" + struct.pack(">I", len(body)) + body
    us = int(60000000 / bpm)
    t0 = b"\x00\xff\x03\x04song" + b"\x00\xff\x58\x04" + bytes([num, 2, 24, 8]) + b"\x00\xff\x51\x03" + us.to_bytes(3, "big") + b"\x00\xff\x2f\x00"
    d = b"\x00\xff\x03\x05Drums" + b"\x00" + bytes([0x90 | drums_channel, drum_key, 100]) + varlen(240) + bytes([0x80 | drums_channel, drum_key, 0])
    if unbalanced:
        d = d[:-4] + b"\x00"  # quita el Note Off
    d += b"\x00\xff\x2f\x00"
    k = b"\x00\xff\x03\x04Keys" + b"\x00" + bytes([0x90 | melodic_channel, 60, 90]) + varlen(480) + bytes([0x80 | melodic_channel, 60, 0]) + b"\x00\xff\x2f\x00"
    data = b"MThd" + struct.pack(">IHHH", 6, 1, 3, 960) + trk(t0) + trk(d) + trk(k)
    return data[:-5] if truncate else data


def sha(b):
    return hashlib.sha256(b).hexdigest()


def project_zip():
    bio = io.BytesIO()
    with zipfile.ZipFile(bio, "w") as z:
        z.writestr("project.json", json.dumps({"tracks": []}))
    return bio.getvalue()


def build(files, manifest):
    bio = io.BytesIO()
    with zipfile.ZipFile(bio, "w", zipfile.ZIP_STORED) as z:
        z.writestr("manifest.json", json.dumps(manifest))
        for n, b in files.items():
            z.writestr(n, b)
    return bio.getvalue()


def good(version=2):
    """(files, manifest) de un paquete mínimo válido: batería + teclas, un stem cada una y la mezcla."""
    d, k = wav(value=1000), wav(value=500)
    mix = wav(value=1500)
    mi = midi()
    pj = project_zip()
    files = {"stems/01_Drums.wav": d, "stems/02_Keys.wav": k, "mix/song_mezcla.wav": mix, "midi/song.mid": mi, "project/song.caucesound": pj, "README.txt": b"hola"}

    def res(f, **kw):
        r = {"file": f, "sha256": sha(files[f]), "bytes": len(files[f])}
        r.update(kw)
        return r
    lanes = [{"lane": i, "name": "L%d" % i, "gmNote": 36 + i if i else 36, "midiNote": 36 + i if i else 36, "match": "exact"} for i in range(8)]
    m = {
        "format": "cauce-daw", "formatVersion": version, "generator": "test", "mode": "wet",
        "song": {"id": "p1", "name": "song", "bpm": BPM, "beatsPerBar": 4, "sampleRate": SR, "frames": FRAMES, "masterDb": 0.0},
        "stems": [res("stems/01_Drums.wav", role="track", name="Drums", trackId="t1", bitDepth=16, frames=FRAMES, offsetFrames=0, inMix=True),
                  res("stems/02_Keys.wav", role="track", name="Keys", trackId="t2", bitDepth=16, frames=FRAMES, offsetFrames=0, inMix=True)],
        "mix": res("mix/song_mezcla.wav", role="mix", bitDepth=16, frames=FRAMES, masterDb=0.0),
        "midi": res("midi/song.mid", format=1, ticksPerQuarter=960, notes=2, tracks=[
            {"trackId": "t1", "name": "Drums", "smfTrack": 1, "channel": 10, "notes": 1, "drums": True, "drumMapping": "gm",
             "laneNames": ["L%d" % i for i in range(8)], "drumMap": {"lanes": lanes}},
            {"trackId": "t2", "name": "Keys", "smfTrack": 2, "channel": 1, "notes": 1, "drums": False}]),
        "project": res("project/song.caucesound"),
    }
    if version >= 2:
        m["song"].update({"startFrame": 0, "framesPerFile": FRAMES})
        m["tracks"] = [
            {"order": 1, "trackId": "t1", "name": "Drums", "kind": "drums", "audioFiles": [{"file": "stems/01_Drums.wav", "role": "track"}]},
            {"order": 2, "trackId": "t2", "name": "Keys", "kind": "synth", "audioFiles": [{"file": "stems/02_Keys.wav", "role": "track"}]}]
    return files, m


def run(files, manifest, mutate_zip=None):
    bio = io.BytesIO(build(files, manifest))
    data = bio.getvalue()
    if mutate_zip:
        data = mutate_zip(data)
    with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as f:
        f.write(data)
        path = f.name
    try:
        return V.validate(path)
    finally:
        os.unlink(path)


def codes(rep):
    return {e["code"] for e in rep.errors}


class ValidatorTests(unittest.TestCase):
    def test_valid_v2_and_v1_are_accepted(self):
        for v in (2, 1):
            files, m = good(v)
            rep = run(files, m)
            self.assertTrue(rep.ok, (v, rep.errors))
            self.assertTrue(any("suma de 2 stems" in i for i in rep.info))

    def test_missing_file(self):
        files, m = good()
        del files["stems/02_Keys.wav"]
        self.assertIn("E-MISSING", codes(run(files, m)))

    def test_wrong_hash_and_size(self):
        files, m = good()
        m["stems"][0]["sha256"] = "0" * 64
        m["mix"]["bytes"] += 1
        self.assertTrue({"E-HASH", "E-SIZE"} <= codes(run(files, m)))

    def test_tampered_content_with_old_hash(self):
        files, m = good()
        files["stems/01_Drums.wav"] = wav(value=1001)
        self.assertIn("E-HASH", codes(run(files, m)))

    def test_dangerous_paths(self):
        for bad in ("../evil.wav", "/abs/evil.wav", "C:/evil.wav", "stems\\evil.wav", "a/./b.wav"):
            files, m = good()
            m["stems"][0]["file"] = bad
            self.assertIn("E-PATH", codes(run(files, m)), bad)

    def test_zip_slip_entry(self):
        files, m = good()
        files["../../evil.txt"] = b"x"
        rep = run(files, m)
        self.assertIn("E-PATH", codes(rep))

    def test_truncated_zip(self):
        files, m = good()
        rep = run(files, m, mutate_zip=lambda d: d[: len(d) // 2])
        self.assertIn("E-ZIP", codes(rep))

    def test_corrupt_crc(self):
        files, m = good()

        def flip(d):
            i = d.index(b"hola")
            return d[:i] + b"holb" + d[i + 4:]
        self.assertIn("E-CRC", codes(run(files, m, mutate_zip=flip)))

    def test_invalid_manifest_json_and_missing_manifest(self):
        files, m = good()
        bio = io.BytesIO()
        with zipfile.ZipFile(bio, "w") as z:
            z.writestr("manifest.json", "{no es json")
        with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as f:
            f.write(bio.getvalue())
        try:
            self.assertIn("E-MANIFEST", codes(V.validate(f.name)))
        finally:
            os.unlink(f.name)
        bio = io.BytesIO()
        with zipfile.ZipFile(bio, "w") as z:
            z.writestr("otra.txt", "x")
        with tempfile.NamedTemporaryFile(suffix=".zip", delete=False) as f:
            f.write(bio.getvalue())
        try:
            self.assertIn("E-MANIFEST", codes(V.validate(f.name)))
        finally:
            os.unlink(f.name)

    def test_invalid_metadata(self):
        files, m = good()
        m["song"]["bpm"] = "rápido"
        del m["song"]["sampleRate"]
        self.assertIn("E-MANIFEST", codes(run(files, m)))
        files, m = good()
        m["song"]["bpm"] = 9000
        self.assertIn("E-MANIFEST", codes(run(files, m)))

    def test_incompatible_versions(self):
        files, m = good()
        m["formatVersion"] = 99
        self.assertIn("E-VERSION", codes(run(files, m)))
        files, m = good()
        m["format"] = "otro-formato"
        self.assertIn("E-FORMAT", codes(run(files, m)))
        files, m = good()
        del m["formatVersion"]
        self.assertIn("E-VERSION", codes(run(files, m)))

    def test_misaligned_stems(self):
        files, m = good()
        files["stems/02_Keys.wav"] = wav(frames=FRAMES - 10, value=500)
        m["stems"][1]["sha256"], m["stems"][1]["bytes"] = sha(files["stems/02_Keys.wav"]), len(files["stems/02_Keys.wav"])
        self.assertIn("E-ALIGN", codes(run(files, m)))
        files, m = good()
        m["stems"][0]["offsetFrames"] = 100
        self.assertIn("E-ALIGN", codes(run(files, m)))
        files, m = good()
        files["stems/01_Drums.wav"] = wav(value=1000, rate=44100)
        m["stems"][0]["sha256"], m["stems"][0]["bytes"] = sha(files["stems/01_Drums.wav"]), len(files["stems/01_Drums.wav"])
        self.assertIn("E-RATE", codes(run(files, m)))

    def test_sum_does_not_match_mix(self):
        files, m = good()
        files["mix/song_mezcla.wav"] = wav(value=9000)
        m["mix"]["sha256"], m["mix"]["bytes"] = sha(files["mix/song_mezcla.wav"]), len(files["mix/song_mezcla.wav"])
        self.assertIn("E-SUM", codes(run(files, m)))

    def test_malformed_midi(self):
        for kw, why in (({"truncate": True}, "truncado"), ({"unbalanced": True}, "sin Note Off")):
            files, m = good()
            files["midi/song.mid"] = midi(**kw)
            m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
            self.assertIn("E-MIDI", codes(run(files, m)), why)
        files, m = good()
        files["midi/song.mid"] = b"esto no es midi" * 3
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-MIDI", codes(run(files, m)))

    def test_midi_tempo_and_time_signature_must_match_manifest(self):
        files, m = good()
        files["midi/song.mid"] = midi(bpm=90)
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-TEMPO", codes(run(files, m)))
        files, m = good()
        files["midi/song.mid"] = midi(num=3)
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-TEMPO", codes(run(files, m)))

    def test_drum_rules(self):
        files, m = good()
        files["midi/song.mid"] = midi(drums_channel=0)  # batería en el canal 1
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-GM", codes(run(files, m)))
        files, m = good()
        files["midi/song.mid"] = midi(drum_key=60)  # nota fuera del mapa
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-GM", codes(run(files, m)))
        files, m = good()
        files["midi/song.mid"] = midi(melodic_channel=9)  # melódica en el canal 10
        m["midi"]["sha256"], m["midi"]["bytes"] = sha(files["midi/song.mid"]), len(files["midi/song.mid"])
        self.assertIn("E-GM", codes(run(files, m)))
        files, m = good()
        m["midi"]["tracks"][0]["laneNames"][3] = ""  # defecto laneNames vacío
        self.assertIn("E-LANES", codes(run(files, m)))
        files, m = good()
        m["midi"]["tracks"][0]["drumMap"]["lanes"][2].update({"match": "unmapped", "gmNote": 60, "midiNote": 60})
        self.assertIn("E-GM", codes(run(files, m)))

    def test_stems_need_name_and_a_known_role(self):
        files, m = good()
        del m["stems"][0]["name"]
        self.assertIn("E-MANIFEST", codes(run(files, m)))
        files, m = good()
        m["stems"][1]["role"] = "inventado"
        self.assertIn("E-MANIFEST", codes(run(files, m)))

    def test_unlisted_file_is_only_a_warning(self):
        files, m = good()
        files["notas.txt"] = b"extra"
        rep = run(files, m)
        self.assertTrue(rep.ok)
        self.assertTrue(any(w["code"] == "W-EXTRA" for w in rep.warnings))

    def test_drum_lane_stem_rules(self):
        files, m = good()
        files["stems/drums/01_Drums_Kick.wav"] = wav(value=300)
        r = {"file": "stems/drums/01_Drums_Kick.wav", "sha256": sha(files["stems/drums/01_Drums_Kick.wav"]), "bytes": len(files["stems/drums/01_Drums_Kick.wav"]),
             "role": "drumLane", "name": "Drums - Kick", "bitDepth": 16, "frames": FRAMES, "offsetFrames": 0, "inMix": False, "excludeFromSum": True, "parentTrackId": "t1"}
        m["stems"].append(r)
        self.assertTrue(run(files, m).ok)
        r["inMix"] = True  # contaría dos veces en la suma
        self.assertIn("E-MANIFEST", codes(run(files, m)))

    def test_real_package_from_environment(self):
        path = os.environ.get("CAUCE_BRIDGE_ZIP")
        if not path:
            self.skipTest("define CAUCE_BRIDGE_ZIP para validar un paquete real")
        rep = V.validate(path)
        self.assertTrue(rep.ok, rep.errors)


if __name__ == "__main__":
    unittest.main(verbosity=2)
