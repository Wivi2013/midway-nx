// The game's packs (mpak/*.mpak) and the compiled shaders in them.
// A pack: 'MPAK', u32 size of the file table, u32 size of the name table, u16 files, u16 names; 'TOC\0', then for each file
// u16 length, u32 packed size, u32 full size, u8 deflated, u8 length of its name, the name, 0, u16 places, a u32 for each,
// counted from the data's start (after both tables).
import { readFile } from './xdvdfs.js';

const SHADERS = '/mpak/skel_init.mpak'; // every shader of the game is in this one
const damaged = () => new Error('Skel_Init.mpak on the disc is damaged.');

export function packFiles(pack) {
  const view = new DataView(pack.buffer, pack.byteOffset, pack.byteLength);
  if (new TextDecoder('latin1').decode(pack.subarray(0, 4)) !== 'MPAK') throw damaged();
  const end = 16 + view.getUint32(4, true), data = end + view.getUint32(8, true), files = [];
  let at = 20;
  for (let i = view.getUint16(12, true); i > 0; i--) {
    const nameSize = view.getUint8(at + 11), tail = at + 13 + nameSize;
    files.push({ name: new TextDecoder('latin1').decode(pack.subarray(at + 12, at + 12 + nameSize)), packed: view.getUint32(at + 2, true),
      size: view.getUint32(at + 6, true), deflated: view.getUint8(at + 10) === 1, offset: data + view.getUint32(tail + 2, true) });
    at = tail + 2 + 4 * view.getUint16(tail, true);
  }
  if (at !== end) throw damaged();
  return files;
}

async function unpack(pack, { packed, size, deflated, offset }) {
  const bytes = pack.subarray(offset, offset + packed);
  const out = deflated ? new Uint8Array(await new Response(new Blob([bytes]).stream()
    .pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer()) : bytes;
  if (out.length !== size) throw damaged();
  return out;
}

// A .vso or .pso is one shader, a .shd two behind a short header. A shader: 10 2A 11 and 0 (pixel) or 1 (vertex), then the sizes
// of its two parts at 4 and 8, big endian.
function shadersIn(bytes) {
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), found = [];
  for (let at = 0; at + 12 <= bytes.length;) {
    const kind = view.getUint32(at) - 0x102A1100, size = view.getUint32(at + 4) + view.getUint32(at + 8);
    if ((kind === 0 || kind === 1) && at + size <= bytes.length) {
      found.push({ vertex: kind === 1, bytes: bytes.slice(at, at + size) });
      at += size;
    } else at += 4;
  }
  return found;
}

// `disc`: what readDisc (core.js) gives, and the image it read. Every different shader of the game, once.
export async function discShaders(file, disc) {
  const item = disc.files.find(({ path }) => path.toLowerCase() === SHADERS);
  if (!item) throw new Error('The disc image is missing Skel_Init.mpak.');
  const pack = await readFile(file, item), shaders = new Map();
  for (const entry of packFiles(pack).filter(({ name }) => /\.(shd|vso|pso)$/i.test(name))) {
    for (const shader of shadersIn(await unpack(pack, entry))) {
      const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', shader.bytes));
      shaders.set(Array.from(digest, (b) => b.toString(16).padStart(2, '0')).join(''), shader);
    }
  }
  return shaders;
}
