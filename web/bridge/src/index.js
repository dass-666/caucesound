// Cauce Bridge para el navegador (FrostBitten Studio y cualquier estudio web): exportar paquete formatVersion 2.
export { buildBridgePackage, fileSafe, BRIDGE_FORMAT_VERSION, GENERATOR_VERSION } from './package.js';
export { writeSmf, PPQ } from './smf.js';
export { patternNotes, clipNotes, stepTick, STEP_TICKS } from './notes.js';
export { resolveDrumMap, drumRoleFromName, gmDrumName, asciiText, DRUM_KITS } from './drummap.js';
export { encodeWav } from './wav.js';
export { buildZip, crc32, safeZipPath } from './zip.js';
export { sha256Hex, sha256HexSync } from './sha256.js';
