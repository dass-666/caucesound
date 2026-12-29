// MIDI estándar formato 1, 960 ticks por negra, como core/src/Smf.cpp (writeSmf).
// Pista 0: nombre, compás, tempo. Una pista por instrumento; batería en el canal 10 (índice 9) con notas General MIDI;
// melódicas en 1-9 y 11-16. Note off antes que note on en el mismo tick; sin «running status».

import { asciiText } from './drummap.js';

export const PPQ = 960;
const MELODIC_CHANNELS = [0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15];

function varLen(out, v) {
  const tmp = [v & 0x7f];
  while ((v = Math.floor(v / 128)) > 0) tmp.push((v & 0x7f) | 0x80);
  while (tmp.length) out.push(tmp.pop());
}
function meta(out, type, bytes) { varLen(out, 0); out.push(0xff, type); varLen(out, bytes.length); out.push(...bytes); }
function metaText(out, type, text) {
  const t = asciiText(text).slice(0, 120);
  meta(out, type, Array.from(t, (c) => c.charCodeAt(0)));
}
function chunk(out, id, body) {
  for (const c of id) out.push(c.charCodeAt(0));
  const n = body.length;
  out.push((n >>> 24) & 0xff, (n >>> 16) & 0xff, (n >>> 8) & 0xff, n & 0xff);
  for (let i = 0; i < body.length; i++) out.push(body[i]);
}

/**
 * song: { name, bpm, beatsPerBar }
 * tracks: [{ trackId, name, drums: bool, notes: [{ start, end, key, velocity }] (ticks a 960/negra),
 *            drumMap?: resultado de resolveDrumMap (las notas de batería llegan como carril 0..7 o nota interna 36+carril),
 *            program?: 0..127 (Program Change opcional) }]
 * Devuelve { bytes: Uint8Array, tracks: [{ trackId, name, smfTrack, channel (base 0), notes, drums }], totalNotes }.
 */
export function writeSmf(song, tracks) {
  const bodies = [];
  {
    const b = [];
    metaText(b, 0x03, song.name);
    const num = Math.min(32, Math.max(1, song.beatsPerBar | 0));
    meta(b, 0x58, [num, 2, 24, 8]);
    const us = Math.min(0xffffff, Math.max(1, Math.round(60000000 / Math.max(1, song.bpm))));
    meta(b, 0x51, [(us >> 16) & 0xff, (us >> 8) & 0xff, us & 0xff]);
    meta(b, 0x2f, []);
    bodies.push(b);
  }
  const info = [];
  let melodic = 0;
  let total = 0;
  for (const t of tracks) {
    if (!t.notes || t.notes.length === 0) continue;
    const drums = !!t.drums;
    const channel = drums ? 9 : MELODIC_CHANNELS[melodic++ % 15];
    const evs = [];
    if (!drums && Number.isInteger(t.program) && t.program >= 0 && t.program <= 127) evs.push({ tick: 0, order: -1, s: 0xc0 | channel, d1: t.program });
    for (const n of t.notes) {
      const s = Math.max(0, Math.round(n.start));
      const e = Math.max(s + 1, Math.round(n.end));
      let key = n.key | 0;
      if (drums && t.drumMap) {
        const lane = key >= 36 ? key - 36 : key; // acepta carril 0..7 o nota interna 36..43
        const l = t.drumMap.lanes[lane];
        if (l) key = l.midiNote;
      }
      key = Math.min(127, Math.max(0, key));
      const vel = Math.min(127, Math.max(1, Math.round(n.velocity ?? 100)));
      evs.push({ tick: s, order: 1, s: 0x90 | channel, d1: key, d2: vel });
      evs.push({ tick: e, order: 0, s: 0x80 | channel, d1: key, d2: 0 });
    }
    evs.forEach((e, i) => { e.i = i; });
    evs.sort((a, b) => a.tick - b.tick || a.order - b.order || a.i - b.i);
    const b = [];
    metaText(b, 0x03, t.name);
    let last = 0;
    for (const e of evs) {
      varLen(b, e.tick - last); last = e.tick;
      b.push(e.s, e.d1);
      if ((e.s & 0xf0) !== 0xc0) b.push(e.d2);
    }
    meta(b, 0x2f, []);
    bodies.push(b);
    info.push({ trackId: t.trackId, name: asciiText(t.name), smfTrack: bodies.length - 1, channel, notes: t.notes.length, drums });
    total += t.notes.length;
  }
  const out = [];
  chunk(out, 'MThd', [0, 1, (bodies.length >> 8) & 0xff, bodies.length & 0xff, (PPQ >> 8) & 0xff, PPQ & 0xff]);
  for (const b of bodies) chunk(out, 'MTrk', b);
  return { bytes: Uint8Array.from(out), tracks: info, totalNotes: total };
}
