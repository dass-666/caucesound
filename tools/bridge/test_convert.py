#!/usr/bin/env python3
"""Pruebas de cauce_bridge_convert.py (REAPER .rpp y DAWproject). Parte de paquetes fabricados por test_validator.py
(sin el motor) y, si CAUCE_BRIDGE_ZIP apunta a un paquete real, también de ése.

Lo que demuestran: el .dawproject cumple el esquema XML oficial (xmllint + Project.xsd, si xmllint está instalado), las
referencias internas se resuelven, los archivos de audio van dentro del ZIP con rutas relativas y el número de notas
coincide con el MIDI; el .rpp se lee con un analizador de terceros (si el paquete `rpp` está instalado), no contiene rutas
absolutas y cada FILE existe junto al proyecto. Lo que NO demuestran: que REAPER, Bitwig, Studio One o Cubase lo abran.
Ejecutar:  python3 -I tools/bridge/test_convert.py
"""
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cauce_bridge_convert as C  # noqa: E402
import cauce_bridge_validate as V  # noqa: E402
import test_validator as T  # noqa: E402

XSD = os.path.join(HERE, "third_party", "dawproject", "Project.xsd")
META_XSD = os.path.join(HERE, "third_party", "dawproject", "MetaData.xsd")


def package(version=2, mutate=None):
    files, m = T.good(version)
    if mutate:
        mutate(files, m)
    path = tempfile.mktemp(suffix=".zip")
    with open(path, "wb") as f:
        f.write(T.build(files, m))
    return path


class ConvertTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.tmp, ignore_errors=True)

    # ---------------------------------------------------------------- DAWproject
    def dawproject(self, path, **kw):
        zf, m = C.load(path)
        self.count = getattr(self, "count", 0) + 1
        out = os.path.join(self.tmp, "o%d.dawproject" % self.count)
        C.write_dawproject(zf, m, out, **kw)
        return m, zipfile.ZipFile(out)

    def test_dawproject_matches_official_schema(self):
        if not shutil.which("xmllint"):
            self.skipTest("xmllint no está instalado")
        for path in (package(2), package(1)):
            m, z = self.dawproject(path)
            for name, xsd in (("project.xml", XSD), ("metadata.xml", META_XSD)):
                p = os.path.join(self.tmp, name)
                open(p, "wb").write(z.read(name))
                r = subprocess.run(["xmllint", "--noout", "--schema", xsd, p], capture_output=True, text=True)
                self.assertEqual(r.returncode, 0, r.stderr)

    def test_dawproject_content(self):
        from xml.etree import ElementTree as ET
        m, z = self.dawproject(package(2))
        root = ET.fromstring(z.read("project.xml"))
        self.assertEqual(root.tag, "Project")
        self.assertEqual(root.find("Transport/Tempo").attrib, {"unit": "bpm", "value": "120.0"})
        ts = root.find("Transport/TimeSignature")
        self.assertEqual((ts.get("numerator"), ts.get("denominator")), ("4", "4"))
        tracks = root.findall("Structure/Track")
        self.assertEqual(len(tracks), 2 + 2 + 1)  # 2 de audio, 2 de notas (batería, teclas), master
        self.assertEqual([t.get("name") for t in tracks[:2]], ["Drums", "Keys"])
        ids = [e.get("id") for e in root.iter() if e.get("id")]
        self.assertEqual(len(ids), len(set(ids)), "ids repetidos")
        # modo con efectos: el audio ya lleva fader y panorama, así que el canal va a 0 dB y centrado
        for t in tracks[:2]:
            self.assertEqual(t.find("Channel/Volume").get("value"), "1.0")
            self.assertEqual(t.find("Channel/Pan").get("value"), "0.5")
        # audio dentro del ZIP, ruta relativa
        for a in root.iter("Audio"):
            p = a.find("File").get("path")
            self.assertFalse(os.path.isabs(p) or ".." in p or ":" in p)
            self.assertIn(p, z.namelist())
            self.assertEqual(a.get("sampleRate"), str(T.SR))
            self.assertAlmostEqual(float(a.get("duration")), T.FRAMES / T.SR, places=6)
        # notas: las del MIDI, en beats y con velocity normalizada
        notes = list(root.iter("Note"))
        self.assertEqual(len(notes), 2)
        drum = [n for n in notes if n.get("channel") == "9"][0]
        self.assertEqual((drum.get("key"), drum.get("time"), drum.get("duration")), ("36", "0.0", "0.25"))
        self.assertAlmostEqual(float(drum.get("vel")), 100 / 127.0, places=4)
        self.assertEqual(root.find("Arrangement/Lanes").get("timeUnit"), "beats")

    def test_dawproject_dry_keeps_original_volume_and_pan_and_mutes_not_in_mix(self):
        from xml.etree import ElementTree as ET

        def dry(files, m):
            m["mode"] = "dry"
            for s in m["stems"]:
                s["volumeAndPanApplied"] = False
            m["stems"][0].update({"volumeDb": -6.0, "pan": 0.5})
            m["stems"][1]["inMix"] = False
        m, z = self.dawproject(package(2, dry))
        root = ET.fromstring(z.read("project.xml"))
        t0, t1 = root.findall("Structure/Track")[:2]
        self.assertAlmostEqual(float(t0.find("Channel/Volume").get("value")), 10 ** (-6 / 20.0), places=6)
        self.assertEqual(t0.find("Channel/Pan").get("value"), "0.75")
        self.assertEqual(t1.find("Channel/Mute").get("value"), "true")

    def test_dawproject_drum_lanes_only_when_asked(self):
        def add(files, m):
            files["stems/drums/01_Drums_Kick.wav"] = T.wav(value=300)
            m["stems"].append({"file": "stems/drums/01_Drums_Kick.wav", "sha256": T.sha(files["stems/drums/01_Drums_Kick.wav"]), "bytes": len(files["stems/drums/01_Drums_Kick.wav"]),
                               "role": "drumLane", "name": "Drums - Kick", "bitDepth": 16, "frames": T.FRAMES, "offsetFrames": 0, "inMix": False, "excludeFromSum": True, "parentTrackId": "t1"})
        _, a = self.dawproject(package(2, add))
        _, b = self.dawproject(package(2, add), drum_lanes=True)
        self.assertEqual(a.read("project.xml").count(b"<Audio "), 2)
        self.assertEqual(b.read("project.xml").count(b"<Audio "), 3)

    # ---------------------------------------------------------------- REAPER
    def test_reaper_project_is_portable_and_complete(self):
        zf, m = C.load(package(2))
        folder = os.path.join(self.tmp, "r")
        path, n = C.write_reaper(zf, m, folder)
        text = open(path, encoding="utf-8").read()
        self.assertEqual(n, 2 + 1 + 2)  # 2 de audio, mezcla de referencia, 2 de MIDI
        self.assertIn("TEMPO 120.0 4 4", text)
        self.assertIn("SAMPLERATE 8000 0 0", text)
        files = re.findall(r'FILE "([^"]+)"', text)
        self.assertEqual(len(files), 3)
        for f in files:
            self.assertFalse(os.path.isabs(f) or ".." in f or ":" in f or "\\" in f, f)
            self.assertTrue(os.path.exists(os.path.join(folder, *f.split("/"))), f)
        self.assertEqual(len(re.findall(r"^\s+E \d+ [0-9a-f]{2} [0-9a-f]{2} [0-9a-f]{2}$", text, re.M)), 4)  # 2 notas = 4 eventos
        self.assertIn("E 0 99 24 64", text)  # Note On, canal 10, nota 36, velocity 100
        self.assertIn("E 240 89 24 00", text)  # Note Off 240 ticks después
        self.assertIn("MUTESOLO 1 0 0", text)  # la mezcla de referencia va silenciada
        try:
            import rpp
        except ImportError:
            return
        proj = rpp.loads(text)
        self.assertEqual(proj.tag, "REAPER_PROJECT")
        self.assertEqual(len(proj.findall("TRACK")), n)
        self.assertEqual([float(proj.find("TEMPO")[1]), int(proj.find("TEMPO")[2])], [120.0, 4])
        midi_sources = [t.find("ITEM").find("SOURCE") for t in proj.findall("TRACK") if t.find("ITEM").find("SOURCE").attrib == ["MIDI"]]
        self.assertEqual(len(midi_sources), 2)

    def test_conversion_refuses_invalid_packages(self):
        def tamper(files, m):
            m["stems"][0]["sha256"] = "0" * 64
        with self.assertRaises(SystemExit):
            C.load(package(2, tamper))

    def test_real_package_from_environment(self):
        path = os.environ.get("CAUCE_BRIDGE_ZIP")
        if not path:
            self.skipTest("define CAUCE_BRIDGE_ZIP para convertir un paquete real")
        zf, m = C.load(path)
        C.write_reaper(zf, m, os.path.join(self.tmp, "real"), drum_lanes=True)
        out = os.path.join(self.tmp, "real.dawproject")
        C.write_dawproject(zf, m, out, drum_lanes=True)
        if shutil.which("xmllint"):
            z = zipfile.ZipFile(out)
            p = os.path.join(self.tmp, "p.xml")
            open(p, "wb").write(z.read("project.xml"))
            r = subprocess.run(["xmllint", "--noout", "--schema", XSD, p], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
