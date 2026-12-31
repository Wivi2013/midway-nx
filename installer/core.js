// What the player picked: checks the disc image and the title update, and writes the finished SD card files. Nothing leaves the computer.
import { chunks, listFiles, readFile } from './xdvdfs.js';
import { ZipWriter } from './zip64.js';
import { readXexHeader } from './xex.js';
import { CONTENT_MARKETPLACE, CONTENT_TITLE_UPDATE, readStfsFiles, readStfsHeader } from './stfs.js';

const TITLE_ID = '534307D9';
export const XEX = '56279c8fe25f8ff3bcc60828b09ef13287bc730c598e797d292ccca56583d5ce';
export const XEXP = '27c10ea147bb1676cb514f80d80409c60a3c00ef9ab975c4c7eff866f3927bfb';

async function sha256(bytes) {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(digest, (b) => b.toString(16).padStart(2, '0')).join('');
}

export async function readDisc(file) {
  const files = await listFiles(file);
  if (!files) throw new Error('This is not an Xbox 360 disc image.');
  const program = files.find(({ path }) => path.toLowerCase() === '/default.xex');
  if (!program) throw new Error('This disc image has no game program.');
  const xex = await readFile(file, program);
  const { titleId, mediaId } = readXexHeader(xex);
  if (titleId !== TITLE_ID) throw new Error('This is another game (title ID ' + (titleId ?? 'unknown') + '), not Battlestations: Midway.');
  if (await sha256(xex) !== XEX) {
    throw new Error('This is Battlestations: Midway, but not the disc version the port is made for (USA and Europe, media ID 44F57A0A).');
  }
  return { files, xex, mediaId, size: files.reduce((sum, { size }) => sum + size, 0) };
}

export async function readTitleUpdate(file) {
  const header = await readStfsHeader(file);
  if (!header || header.titleId !== parseInt(TITLE_ID, 16) || header.contentType !== CONTENT_TITLE_UPDATE) {
    throw new Error(file.name + ' is not a Battlestations: Midway title update.');
  }
  const { files } = await readStfsFiles(file); // its header names no disc (media ID 0): the hash decides
  const name = [...files.keys()].find((path) => path.toLowerCase().endsWith('default.xexp'));
  if (!name || await sha256(files.get(name)) !== XEXP) {
    throw new Error('This is a different title update. The port needs title update 1.');
  }
  return { xexp: files.get(name) };
}

// The package stays as it is: the port reads it from dlc/.
export async function readDlc(file) {
  const header = await readStfsHeader(file);
  if (!header || header.titleId !== parseInt(TITLE_ID, 16) || header.contentType !== CONTENT_MARKETPLACE) {
    throw new Error(file.name + ' is not downloadable content for Battlestations: Midway.');
  }
  validPath(file.name);
  return { file, name: header.displayName };
}

// What goes to the SD card: {path, size, read()}, or {path, directory}. The game's own files are read from the disc image as they are written.
export const ROOT = 'switch/midway-nx/';

export function bytesEntry(path, bytes) {
  return { path: ROOT + path, size: bytes.length, read: async function* read() { yield bytes; } };
}

function validPath(path) {
  for (const part of path.split('/')) {
    if (!part || /[<>:"\\|?*\u0000-\u001f\u007f]/u.test(part) || /[. ]$/u.test(part)) {
      throw new Error('The file name ' + path + ' cannot be written to an SD card.');
    }
  }
  return path;
}

// `file`: the disc image, `built`: builder.js build's Map of path -> bytes, `dlc`: what readDlc gives, if the player has it.
export function cardEntries(file, disc, update, built, dlc = null) {
  const game = disc.files.map(({ path, offset, size }) => ({
    path: ROOT + 'game/' + (path.toLowerCase() === '/default.xex' ? 'default.xex' : validPath(path.slice(1))),
    size, read: () => chunks(file, offset, size),
  }));
  return [...[...built].map(([path, bytes]) => bytesEntry(path, bytes)), ...game, bytesEntry('game/default.xexp', update.xexp),
    ...(dlc ? [{ path: ROOT + 'dlc/' + dlc.file.name, size: dlc.file.size, read: () => chunks(dlc.file, 0, dlc.file.size) }] : [])];
}

export async function writeZip(entries, write, signal, onFile, onBytes) {
  const zip = new ZipWriter((data) => {
    signal.throwIfAborted();
    return write(data);
  });
  for (const item of entries) {
    onFile(item.path);
    await zip.addFile(item.path, item.size, item.read(), onBytes);
  }
  await zip.finish();
}

// Check only the destination folder, without creating anything on the card.
export async function hasInstallFiles(root) {
  let folder = root;
  try {
    for (const part of ROOT.split('/').filter(Boolean)) folder = await folder.getDirectoryHandle(part);
  } catch (error) {
    if (error.name === 'NotFoundError') return false;
    throw error;
  }
  return !(await folder.keys().next()).done;
}

export async function writeDirectory(entries, root, signal, onFile, onBytes) {
  const folders = new Map([['', root]]);
  for (const item of entries) {
    signal.throwIfAborted();
    onFile(item.path);
    const parts = item.path.split('/'), name = parts.pop();
    let path = '', folder = root;
    for (const part of parts) {
      path += '/' + part;
      if (!folders.has(path)) folders.set(path, await folder.getDirectoryHandle(part, { create: true }));
      folder = folders.get(path);
    }
    const writer = await (await folder.getFileHandle(name, { create: true })).createWritable();
    try {
      for await (const data of item.read()) {
        signal.throwIfAborted();
        await writer.write(data);
        onBytes(data.length);
      }
      await writer.close();
    } catch (error) {
      await writer.abort().catch(() => {});
      throw error;
    }
  }
}
