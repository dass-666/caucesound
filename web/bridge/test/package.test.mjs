// Prueba de extremo a extremo: canción sintética → paquete → validador y importador de referencia de CAUCESOUND
// (tools/bridge/*.py). Así el paquete web se juzga con el mismo código que el de Android.
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, writeFileSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { buildBridgePackage } from '../src/package.js';

const ROOT = fileURLToPath(new URL('../../../', import.meta.url));
const VALIDATE = join(ROOT, 'tools/bridge/cauce_bridge_validate.py');
const IMPORT = join(ROOT, 'tools/bridge/cauce_bridge_import.py');

const SR = 48000;
const BPM = 140;
const spb = (60 / BPM) * SR; // frames por negra

function sine(frames, freq, amp, startFrame = 0, lenFrames = frames) {
  const x = new Float32Array(frames);
  for (let i = startFrame; i < Math.min(frames, startFrame + lenFrames); i++) x[i] = amp * Math.sin((2 * Math.PI * freq * (i - startFrame)) / SR);
  return x;
}
function pan(mono, p, gainDb) {
  const g = Math.pow(10, gainDb / 20);
  const a = ((p + 1) * Math.PI) / 4;
  const L = new Float32Array(mono.length), R = new Float32Array(mono.length);
  for (let i = 0; i < mono.length; i++) { L[i] = mono[i] * g * Math.cos(a); R[i] = mono[i] * g * Math.sin(a); }
  return [L, R];
}

/** Canción de 4 compases: batería (kick+snare+hat por carriles), bajo, voz grabada, bus de reverb con retorno. */
function song({ drumLanes = true } = {}) {
  const frames = Math.round(16 * spb);
  const drumNotes = [];
  const lanes = Array.from({ length: 8 }, () => new Float32Array(frames));
  for (let beat = 0; beat < 16; beat++) {
    const hit = (lane, f, amp) => {
      drumNotes.push({ startBeat: beat, lengthBeats: 0.25, key: lane, velocity: 110 });
      const s = Math.round(beat * spb);
      for (let i = 0; i < 2400 && s + i < frames; i++) lanes[lane][s + i] += amp * Math.sin((2 * Math.PI * f * i) / SR) * Math.exp(-i / 600);
    };
    if (beat % 2 === 0) hit(0, 55, 0.6); else hit(1, 200, 0.4);
    hit(3, 6000, 0.1);
  }
  const drumMono = new Float32Array(frames);
  for (const l of lanes) for (let i = 0; i < frames; i++) drumMono[i] += l[i];
  const bassNotes = [0, 4, 8, 12].map((b) => ({ startBeat: b, lengthBeats: 3.5, key: 36 + (b % 8 === 0 ? 0 : 5), velocity: 100 }));
  const bass = sine(frames, 65.4, 0.3);
  const vox = sine(frames, 220, 0.2, Math.round(4 * spb), Math.round(8 * spb));
  const reverbReturn = sine(frames + 9600, 330, 0.02); // cola más larga que el resto
  const tracks = [
    { trackId: 'trk_drums', name: 'Batería', kind: 'drums', volumeDb: -3, pan: 0, color: '#3B82F6', instrument: { type: 'cs.drums', kitIndex: 5 },
      inserts: [{ id: 'fx1', type: 'cauce.comp', bypass: false }], sends: [{ busId: 'bus_rev', level: 0.1 }],
      audio: pan(drumMono, 0, -3), notes: drumNotes, clips: 4,
      drumLanes: drumLanes ? lanes.map((l) => [l, l]) : undefined },
    { trackId: 'trk_bass', name: '808 Bajo', kind: 'synth', volumeDb: -5, pan: 0, instrument: { type: 'cs.synth', preset: 'cauce_808' },
      audio: pan(bass, 0, -5), notes: bassNotes, gmProgram: 38 },
    { trackId: 'trk_vox', name: 'Voz · toma 1', kind: 'audio', volumeDb: 0, pan: -0.3, audio: pan(vox, -0.3, 0),
      inserts: [{ id: 'fx2', type: 'thaw', bypass: false }, { id: 'fx3', type: 'cauce.eq', bypass: true }], sends: [{ busId: 'bus_rev', level: 0.3 }] },
    { trackId: 'trk_empty', name: 'Vacía', kind: 'audio' },
    { trackId: 'bus_rev', name: 'Reverb', kind: 'bus', inserts: [{ id: 'fx4', type: 'blizzard', bypass: false }], audio: [reverbReturn, reverbReturn] },
  ];
  return { song: { id: 'prj_test', name: 'Prueba Bridge Web', bpm: BPM, beatsPerBar: 4, sampleRate: SR, masterDb: -1 }, tracks };
}

