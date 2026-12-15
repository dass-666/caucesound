#!/usr/bin/env python3
"""Pruebas del importador de referencia de Cauce Bridge (nivel 1): caso feliz y pruebas negativas.
Usa los paquetes fabricados de test_validator (sin el motor). Con CAUCE_BRIDGE_ZIP=<paquete real> prueba además ese paquete.
Ejecutar:  python3 -I tools/bridge/test_import.py
"""
import io
import json
import os
import sys
import tempfile
import unittest
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cauce_bridge_import as I  # noqa: E402
import test_validator as T  # noqa: E402


def to_file(files, m, mutate=None):
    data = T.build(files, m)
    if mutate:
        data = mutate(data)
    f = tempfile.NamedTemporaryFile(suffix=".zip", delete=False)
    f.write(data)
    f.close()
    return f.name


def imp(files, m, mutate=None, **kw):
    p = to_file(files, m, mutate)
    try:
        return I.import_package(p, **kw)
    finally:
        os.unlink(p)


def refused(files, m, mutate=None, **kw):
    try:
        imp(files, m, mutate, **kw)
    except I.ImportRefused as e:
        return e.code
    return None


def wet_package():
    """Dos pistas wet: la mezcla es la suma exacta (1000 + 500 = 1500 en 16 bits)."""
    files, m = T.good(2)
    for s in m["stems"]:
        s["volumeAndPanApplied"] = True
        s["volumeDb"], s["pan"] = -6.0, 0.5   # valores originales: NO deben aplicarse otra vez
    return files, m


