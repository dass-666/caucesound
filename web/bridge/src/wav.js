// WAV estéreo PCM 16/24 bits o float de 32 bits, como el exportador de CAUCESOUND (Wav.cpp).
// Entrada: [Float32Array L, Float32Array R] (o un solo canal, que se duplica). Longitud fija `frames`:
// lo que falta se rellena con silencio y lo que sobra se corta (todos los WAV del paquete miden igual).

/** Escribe el WAV. Devuelve { bytes, peakDb, clippedSamples }. */
export function encodeWav(channels, { sampleRate, frames, bitDepth = 24, gain = 1 }) {
  if (![16, 24, 32].includes(bitDepth)) throw new Error('bitDepth debe ser 16, 24 o 32');
  const L = channels[0] || new Float32Array(0);
  const R = channels[1] || L;
  const bps = bitDepth / 8;
  const align = 2 * bps;
  const dataLen = frames * align;
  const isFloat = bitDepth === 32;
  const buf = new ArrayBuffer(44 + dataLen);
  const v = new DataView(buf);
  const str = (o, s) => { for (let i = 0; i < s.length; i++) v.setUint8(o + i, s.charCodeAt(i)); };
  str(0, 'RIFF'); v.setUint32(4, 36 + dataLen, true); str(8, 'WAVE');
  str(12, 'fmt '); v.setUint32(16, 16, true);
  v.setUint16(20, isFloat ? 3 : 1, true); v.setUint16(22, 2, true);
  v.setUint32(24, sampleRate, true); v.setUint32(28, sampleRate * align, true);
  v.setUint16(32, align, true); v.setUint16(34, bitDepth, true);
  str(36, 'data'); v.setUint32(40, dataLen, true);
  let peak = 0;
  let clipped = 0;
  let p = 44;
  const full = bitDepth === 16 ? 32767 : 8388607;
  for (let i = 0; i < frames; i++) {
    for (let c = 0; c < 2; c++) {
      const src = c === 0 ? L : R;
      let x = i < src.length ? src[i] * gain : 0;
      if (!Number.isFinite(x)) x = 0;
      const a = Math.abs(x);
      if (a > peak) peak = a;
      if (isFloat) { v.setFloat32(p, x, true); p += 4; continue; }
      if (a > 1) { clipped++; x = x > 0 ? 1 : -1; }
      const q = Math.round(x * full);
      if (bitDepth === 16) { v.setInt16(p, q, true); p += 2; }
      else { v.setUint8(p, q & 0xff); v.setUint8(p + 1, (q >> 8) & 0xff); v.setUint8(p + 2, (q >> 16) & 0xff); p += 3; }
    }
  }
  return { bytes: new Uint8Array(buf), peakDb: peak > 0 ? 20 * Math.log10(peak) : -Infinity, clippedSamples: clipped };
}

/** Último frame con señal por encima de `thresholdDb` en cualquiera de los buffers (−1 si todo es silencio). */
export function lastAudibleFrame(buffers, thresholdDb = -100) {
  const thr = Math.pow(10, thresholdDb / 20);
  let last = -1;
  for (const chs of buffers) {
    if (!chs) continue;
    for (const ch of chs) {
      if (!ch) continue;
      for (let i = ch.length - 1; i > last; i--) if (Math.abs(ch[i]) > thr) { last = i; break; }
    }
  }
  return last;
}