function python(args) {
  const r = spawnSync('python3', ['-I', ...args], { encoding: 'utf8' });
  return { code: r.status, out: (r.stdout || '') + (r.stderr || '') };
}
function writeTmp(name, bytes) {
  const dir = mkdtempSync(join(tmpdir(), 'bridge-web-'));
  const p = join(dir, name);
  writeFileSync(p, bytes);
  return { dir, p };
}

test('paquete con efectos, 24 bits, piezas de batería: VÁLIDO para el validador de CAUCESOUND', async () => {
  const s = song();
  const { zip, manifest, fileName } = await buildBridgePackage({ ...s, mode: 'wet', bitDepth: 24, parts: { drumStems: true }, createdUtc: '2026-12-29T00:00:00Z' });
  assert.equal(fileName, 'Prueba_Bridge_Web-cauce-daw.zip');
  const { p } = writeTmp(fileName, zip);
  const v = python([VALIDATE, p, '--json']);
  const rep = JSON.parse(v.out);
  assert.deepEqual(rep.errors, [], v.out);
  assert.equal(rep.ok, true);
  assert.equal(manifest.formatVersion, 2);
  assert.equal(manifest.stems.filter((x) => x.role === 'busReturn').length, 1);
  assert.ok(manifest.stems.filter((x) => x.role === 'drumLane').length >= 3);
  assert.deepEqual(manifest.skipped.map((x) => x.trackId), ['trk_empty']);
  const drum = manifest.midi.tracks.find((t) => t.drums);
  assert.equal(drum.channel, 10);
  assert.equal(drum.laneNames.length, 8);
  // La cola de la reverb (más larga) define la duración común de todos los WAV.
  assert.ok(manifest.song.frames > manifest.song.contentFrames);
  assert.ok(rep.info.some((i) => /suma de \d+ stems/.test(i)), 'el validador hizo la prueba de suma');
});

test('el importador de referencia reconstruye la mezcla del paquete web', async () => {
  const s = song({ drumLanes: false });
  const { zip, fileName } = await buildBridgePackage({ ...s, mode: 'wet', bitDepth: 24 });
  const { dir, p } = writeTmp(fileName, zip);
  const r = python([IMPORT, p, '--out', join(dir, 'out')]);
  assert.equal(r.code, 0, r.out);
  const cmp = JSON.parse(readFileSync(join(dir, 'out', 'compare.json'), 'utf8'));
  assert.equal(cmp.matches, true, JSON.stringify(cmp));
  assert.ok(cmp.maxAbsDiff < cmp.tolerance);
  // Lector MIDI de terceros (mido) con su propia tabla GM; 77 = mido no instalado (se omite, no se da por buena).
  const m = python([join(ROOT, 'tools/bridge/check_midi_external.py'), p]);
  if (m.code === 77) test.skip?.('mido no instalado');
  else assert.equal(m.code, 0, m.out);
});

