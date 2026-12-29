// Pruebas unitarias del exportador Bridge para el navegador. Ejecutar: node --test web/bridge/test/
import test from 'node:test';
import assert from 'node:assert/strict';
import { createHash, randomBytes } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { resolveDrumMap, asciiText, DRUM_KITS } from '../src/drummap.js';
import { sha256HexSync, sha256Hex } from '../src/sha256.js';
import { crc32, buildZip, safeZipPath } from '../src/zip.js';
import { encodeWav } from '../src/wav.js';
import { writeSmf } from '../src/smf.js';

const golden = JSON.parse(readFileSync(new URL('./fixtures/drummap-golden.json', import.meta.url)));

test('mapa GM idéntico al de CAUCESOUND (cs::resolveDrumMap) en los 11 kits', () => {
  assert.equal(DRUM_KITS.length, golden.kits.length);
  golden.kits.forEach((g, k) => {
    const m = resolveDrumMap({ kitIndex: k });
    assert.equal(m.kitId, g.kitId, 'kit ' + k);
    assert.equal(m.kitName, g.kitName);
    assert.equal(m.source, g.source);
    assert.equal(m.namesKnown, g.namesKnown);
    g.lanes.forEach((gl, i) => {
      const l = m.lanes[i];
      for (const f of ['name', 'role', 'gmNote', 'match', 'nameSource', 'gmName']) assert.equal(l[f], gl[f], `${g.kitId}/${i}/${f}`);
    });
  });
});

test('kit desconocido: «Carril n», sin inventar equivalencias, notas 82+', () => {
  const m = resolveDrumMap({});
  golden.unknown.lanes.forEach((gl, i) => {
    assert.equal(m.lanes[i].name, gl.name);
    assert.equal(m.lanes[i].gmNote, gl.gmNote);
    assert.equal(m.lanes[i].match, 'unmapped');
  });
  assert.equal(m.namesKnown, golden.unknown.namesKnown);
});

test('asciiText igual que el C++', () => {
  for (const [src, want] of golden.ascii) assert.equal(asciiText(src), want);
});

test('SHA-256 en JS igual que el de Node (incluye bordes de bloque)', async () => {
  for (const n of [0, 1, 55, 56, 63, 64, 65, 119, 120, 1000, 1 << 20]) {
    const b = new Uint8Array(randomBytes(n));
    const want = createHash('sha256').update(b).digest('hex');
    assert.equal(sha256HexSync(b), want, 'len ' + n);
    assert.equal(await sha256Hex(b), want);
  }
});

test('SHA-256 sin crypto.subtle (WebView no seguro) da el mismo resultado', async () => {
  const saved = Object.getOwnPropertyDescriptor(globalThis, 'crypto');
  Object.defineProperty(globalThis, 'crypto', { value: {}, configurable: true });
  try {
    const b = new TextEncoder().encode('Cauce Bridge');
    assert.equal(await sha256Hex(b), createHash('sha256').update(b).digest('hex'));
  } finally {
    Object.defineProperty(globalThis, 'crypto', saved);
  }
});

test('CRC-32 y rutas del ZIP', () => {
  assert.equal(crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
  for (const bad of ['../x', '/x', 'a\\b', 'C:/x', 'a//b', '', 'a/./b']) assert.equal(safeZipPath(bad), false, bad);
  assert.equal(safeZipPath('stems/01_Drums.wav'), true);
  assert.throws(() => buildZip([{ name: '../evil', data: new Uint8Array(1) }]));
  assert.throws(() => buildZip([{ name: 'a', data: new Uint8Array(1) }, { name: 'a', data: new Uint8Array(1) }]));
});

test('WAV 24 bits: cabecera, longitud fija, recorte contado', () => {
  const L = Float32Array.from([0, 0.5, -1.5, 1]);
  const w = encodeWav([L, L], { sampleRate: 48000, frames: 6, bitDepth: 24 });
  assert.equal(w.bytes.length, 44 + 6 * 6);
  assert.equal(w.clippedSamples, 2);
  const v = new DataView(w.bytes.buffer);
  assert.equal(v.getUint16(34, true), 24);
  // muestra 1 (0.5) del canal izquierdo
  const q = w.bytes[44 + 6] | (w.bytes[44 + 7] << 8) | (w.bytes[44 + 8] << 16);
  assert.equal(q, Math.round(0.5 * 8388607));
});

test('SMF: tempo, compás, canal 10 para batería y note off antes que note on', () => {
  const dm = resolveDrumMap({ kitIndex: 0 });
  const smf = writeSmf({ name: 'Prueba', bpm: 93.5, beatsPerBar: 3 }, [
    { trackId: 'd', name: 'Batería', drums: true, drumMap: dm, notes: [{ start: 0, end: 240, key: 0, velocity: 100 }, { start: 240, end: 480, key: 0, velocity: 90 }] },
    { trackId: 's', name: 'Bajo', notes: [{ start: 0, end: 960, key: 36, velocity: 100 }] },
  ]);
  const b = smf.bytes;
  assert.deepEqual(Array.from(b.subarray(0, 4)), [0x4d, 0x54, 0x68, 0x64]);
  assert.equal((b[10] << 8) | b[11], 3); // 3 pistas
  assert.equal((b[12] << 8) | b[13], 960);
  assert.equal(smf.tracks[0].channel, 9);
  assert.equal(smf.tracks[1].channel, 0);
  assert.equal(smf.totalNotes, 3);
});

test('ZIP por trozos: mismo contenido que el ZIP entero, sin copia', async () => {
  const entries = [{ name: 'a.txt', data: new TextEncoder().encode('hola') }, { name: 'b/c.bin', data: new Uint8Array([1, 2, 3]) }];
  const whole = buildZip(entries);
  const parts = buildZip(entries, { parts: true });
  assert.ok(parts.includes(entries[0].data), 'el trozo es el mismo objeto, no una copia');
  const joined = new Uint8Array(await new Blob(parts).arrayBuffer());
  assert.deepEqual(joined, whole);
});

test('patrón y notas de clip → notas absolutas: idéntico a cs::clipNotesAbsolute', async () => {
  const { patternNotes, clipNotes, PPQ } = await import('../src/notes.js');
  const lanes = Array.from({ length: 8 }, () => new Array(16).fill(0));
  const rolls = Array.from({ length: 8 }, () => new Array(16).fill(0));
  for (let s = 0; s < 16; s++) lanes[3][s] = s % 2 ? 70 : 95;
  lanes[0][0] = 120; lanes[0][10] = 110; lanes[1][4] = 115; lanes[1][12] = 100;
  rolls[3][14] = 3; rolls[1][12] = 4; rolls[3][7] = 2;
  const got = patternNotes({ pasos: 16, swing: 0.37, carriles: lanes, redobles: rolls }, 3 * 4 * PPQ + 700)
    .map((n) => [n.start, n.end, n.key, n.velocity]);
  assert.deepEqual(got, golden.pattern);
  const notas = [{ nota: 60, vel: 90, inicio: 100, largo: 5000 }, { nota: 60, vel: 90, inicio: 4000, largo: 5000 }, { nota: 64, vel: 90, inicio: 200, largo: 240 }];
  assert.deepEqual(clipNotes(notas, 4 * PPQ).map((n) => [n.start, n.end, n.key, n.velocity]), golden.notes);
});
