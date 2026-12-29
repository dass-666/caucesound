// Cauce Bridge v2 (formatVersion 2) para el navegador: arma el mismo paquete que Session::exportDaw de CAUCESOUND
// a partir de audio ya renderizado y notas. Especificación: docs/CAUCE_BRIDGE_SPEC.md. Juez: tools/bridge/cauce_bridge_validate.py.
//
// No renderiza nada: el estudio que lo llama (FrostBitten) entrega el audio de cada pista con su render sin conexión,
// que ya es idéntico al de reproducción. Así este módulo no depende del motor de audio de ningún estudio.

import { buildZip } from './zip.js';
import { sha256Hex } from './sha256.js';
import { encodeWav, lastAudibleFrame } from './wav.js';
import { writeSmf, PPQ } from './smf.js';
import { resolveDrumMap, asciiText, DRUM_BASE_NOTE } from './drummap.js';

export const BRIDGE_FORMAT_VERSION = 2;
export const GENERATOR_VERSION = 'web-bridge.1';

const NOT_TRANSLATED = [
  'Los instrumentos del estudio (Cauce Synth, Cauce Drums, Sampler) no existen en otros programas: el MIDI lleva las notas y los stems llevan su sonido ya renderizado.',
  'Los efectos no se convierten en plugins del DAW: van aplicados en los stems (modo con efectos) o listados como no aplicados (modo sin efectos).',
  'No hay automatizaciones, cambios de tempo ni compases distintos de x/4.',
];

/** Nombre de archivo ASCII seguro: «Melodía 2» → «Melodia_2». */
export function fileSafe(name, fallback = 'pista') {
  const s = asciiText(name).replace(/[^A-Za-z0-9._-]+/g, '_').replace(/_+/g, '_').replace(/^[_.]+|[_.]+$/g, '');
  return (s || fallback).slice(0, 60);
}
const pad2 = (n) => String(n).padStart(2, '0');

function toTicks(n, bpm, sampleRate) {
  // Admite ticks (start/end), negras (startBeat/lengthBeats) o segundos (startSec/lengthSec).
  if (Number.isFinite(n.start)) return { start: n.start, end: Number.isFinite(n.end) ? n.end : n.start + (n.length ?? PPQ / 4) };
  if (Number.isFinite(n.startBeat)) return { start: n.startBeat * PPQ, end: (n.startBeat + (n.lengthBeats ?? 0.25)) * PPQ };
  if (Number.isFinite(n.startSec)) {
    const k = (bpm / 60) * PPQ;
    return { start: n.startSec * k, end: (n.startSec + (n.lengthSec ?? 0.1)) * k };
  }
  throw new Error('nota sin posición (start, startBeat o startSec)');
}

/**
 * Arma el paquete. Todo lo que no se pasa sale como null o lista vacía, como en el exportador C++.
 *
 * input = {
 *   song: { id, name, bpm, beatsPerBar = 4, sampleRate, masterDb = 0, createdAtMs?, modifiedAtMs?, projectFormatVersion? },
 *   mode: 'wet' | 'dry',                       // con efectos (fader/paneo aplicados) o sin efectos (0 dB, centro)
 *   bitDepth: 16 | 24 | 32,                     // 24 por defecto
 *   tracks: [{
 *     trackId, name, kind: 'audio'|'synth'|'drums'|'bus', volumeDb, pan, muted, solo, color,
 *     instrument?: { type, preset, kitIndex?, kitId?, kitName?, laneNames? },
 *     inserts?: [{ id, type, bypass }], sends?: [{ busId, level }],
 *     audio?: [Float32Array, Float32Array] | async () => [L, R] | null,  // stem renderizado (en wet: con fader/paneo/efectos; un bus: su retorno)
 *     inMix?: boolean,                           // por defecto: no silenciado (y, si hay solo, solo los que tienen solo)
 *     notes?: [{ start,end | startBeat,lengthBeats | startSec,lengthSec, key, velocity }],  // batería: key = carril 0..7
 *     drumLanes?: [ [Float32Array, Float32Array] | null ] (8),  // opcional: piezas de batería sueltas
 *     clips?: number, gmProgram?: number,
 *   }],
 *   mix?: [Float32Array, Float32Array],          // mezcla con master aplicado. Si falta: suma de stems en la mezcla × master
 *   project?: { file: 'project/x.fbstudio', bytes: Uint8Array, formatVersion },  // proyecto original opcional
 *   parts?: { stems, mix, midi, project, drumStems } (todos true salvo drumStems),
 *   trimTail?: true,                             // recorta la cola común en −100 dB + 0,25 s
 *   generator?: 'FrostBitten Studio', generatorVersion?, createdUtc?,
 *   output?: 'bytes' | 'parts' | 'blob',          // en el teléfono usar 'blob': no duplica el paquete en memoria
 * }
 * Devuelve Promise<{ zip | parts | blob, manifest, fileName }>.
 */