test('modo sin efectos, 16 bits, mezcla entregada por el estudio: VÁLIDO', async () => {
  const s = song({ drumLanes: false });
  const frames = Math.round(16 * spb);
  const mix = [new Float32Array(frames).fill(0.01), new Float32Array(frames).fill(0.01)];
  const { zip, manifest } = await buildBridgePackage({ ...s, mode: 'dry', bitDepth: 16, mix });
  const { p } = writeTmp('dry.zip', zip);
  const rep = JSON.parse(python([VALIDATE, p, '--json']).out);
  assert.deepEqual(rep.errors, []);
  assert.equal(manifest.stems.some((x) => x.role === 'busReturn'), false);
  assert.equal(manifest.stems.every((x) => x.volumeAndPanApplied === false), true);
  const vox = manifest.stems.find((x) => x.trackId === 'trk_vox');
  assert.deepEqual(vox.insertsNotApplied, ['thaw']);
});

test('un archivo alterado dentro del ZIP lo rechaza el validador (E-HASH)', async () => {
  const { zip } = await buildBridgePackage({ ...song({ drumLanes: false }), mode: 'wet' });
  // Cambiar un byte de audio del primer WAV (después de la cabecera local y del nombre) sin tocar el CRC: E-CRC o E-HASH.
  const bad = zip.slice();
  bad[30 + 'stems/01_Bateria.wav'.length + 100] ^= 0xff;
  const { p } = writeTmp('bad.zip', bad);
  const rep = JSON.parse(python([VALIDATE, p, '--json']).out);
  assert.equal(rep.ok, false);
  assert.ok(rep.errors.some((e) => e.code === 'E-CRC' || e.code === 'E-HASH'));
});

test('mismo contenido → mismo ZIP byte a byte (salida reproducible)', async () => {
  const a = await buildBridgePackage({ ...song({ drumLanes: false }), createdUtc: '2026-12-29T00:00:00Z' });
  const b = await buildBridgePackage({ ...song({ drumLanes: false }), createdUtc: '2026-12-29T00:00:00Z' });
  assert.deepEqual(a.zip, b.zip);
});

test('entradas inválidas se rechazan con un mensaje claro', async () => {
  await assert.rejects(buildBridgePackage({ song: { name: 'x', bpm: 10, sampleRate: SR }, tracks: [] }), /bpm/);
  await assert.rejects(buildBridgePackage({ song: { name: 'x', bpm: 120, sampleRate: SR }, tracks: [{ trackId: 'a' }, { trackId: 'a' }] }), /repetido/);
});

test('audio por función (de uno en uno): mismo paquete que con buffers', async () => {
  const s = song({ drumLanes: false });
  const frames = Math.round(16 * spb) + 9600;
  const mixL = new Float32Array(frames), mixR = new Float32Array(frames);
  for (const t of s.tracks) if (t.audio) for (let i = 0; i < t.audio[0].length; i++) { mixL[i] += t.audio[0][i] * Math.pow(10, -1 / 20); mixR[i] += t.audio[1][i] * Math.pow(10, -1 / 20); }
  const opts = { createdUtc: '2026-12-29T00:00:00Z', mix: [mixL, mixR] };
  const eager = await buildBridgePackage({ ...s, ...opts });
  let llamadas = 0;
  const lazyTracks = s.tracks.map((t) => ({ ...t, audio: async () => { llamadas++; return t.audio ?? null; } }));
  const lazy = await buildBridgePackage({ ...s, tracks: lazyTracks, ...opts });
  assert.equal(llamadas, 5);
  assert.deepEqual(lazy.manifest.stems.map((x) => x.sha256), eager.manifest.stems.map((x) => x.sha256));
  assert.deepEqual(lazy.manifest.skipped, eager.manifest.skipped);
  const { p } = writeTmp('lazy.zip', lazy.zip);
  assert.deepEqual(JSON.parse(python([VALIDATE, p, '--json']).out).errors, []);
  await assert.rejects(buildBridgePackage({ ...s, tracks: lazyTracks }), /mezcla/);
});
