// De patrón de batería o notas de un clip a notas absolutas, igual que cs::clipNotesAbsolute (core/src/Midi.cpp):
// el patrón se repite durante el largo del clip, swing en los pasos impares, redobles de 2 a 4 golpes con subida de
// intensidad, y todo se recorta al final del clip. La igualdad la comprueba test/unit.test.mjs contra el C++.

export const PPQ = 960;
export const STEP_TICKS = PPQ / 4;
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
// std::llround redondea los .5 alejándose de cero; Math.round los sube. Para valores ≥ 0 coinciden salvo en negativos.
const llround = (x) => (x < 0 ? -Math.round(-x) : Math.round(x));

export function stepTick(step, swing) {
  let t = step * STEP_TICKS;
  if (step % 2 === 1) t += llround(clamp(Number(swing) || 0, 0, 1) * STEP_TICKS * 0.5);
  return t;
}

/**
 * pattern: { pasos (o steps), swing, carriles: [8][pasos] velocidades, redobles?: [8][pasos] (0..4) }
 * Devuelve [{ start, end, key: carril (0..7), velocity }] en ticks desde el inicio del clip (start = 0).
 */
export function patternNotes(pattern, lengthTicks) {
  const steps = pattern.pasos ?? pattern.steps ?? 16;
  const lanes = pattern.carriles ?? pattern.lanes ?? [];
  const rolls = pattern.redobles ?? pattern.rolls ?? [];
  const swing = pattern.swing ?? 0;
  const out = [];
  const patLen = steps * STEP_TICKS;
  if (lengthTicks <= 0 || patLen <= 0) return out;
  const rollAt = (l, s) => (l < rolls.length && s < (rolls[l]?.length ?? 0) ? Math.max(1, rolls[l][s] | 0) : 1);
  for (let rep = 0; rep < lengthTicks; rep += patLen) {
    for (let lane = 0; lane < lanes.length && lane < 8; lane++) {
      for (let s = 0; s < steps && s < lanes[lane].length; s++) {
        const vel = lanes[lane][s] | 0;
        if (vel <= 0) continue;
        if (rep + s * STEP_TICKS >= lengthTicks) continue;
        const at = rep + stepTick(s, swing);
        if (at >= lengthTicks) continue;
        const roll = Math.min(4, rollAt(lane, s));
        if (roll <= 1) { out.push({ start: at, end: Math.min(at + STEP_TICKS, lengthTicks), key: lane, velocity: vel }); continue; }
        const sub = Math.trunc(STEP_TICKS / roll);
        for (let r = 0; r < roll; r++) {
          const ra = at + r * sub;
          if (ra >= lengthTicks) break;
          const rv = clamp(llround(vel * (0.72 + (0.28 * r) / (roll - 1))), 1, 127);
          out.push({ start: ra, end: Math.min(ra + sub, lengthTicks), key: lane, velocity: rv });
        }
      }
    }
  }
  return out;
}

/** notas: [{ nota, vel, inicio, largo }] (formato de Cauce Synth en FrostBitten) o { key, velocity, start, length }. */
export function clipNotes(notas, lengthTicks) {
  const out = [];
  for (const n of notas || []) {
    const start = n.inicio ?? n.start, len = n.largo ?? n.length;
    if (!(start >= 0) || start >= lengthTicks || !(len > 0)) continue;
    out.push({ start, end: Math.min(start + len, lengthTicks), key: n.nota ?? n.key, velocity: n.vel ?? n.velocity ?? 100 });
  }
  return out;
}