export async function buildBridgePackage(input) {
  const song = input.song || {};
  const mode = input.mode === 'dry' ? 'dry' : 'wet';
  const bitDepth = input.bitDepth || 24;
  const parts = { stems: true, mix: true, midi: true, project: true, drumStems: false, ...(input.parts || {}) };
  const sampleRate = song.sampleRate | 0;
  const bpm = Number(song.bpm);
  const beatsPerBar = (song.beatsPerBar ?? 4) | 0;
  if (!(sampleRate >= 8000 && sampleRate <= 384000)) throw new Error('sampleRate fuera de rango');
  if (!(bpm >= 20 && bpm <= 400)) throw new Error('bpm fuera de rango (20 a 400)');
  if (!(beatsPerBar >= 1 && beatsPerBar <= 32)) throw new Error('beatsPerBar fuera de rango');
  const masterDb = Number(song.masterDb ?? 0);
  const master = Math.pow(10, masterDb / 20);
  const tracks = input.tracks || [];
  const ids = new Set();
  for (const t of tracks) {
    if (!t.trackId) throw new Error('toda pista necesita trackId');
    if (ids.has(t.trackId)) throw new Error('trackId repetido: ' + t.trackId);
    ids.add(t.trackId);
  }
  const anySolo = tracks.some((t) => t.solo && t.kind !== 'bus');
  const inMixOf = (t) => (typeof t.inMix === 'boolean' ? t.inMix : !t.muted && (t.kind === 'bus' || !anySolo || t.solo));
  const hasAudio = (t) => typeof t.audio === 'function' || (Array.isArray(t.audio) && t.audio[0] && t.audio[0].length > 0);
  // audio puede ser una función async que devuelve [L, R] (o null): se llama de una en una al escribir los stems y su
  // resultado se suelta enseguida. Así un estudio en el teléfono no necesita tener todos los stems en memoria a la vez.
  const lazy = tracks.some((t) => typeof t.audio === 'function');
  if (lazy && !input.mix) throw new Error('con audio por función hace falta la mezcla (mix) para fijar la duración');

  // Duración común: el más largo de todos los buffers, recortado en la cola común (−100 dB + 0,25 s).
  const allBuffers = [];
  for (const t of tracks) {
    if (Array.isArray(t.audio) && hasAudio(t)) allBuffers.push(t.audio);
    for (const d of t.drumLanes || []) if (d) allBuffers.push(d);
  }
  if (input.mix) allBuffers.push(input.mix);
  let frames = 0;
  for (const b of allBuffers) for (const ch of b) if (ch && ch.length > frames) frames = ch.length;
  // contentFrames: fin de la última nota o del último sonido sin la cola.
  let contentFrames = Number.isFinite(song.contentFrames) ? song.contentFrames : 0;
  for (const t of tracks) for (const n of t.notes || []) {
    const { end } = toTicks(n, bpm, sampleRate);
    contentFrames = Math.max(contentFrames, Math.ceil(end * 60 * sampleRate / (bpm * PPQ)));
  }
  if (input.trimTail !== false && frames > 0) {
    const last = lastAudibleFrame(allBuffers, -100);
    const cut = Math.max(last + 1 + Math.round(0.25 * sampleRate), Math.min(contentFrames, frames));
    frames = Math.min(frames, Math.max(1, cut));
  }
  if (frames <= 0) frames = Math.max(1, contentFrames, Math.round(sampleRate * 0.25));
  contentFrames = Math.min(contentFrames || frames, frames);

  const entries = [];
  const add = async (file, bytes) => {
    entries.push({ name: file, data: bytes });
    return { file, sha256: await sha256Hex(bytes), bytes: bytes.length };
  };
  const stems = [];
  const skipped = [];
  const manifestTracks = [];
  const audioFilesOf = new Map();
  let clippedTotal = 0;

  // Stems por pista y retornos de bus.
  let n = 0;
  for (const t of tracks) {
    n++;
    if (!parts.stems) break;
    if (t.kind === 'bus' && mode === 'dry') { skipped.push({ trackId: t.trackId, name: t.name, reason: 'bus sin efectos en modo seco' }); continue; }
    const chs = typeof t.audio === 'function' ? await t.audio() : (hasAudio(t) ? t.audio : null);
    if (!chs || !chs[0] || !chs[0].length || (typeof t.audio === 'function' && lastAudibleFrame([chs], -100) < 0)) {
      skipped.push({ trackId: t.trackId, name: t.name, reason: t.kind === 'bus' ? 'bus sin envíos' : 'pista vacía' });
      continue;
    }
    const isBus = t.kind === 'bus';
    const file = `stems/${pad2(n)}_${isBus ? 'retorno_' : ''}${fileSafe(t.name)}.wav`;
    const w = encodeWav(chs, { sampleRate, frames, bitDepth });
    clippedTotal += w.clippedSamples;
    const types = (t.inserts || []).filter((i) => !i.bypass).map((i) => i.type);
    const res = await add(file, w.bytes);
    const stem = {
      ...res, role: isBus ? 'busReturn' : 'track', name: t.name, trackId: t.trackId, kind: t.kind,
      channels: 2, sampleRate, bitDepth, frames, offsetFrames: 0, inMix: inMixOf(t),
      volumeAndPanApplied: mode === 'wet', volumeDb: t.volumeDb ?? 0, pan: t.pan ?? 0, muted: !!t.muted, solo: !!t.solo,
      insertsApplied: mode === 'wet' ? types : [], insertsNotApplied: mode === 'wet' ? [] : types,
      sends: t.sends || [], peakDb: Number.isFinite(w.peakDb) ? w.peakDb : -200, clippedSamples: w.clippedSamples,
    };
    if (Number.isInteger(t.clips)) stem.clips = t.clips;
    if (isBus) stem.fedBy = tracks.filter((x) => (x.sends || []).some((s) => s.busId === t.trackId && s.level > 0)).map((x) => x.trackId);
    stems.push(stem);
    audioFilesOf.set(t.trackId, [{ file, role: stem.role }]);
    if (typeof t.audio === 'function') input.onStem?.(t.trackId);
  }

  // Piezas de batería (opcional): no suman (ya están dentro del stem de la batería).
  if (parts.stems && parts.drumStems) {
    n = 0;
    for (const t of tracks) {
      n++;
      if (t.kind !== 'drums' || !Array.isArray(t.drumLanes)) continue;
      const map = resolveDrumMap(t.instrument || {});
      for (let lane = 0; lane < t.drumLanes.length && lane < 8; lane++) {
        const buf = t.drumLanes[lane];
        if (!buf || !buf[0] || lastAudibleFrame([buf], -100) < 0) continue;
        const l = map.lanes[lane];
        const file = `stems/drums/${pad2(n)}_${fileSafe(t.name)}_${fileSafe(l.name, 'carril')}.wav`;
        const w = encodeWav(buf, { sampleRate, frames, bitDepth });
        const res = await add(file, w.bytes);
        stems.push({ ...res, role: 'drumLane', name: `${t.name} · ${l.name}`, trackId: t.trackId, parentTrackId: t.trackId,
          channels: 2, sampleRate, bitDepth, frames, offsetFrames: 0, inMix: false, excludeFromSum: true,
          volumeAndPanApplied: false, lane, laneName: l.name, laneRole: l.role, internalNote: l.internalNote, gmNote: l.gmNote,
          peakDb: Number.isFinite(w.peakDb) ? w.peakDb : -200, clippedSamples: w.clippedSamples });
        audioFilesOf.get(t.trackId)?.push({ file, role: 'drumLane' }) ?? audioFilesOf.set(t.trackId, [{ file, role: 'drumLane' }]);
      }
    }
  }

  // Mezcla: la del estudio, o la suma exacta de los stems en la mezcla por el master.
  let mix = null;
  if (parts.mix) {
    let mixBuf = input.mix;
    if (!mixBuf) {
      const L = new Float32Array(frames), R = new Float32Array(frames);
      for (const t of tracks) {
        if (!hasAudio(t) || !inMixOf(t) || (t.kind === 'bus' && mode === 'dry')) continue;
        const a = t.audio[0], b = t.audio[1] || t.audio[0];
        const m = Math.min(frames, a.length);
        for (let i = 0; i < m; i++) { L[i] += a[i]; R[i] += b[i]; }
      }
      for (let i = 0; i < frames; i++) { L[i] *= master; R[i] *= master; }
      mixBuf = [L, R];
    }
    const file = `mix/${fileSafe(song.name, 'cancion')}_mezcla.wav`;
    const w = encodeWav(mixBuf, { sampleRate, frames, bitDepth });
    clippedTotal += w.clippedSamples;
    mix = { ...(await add(file, w.bytes)), role: 'mix', name: song.name, channels: 2, sampleRate, bitDepth, frames, offsetFrames: 0,
      masterDb, peakDb: Number.isFinite(w.peakDb) ? w.peakDb : -200, clippedSamples: w.clippedSamples };
  }

  // MIDI formato 1 con batería General MIDI en el canal 10.
  let midi = null;
  const midiIndex = new Map();
  if (parts.midi) {
    const smfTracks = [];
    const extra = new Map();
    for (const t of tracks) {
      if (!t.notes || !t.notes.length || t.kind === 'bus') continue;
      const drums = t.kind === 'drums';
      const notes = t.notes.map((x) => ({ ...toTicks(x, bpm, sampleRate), key: x.key, velocity: x.velocity }));
      const drumMap = drums ? resolveDrumMap(t.instrument || {}) : null;
      if (drums) for (const x of notes) if (x.key >= DRUM_BASE_NOTE) x.key -= DRUM_BASE_NOTE;
      smfTracks.push({ trackId: t.trackId, name: t.name, drums, notes, drumMap, program: input.programChange ? t.gmProgram : undefined });
      extra.set(t.trackId, { drumMap, t });
    }
    if (smfTracks.length) {
      const smf = writeSmf({ name: song.name, bpm, beatsPerBar }, smfTracks);
      const res = await add(`midi/${fileSafe(song.name, 'cancion')}.mid`, smf.bytes);
      midi = { ...res, format: 1, ticksPerQuarter: PPQ, notes: smf.totalNotes, drumChannel: 10, drumMapping: 'gm',
        programChangeWritten: !!input.programChange, tracks: [] };
      for (const i of smf.tracks) {
        const { drumMap, t } = extra.get(i.trackId);
        const e = { trackId: i.trackId, name: t.name, midiName: i.name, smfTrack: i.smfTrack, channel: i.channel + 1, notes: i.notes, drums: i.drums };
        if (i.drums) {
          Object.assign(e, { drumMapping: 'gm', drumBaseNote: DRUM_BASE_NOTE, laneNames: drumMap.lanes.map((l) => l.name),
            drumMap: { kitId: drumMap.kitId, kitName: drumMap.kitName, source: drumMap.source, namesKnown: drumMap.namesKnown, lanes: drumMap.lanes } });
        } else {
          e.gmProgramWritten = input.programChange && Number.isInteger(t.gmProgram) ? t.gmProgram : null;
        }
        midi.tracks.push(e);
        midiIndex.set(i.trackId, i.smfTrack);
      }
    }
  }

  // Proyecto original del estudio (opcional, tal cual).
  let project = null;
  if (parts.project && input.project && input.project.bytes) {
    const file = input.project.file || `project/${fileSafe(song.name, 'cancion')}.fbstudio`;
    project = { ...(await add(file, input.project.bytes)), formatVersion: input.project.formatVersion ?? null,
      audioFiles: input.project.audioFiles ?? 0, missingAudio: [] };
  }

  // Lista de pistas para reconstruir la sesión.
  tracks.forEach((t, i) => {
    const inst = t.instrument ? { type: t.instrument.type || '', preset: t.instrument.preset || '' } : null;
    if (inst && t.kind === 'drums') {
      const m = resolveDrumMap(t.instrument);
      Object.assign(inst, { kitId: m.kitId, kitName: m.kitName, kitSource: m.source, identityKnown: m.namesKnown });
    }
    manifestTracks.push({ trackId: t.trackId, name: t.name, kind: t.kind, order: i + 1, volumeDb: t.volumeDb ?? 0, pan: t.pan ?? 0,
      muted: !!t.muted, solo: !!t.solo, color: t.color || '#888888', instrument: inst, inserts: t.inserts || [], sends: t.sends || [],
      audioFiles: audioFilesOf.get(t.trackId) || [], midiTrack: midiIndex.has(t.trackId) ? midiIndex.get(t.trackId) : null,
      hasContent: audioFilesOf.has(t.trackId) || !!(t.notes && t.notes.length) });
  });

  const generator = input.generator || 'FrostBitten Studio';
  const manifest = {
    format: 'cauce-daw', formatVersion: BRIDGE_FORMAT_VERSION, generator, generatorVersion: input.generatorVersion || GENERATOR_VERSION,
    createdUtc: input.createdUtc || new Date().toISOString().replace(/\.\d+Z$/, 'Z'),
    bridge: { name: 'Cauce Bridge Package', version: '1.0', spec: 'docs/CAUCE_BRIDGE_SPEC.md',
      compatibility: 'formatVersion 2 solo AÑADE campos a formatVersion 1; un lector de la 1 sigue entendiendo stems, mix, midi y project.' },
    mode,
    song: { id: song.id || 'song', name: song.name || 'Canción', bpm, beatsPerBar, beatUnit: 4,
      timeSignature: { numerator: beatsPerBar, denominator: 4 }, sampleRate, frames, framesPerFile: frames, startFrame: 0, startSeconds: 0,
      seconds: frames / sampleRate, contentFrames, masterDb, masterAppliedToStems: false,
      ...(song.projectFormatVersion != null ? { projectFormatVersion: song.projectFormatVersion } : {}),
      ...(song.createdAtMs != null ? { createdAtMs: song.createdAtMs } : {}), ...(song.modifiedAtMs != null ? { modifiedAtMs: song.modifiedAtMs } : {}) },
    render: { effectsRendered: mode === 'wet', bitDepth, sampleRate, masterGainAppliedToMixOnly: true, clippedSamples: clippedTotal,
      sumRule: mode === 'wet'
        ? 'Con efectos: la suma de los stems con inMix=true y excludeFromSum no verdadero es la mezcla antes del volumen de master.'
        : 'Sin efectos: los stems salen a 0 dB y centrados; la mezcla lleva los niveles reales.' },
    alignment: 'Todos los WAV empiezan en el compás 1 (frame 0) y duran lo mismo: colócalos al inicio del proyecto del DAW.',
    stems, mix, midi, project, tracks: manifestTracks, skipped, notTranslated: NOT_TRANSLATED,
  };
  const enc = new TextEncoder();
  entries.push({ name: 'manifest.json', data: enc.encode(JSON.stringify(manifest, null, 2)) });
  entries.push({ name: 'README.txt', data: enc.encode(readme(manifest)) });
  const fileName = `${fileSafe(song.name, 'cancion')}-cauce-daw.zip`;
  // output: 'bytes' (Uint8Array, por defecto), 'parts' (trozos sin copiar) o 'blob' (Blob de esos trozos, navegador).
  if (input.output === 'parts' || input.output === 'blob') {
    const parts = buildZip(entries, { parts: true });
    if (input.output === 'blob') return { blob: new Blob(parts, { type: 'application/zip' }), manifest, fileName };
    return { parts, manifest, fileName };
  }
  return { zip: buildZip(entries), manifest, fileName };
}

function readme(m) {
  return [
    `${m.song.name} · paquete Cauce Bridge ${m.bridge.version} (formatVersion ${m.formatVersion}) · ${m.generator}`,
    '',
    `Tempo ${m.song.bpm} BPM · compás ${m.song.beatsPerBar}/4 · ${m.song.sampleRate} Hz · ${m.render.bitDepth} bits · modo ${m.mode === 'wet' ? 'con efectos' : 'sin efectos'}`,
    '',
    '1. Crea un proyecto en tu DAW con el mismo tempo y compás.',
    '2. Arrastra todos los WAV de stems/ al inicio (compás 1). Todos duran lo mismo.',
    '3. Para editar notas, importa midi/: la batería va en el canal 10 con notas General MIDI.',
    '4. mix/ es la mezcla de referencia para comparar.',
    '',
    'Detalles: manifest.json (UTF-8). Especificación: docs/CAUCE_BRIDGE_SPEC.md de CAUCESOUND.',
    '',
  ].join('\r\n');
}
