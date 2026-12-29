// Mapa de batería de CAUCESOUND a General MIDI. Copia fiel de core/src/DrumMap.cpp (cd10d75):
// la función de cada carril sale de su NOMBRE; dos carriles nunca comparten nota; lo desconocido va a 82+.
// La igualdad con el C++ la comprueba test/drummap.test.mjs contra los 11 kits (salida de cs_core).

export const DRUM_LANES = 8;
export const DRUM_BASE_NOTE = 36;
export const FIRST_UNMAPPED_NOTE = 82;

const GM_NAMES = [
  'Acoustic Bass Drum', 'Bass Drum 1', 'Side Stick', 'Acoustic Snare', 'Hand Clap', 'Electric Snare', 'Low Floor Tom',
  'Closed Hi-Hat', 'High Floor Tom', 'Pedal Hi-Hat', 'Low Tom', 'Open Hi-Hat', 'Low-Mid Tom', 'Hi-Mid Tom', 'Crash Cymbal 1',
  'High Tom', 'Ride Cymbal 1', 'Chinese Cymbal', 'Ride Bell', 'Tambourine', 'Splash Cymbal', 'Cowbell', 'Crash Cymbal 2',
  'Vibraslap', 'Ride Cymbal 2', 'Hi Bongo', 'Low Bongo', 'Mute Hi Conga', 'Open Hi Conga', 'Low Conga', 'High Timbale',
  'Low Timbale', 'High Agogo', 'Low Agogo', 'Cabasa', 'Maracas', 'Short Whistle', 'Long Whistle', 'Short Guiro', 'Long Guiro',
  'Claves', 'Hi Wood Block', 'Low Wood Block', 'Mute Cuica', 'Open Cuica', 'Mute Triangle', 'Open Triangle'];