class ImportTests(unittest.TestCase):
    def test_happy_path_order_origin_and_equivalent_mix(self):
        files, m = wet_package()
        session, out, cmp_ = imp(files, m)
        self.assertEqual([t["name"] for t in session["tracks"]], ["Drums", "Keys"])
        self.assertTrue(all(t["startFrame"] == 0 for t in session["tracks"]))
        self.assertEqual(session["bpm"], T.BPM)
        self.assertEqual(session["timeSignature"]["numerator"], 4)
        self.assertTrue(cmp_["matches"], cmp_)

    def test_volume_and_pan_not_applied_twice(self):
        files, m = wet_package()
        session, out, cmp_ = imp(files, m)
        for t in session["tracks"]:
            self.assertEqual((t["applyGainDb"], t["applyPan"]), (0.0, 0.0))
            self.assertEqual((t["originalVolumeDb"], t["originalPan"]), (-6.0, 0.5))

    def test_dry_package_applies_volume_and_pan_once(self):
        files, m = wet_package()
        m["mode"] = "dry"
        for s in m["stems"]:
            s["volumeAndPanApplied"] = False
        session, out, cmp_ = imp(files, m)
        self.assertTrue(all(t["applyGainDb"] == -6.0 and t["applyPan"] == 0.5 for t in session["tracks"]))
        self.assertIsNone(cmp_["matches"])  # aproximada: no se exige coincidencia

    def test_drum_lane_stems_are_not_summed(self):
        files, m = wet_package()
        lane = T.wav(value=999)
        files["stems/drums/01_Drums_Kick.wav"] = lane
        m["stems"].append({"file": "stems/drums/01_Drums_Kick.wav", "sha256": T.sha(lane), "bytes": len(lane), "role": "drumLane", "name": "Kick",
                           "trackId": "t1_l0", "parentTrackId": "t1", "bitDepth": 16, "frames": T.FRAMES, "offsetFrames": 0, "inMix": False, "excludeFromSum": True})
        session, out, cmp_ = imp(files, m)
        self.assertEqual(len(session["tracks"]), 2)
        self.assertEqual(session["ignoredDrumLaneStems"], ["stems/drums/01_Drums_Kick.wav"])
        self.assertTrue(cmp_["matches"], cmp_)

    def test_bus_return_is_kept_once(self):
        files, m = wet_package()
        files["mix/song_mezcla.wav"] = T.wav(value=1600)
        ret = T.wav(value=100)
        files["stems/03_retorno.wav"] = ret
        m["mix"]["sha256"], m["mix"]["bytes"] = T.sha(files["mix/song_mezcla.wav"]), len(files["mix/song_mezcla.wav"])
        m["stems"].append({"file": "stems/03_retorno.wav", "sha256": T.sha(ret), "bytes": len(ret), "role": "busReturn", "name": "Reverb", "trackId": "b1",
                           "bitDepth": 16, "frames": T.FRAMES, "offsetFrames": 0, "inMix": True, "volumeAndPanApplied": True, "fedBy": ["t1"]})
        m["tracks"].append({"order": 3, "trackId": "b1", "name": "Reverb", "kind": "bus", "audioFiles": [{"file": "stems/03_retorno.wav", "role": "busReturn"}]})
        session, out, cmp_ = imp(files, m)
        self.assertEqual([t["role"] for t in session["tracks"]], ["track", "track", "busReturn"])
        self.assertTrue(cmp_["matches"], cmp_)

    def test_order_follows_manifest_not_zip_order(self):
        files, m = wet_package()
        m["stems"].reverse()  # el orden de la lista de stems NO manda: manda tracks[].order
        session, _, _ = imp(files, m)
        self.assertEqual([t["name"] for t in session["tracks"]], ["Drums", "Keys"])

    # ----------------------------------------------------------------------- negativas
    def test_corrupt_stem_is_refused(self):
        files, m = wet_package()
        files["stems/01_Drums.wav"] = T.wav(value=1001)
        self.assertEqual(refused(files, m), "E-HASH")

    def test_missing_stem_is_refused(self):
        files, m = wet_package()
        del files["stems/02_Keys.wav"]
        self.assertEqual(refused(files, m), "E-MISSING")

    def test_malicious_paths_are_refused(self):
        for bad in ("../evil.wav", "/etc/evil.wav", "C:/evil.wav"):
            files, m = wet_package()
            files[bad] = b"x"
            self.assertEqual(refused(files, m), "E-PATH", bad)

    def test_manifest_pointing_outside_is_refused(self):
        files, m = wet_package()
        m["stems"][0]["file"] = "../../stems/01_Drums.wav"
        self.assertIn(refused(files, m), ("E-PATH", "E-MISSING"))

    def test_truncated_zip_is_refused(self):
        files, m = wet_package()
        self.assertIn(refused(files, m, mutate=lambda d: d[: len(d) // 2]), ("E-ZIP",))

    def test_garbage_is_refused(self):
        p = tempfile.NamedTemporaryFile(suffix=".zip", delete=False)
        p.write(b"esto no es un zip")
        p.close()
        try:
            with self.assertRaises(I.ImportRefused):
                I.import_package(p.name)
        finally:
            os.unlink(p.name)

    def test_future_version_is_refused(self):
        files, m = wet_package()
        m["formatVersion"] = 99
        self.assertEqual(refused(files, m), "E-VERSION")

    def test_oversized_package_is_refused_by_limit(self):
        files, m = wet_package()
        self.assertEqual(refused(files, m, max_total_mb=0), "E-LIMIT")

    def test_decoded_memory_limit_is_refused(self):
        files, m = wet_package()
        self.assertEqual(refused(files, m, max_decoded_mb=0), "E-LIMIT")

    def test_zip_bomb_ratio_is_refused(self):
        files, m = wet_package()
        big = b"\0" * (64 << 20)  # 64 MB de ceros comprimidos
        bio = io.BytesIO()
        with zipfile.ZipFile(bio, "w", zipfile.ZIP_DEFLATED) as z:
            z.writestr("manifest.json", json.dumps(m))
            z.writestr("relleno.bin", big)
        p = tempfile.NamedTemporaryFile(suffix=".zip", delete=False)
        p.write(bio.getvalue())
        p.close()
        try:
            with self.assertRaises(I.ImportRefused) as c:
                I.import_package(p.name)
            self.assertEqual(c.exception.code, "E-BOMB")
        finally:
            os.unlink(p.name)

    def test_misaligned_stem_is_refused(self):
        files, m = wet_package()
        short = T.wav(frames=T.FRAMES - 10)
        files["stems/02_Keys.wav"] = short
        m["stems"][1]["sha256"], m["stems"][1]["bytes"] = T.sha(short), len(short)
        self.assertIsNotNone(refused(files, m))

    @unittest.skipUnless(os.environ.get("CAUCE_BRIDGE_ZIP"), "sin CAUCE_BRIDGE_ZIP")
    def test_real_package_reconstructs(self):
        session, out, cmp_ = I.import_package(os.environ["CAUCE_BRIDGE_ZIP"])
        self.assertGreaterEqual(len(session["tracks"]), 4)
        if cmp_["matches"] is not None:
            self.assertTrue(cmp_["matches"], cmp_)


if __name__ == "__main__":
    unittest.main(verbosity=2)
