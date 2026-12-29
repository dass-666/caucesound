// Cauce Bridge para el navegador: escritor ZIP mínimo, método «stored» (sin compresión) con CRC-32.
// Igual que el exportador C++ (docs/CAUCE_BRIDGE_SPEC.md §8): los WAV no se comprimen bien y así cualquier lector sirve.
// Sin dependencias: funciona en navegadores, Workers, Capacitor y Node.

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

const encoder = new TextEncoder();

/** Ruta segura: relativa, con «/», sin «..», sin unidad, sin barra invertida, sin segmentos vacíos. */
export function safeZipPath(name) {
  if (typeof name !== 'string' || !name) return false;
  if (name.startsWith('/') || name.includes('\\') || /^[A-Za-z]:/.test(name)) return false;
  return name.split('/').every((s) => s !== '' && s !== '.' && s !== '..');
}

// Fecha DOS fija (1/1/2026 00:00): el mismo contenido produce el mismo ZIP byte a byte.
const DOS_TIME = 0;
const DOS_DATE = ((2026 - 1980) << 9) | (1 << 5) | 1;

/**
 * entries: [{ name, data: Uint8Array }]. Devuelve Uint8Array con el ZIP completo, o la lista de trozos con { parts: true }.
 * Límite: ZIP clásico (sin ZIP64): cada archivo y el total < 4 GiB, < 65 535 entradas. Se comprueba y se avisa.
 */
export function buildZip(entries, { parts: asParts = false } = {}) {
  if (entries.length >= 0xffff) throw new Error('demasiados archivos para un ZIP sin ZIP64');
  const seen = new Set();
  const locals = [];
  const centrals = [];
  let offset = 0;
  for (const e of entries) {
    if (!safeZipPath(e.name)) throw new Error('ruta peligrosa en el ZIP: ' + e.name);
    if (seen.has(e.name)) throw new Error('entrada repetida en el ZIP: ' + e.name);
    seen.add(e.name);
    const name = encoder.encode(e.name);
    const data = e.data;
    const crc = crc32(data);
    const utf8 = /[^\x20-\x7e]/.test(e.name) ? 0x0800 : 0;
    const lh = new DataView(new ArrayBuffer(30));
    lh.setUint32(0, 0x04034b50, true);
    lh.setUint16(4, 20, true);
    lh.setUint16(6, utf8, true);
    lh.setUint16(8, 0, true); // stored
    lh.setUint16(10, DOS_TIME, true);
    lh.setUint16(12, DOS_DATE, true);
    lh.setUint32(14, crc, true);
    lh.setUint32(18, data.length, true);
    lh.setUint32(22, data.length, true);
    lh.setUint16(26, name.length, true);
    lh.setUint16(28, 0, true);
    locals.push(new Uint8Array(lh.buffer), name, data);
    const ch = new DataView(new ArrayBuffer(46));
    ch.setUint32(0, 0x02014b50, true);
    ch.setUint16(4, 20, true);
    ch.setUint16(6, 20, true);
    ch.setUint16(8, utf8, true);
    ch.setUint16(10, 0, true);
    ch.setUint16(12, DOS_TIME, true);
    ch.setUint16(14, DOS_DATE, true);
    ch.setUint32(16, crc, true);
    ch.setUint32(20, data.length, true);
    ch.setUint32(24, data.length, true);
    ch.setUint16(28, name.length, true);
    ch.setUint32(42, offset, true);
    centrals.push(new Uint8Array(ch.buffer), name);
    offset += 30 + name.length + data.length;
    if (offset > 0xffffffff) throw new Error('el paquete supera 4 GiB (ZIP sin ZIP64)');
  }
  const cdSize = centrals.reduce((n, b) => n + b.length, 0);
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, entries.length, true);
  end.setUint16(10, entries.length, true);
  end.setUint32(12, cdSize, true);
  end.setUint32(16, offset, true);
  const parts = [...locals, ...centrals, new Uint8Array(end.buffer)];
  // Con parts: true no se copia nada: el llamador hace new Blob(parts) (en el teléfono evita duplicar cientos de MB).
  if (asParts) return parts;
  const out = new Uint8Array(parts.reduce((n, b) => n + b.length, 0));
  let p = 0;
  for (const b of parts) { out.set(b, p); p += b.length; }
  return out;
}