/** Los 11 kits integrados de Cauce Drums (core/src/Drums.cpp), en el mismo orden que el índice `kit`. */
export const DRUM_KITS = [
  { id: 'trap', name: 'Trap', laneNames: ['Kick 808', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Cowbell', 'Tom'] },
  { id: 'reggaeton', name: 'Reggaetón', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Timbal Hi', 'Timbal Lo', 'Shaker'] },
  { id: 'hiphop', name: 'Hip-hop', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Shaker', 'Tom'] },
  { id: 'electronic', name: 'Electrónica', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Cowbell', 'Tom'] },
  { id: 'cauce_dembow', name: 'Cauce Dembow', laneNames: ['Kick', 'Snare + Rim', 'Clap', 'Closed Hat', 'Open Hat', 'Timbal', 'Conga', 'Güira'] },
  { id: 'cauce_trap', name: 'Cauce Trap', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Snap', 'Crash'] },
  { id: 'cauce_boombap', name: 'Cauce Boom Bap', laneNames: ['Kick', 'Snare', 'Snap', 'Closed Hat', 'Open Hat', 'Rim', 'Shaker', 'Crash'] },
  { id: 'cauce_pop', name: 'Cauce Pop', laneNames: ['Kick', 'Snare + Clap', 'Clap', 'Closed Hat', 'Open Hat', 'Perc', 'Tambourine', 'Crash'] },
  { id: 'cauce_crudo', name: 'Cauce Crudo', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Shaker', 'Crash'] },
  { id: 'cauce_jazz', name: 'Cauce Jazz', laneNames: ['Kick', 'Brush Snare', 'Snap', 'Ride', 'Open Ride', 'Cross-stick', 'Brush', 'Crash'] },
  { id: 'cauce_oscuro', name: 'Cauce Oscuro', laneNames: ['Kick', 'Snare', 'Clap', 'Closed Hat', 'Open Hat', 'Rim', 'Low Tom', 'Crash'] },
];

export function gmDrumName(note) { return note >= 35 && note <= 81 ? GM_NAMES[note - 35] : ''; }

// Igual que asciiText() de Smf.cpp: tildes y eñe a su letra base; otros caracteres no ASCII a «-».
const BASE_LETTER = {};
for (const [base, chars] of [['a', 'àáâãä'], ['A', 'ÀÁÂÃÄ'], ['e', 'èéêë'], ['E', 'ÈÉÊË'], ['i', 'ìíîï'], ['I', 'ÌÍÎÏ'],
  ['o', 'òóôõö'], ['O', 'ÒÓÔÕÖ'], ['u', 'ùúûü'], ['U', 'ÙÚÛÜ'], ['n', 'ñ'], ['N', 'Ñ'], ['c', 'ç'], ['C', 'Ç']]) {
  for (const ch of chars) BASE_LETTER[ch] = base;
}
export function asciiText(text) {
  let out = '';
  for (const ch of String(text ?? '')) {
    const c = ch.codePointAt(0);
    if (c < 0x80) { out += c >= 0x20 && c !== 0x7f ? ch : ' '; continue; }
    if (BASE_LETTER[ch]) { out += BASE_LETTER[ch]; continue; }
    if (!out.endsWith('-')) out += '-';
  }
  return out;
}

const has = (s, w) => s.includes(w);
function word(s, w) {
  let pos = 0;
  const isAlnum = (c) => /[a-z0-9]/i.test(c);
  while ((pos = s.indexOf(w, pos)) !== -1) {
    const l = pos === 0 || !isAlnum(s[pos - 1]);
    const e = pos + w.length;
    const r = e >= s.length || !isAlnum(s[e]) || (s[e] === 's' && (e + 1 >= s.length || !isAlnum(s[e + 1])));
    if (l && r) return true;
    pos += 1;
  }
  return false;
}
const lower = (s) => asciiText(s).toLowerCase();

export function drumRoleFromName(laneName) {
  const n = lower(laneName);
  if (has(n, 'kick') || has(n, 'bombo')) return 'kick';
  if (has(n, 'snare') || has(n, 'caja')) return 'snare';
  if (has(n, 'clap') || has(n, 'palma')) return 'clap';
  if (has(n, 'snap')) return 'snap';
  if (word(n, 'hat') || has(n, 'hihat') || has(n, 'hi-hat')) return has(n, 'open') || has(n, 'abiert') ? 'hat_open' : 'hat_closed';
  if (has(n, 'cross') || has(n, 'side stick') || has(n, 'sidestick') || word(n, 'rim')) return 'rim';
  if (has(n, 'cowbell') || has(n, 'cencerro')) return 'cowbell';
  if (has(n, 'crash')) return 'crash';
  if (has(n, 'ride')) return has(n, 'open') ? 'ride_open' : 'ride';
  if (has(n, 'tambourine') || has(n, 'pandereta')) return 'tambourine';
  if (has(n, 'shaker')) return 'shaker';
  if (has(n, 'timbal')) return has(n, ' hi') ? 'timbal_hi' : has(n, ' lo') ? 'timbal_lo' : 'timbal';
  if (has(n, 'conga')) return 'conga';
  if (has(n, 'guira')) return 'guiro';
  if (word(n, 'tom')) return 'tom';
  return 'unknown';
}

function prefFor(role, nameLower) {
  const composite = has(nameLower, '+') || has(nameLower, 'brush');
  switch (role) {
    case 'kick': return { note: 36, exact: true, alt: 35 };
    case 'snare': return { note: 38, exact: !composite, alt: 40 };
    case 'clap': return { note: 39, exact: true, alt: -1 };
    case 'snap': return { note: 39, exact: false, alt: -1 };
    case 'hat_closed': return { note: 42, exact: has(nameLower, 'closed'), alt: 44 };
    case 'hat_open': return { note: 46, exact: true, alt: -1 };
    case 'rim': return { note: 37, exact: true, alt: -1 };
    case 'cowbell': return { note: 56, exact: true, alt: -1 };
    case 'tom': return { note: 45, exact: true, alt: 47 };
    case 'crash': return { note: 49, exact: true, alt: 57 };
    case 'ride': return { note: 51, exact: true, alt: 59 };
    case 'ride_open': return { note: 59, exact: false, alt: 53 };
    case 'tambourine': return { note: 54, exact: true, alt: -1 };
    case 'shaker': return { note: 70, exact: false, alt: 69 };
    case 'timbal_hi': return { note: 65, exact: true, alt: -1 };
    case 'timbal_lo': return { note: 66, exact: true, alt: -1 };
    case 'timbal': return { note: 65, exact: false, alt: 66 };
    case 'conga': return { note: 63, exact: false, alt: 64 };
    case 'guiro': return { note: 69, exact: false, alt: 73 };
    default: return { note: -1, exact: false, alt: -1 };
  }
}

/**
 * Resuelve el mapa de una batería.
 * kit: { laneNames?: string[8], kitIndex?: number, kitId?: string, kitName?: string, source?: 'kit'|'pack' }
 * Sin nombres conocidos: «Carril 1…8», nameSource «fallback», todo unmapped (no se inventa equivalencia).
 */
export function resolveDrumMap(kit = {}) {
  let names = [];
  let source = 'unknown';
  let kitId = kit.kitId || '';
  let kitName = kit.kitName || '';
  if (Array.isArray(kit.laneNames) && kit.laneNames.some((n) => n)) {
    names = kit.laneNames; source = kit.source || 'kit';
  } else if (Number.isInteger(kit.kitIndex) && DRUM_KITS[kit.kitIndex]) {
    const k = DRUM_KITS[kit.kitIndex]; names = k.laneNames; source = 'kit'; kitId = k.id; kitName = k.name;
  } else if (kitId) {
    const k = DRUM_KITS.find((x) => x.id === kitId);
    if (k) { names = k.laneNames; source = 'kit'; kitName = k.name; }
  }
  const lanes = [];
  for (let i = 0; i < DRUM_LANES; i++) {
    const known = i < names.length && !!names[i];
    const name = known ? names[i] : 'Carril ' + (i + 1);
    lanes.push({ lane: i, name, nameSource: known ? source : 'fallback', role: known ? drumRoleFromName(name) : 'unknown',
      internalNote: DRUM_BASE_NOTE + i, gmNote: 0, gmName: '', match: 'unmapped' });
  }
  const used = new Set();
  const assign = (exactPass) => {
    for (const l of lanes) {
      if (l.gmNote !== 0 || l.role === 'unknown') continue;
      const p = prefFor(l.role, lower(l.name));
      if (p.note < 0 || p.exact !== exactPass) continue;
      let note = -1;
      if (!used.has(p.note)) note = p.note;
      else if (p.alt >= 0 && !used.has(p.alt)) note = p.alt;
      if (note < 0) continue;
      used.add(note);
      l.gmNote = note; l.gmName = gmDrumName(note);
      l.match = p.exact && note === p.note ? 'exact' : 'approximate';
    }
  };
  assign(true);
  assign(false);
  let next = FIRST_UNMAPPED_NOTE;
  for (const l of lanes) {
    if (l.gmNote !== 0) continue;
    while (used.has(next)) next++;
    used.add(next);
    l.gmNote = next++; l.gmName = ''; l.match = 'unmapped';
  }
  for (const l of lanes) l.midiNote = l.gmNote;
  return { source, kitId, kitName, namesKnown: names.length > 0, lanes };
}
