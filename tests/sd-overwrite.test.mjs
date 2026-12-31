import assert from 'node:assert/strict';
import test from 'node:test';
import { hasInstallFiles } from '../installer/core.js';

function directory(name, child) {
  return {
    async getDirectoryHandle(part, options) {
      assert.ok(!options?.create);
      if (part !== name) throw new DOMException('Missing', 'NotFoundError');
      return child;
    },
  };
}

function card(...names) {
  return directory('switch', directory('midway-nx', {
    async *keys() { yield* names; },
  }));
}

test('a fresh card, unrelated port or empty destination needs no prompt', async () => {
  assert.equal(await hasInstallFiles(directory()), false);
  assert.equal(await hasInstallFiles(directory('switch', directory('other'))), false);
  assert.equal(await hasInstallFiles(card()), false);
});

test('settings or a game folder alone are enough to warn before writing', async () => {
  assert.equal(await hasInstallFiles(card('midway-nx.toml')), true);
  assert.equal(await hasInstallFiles(card('game')), true);
});

test('a failed directory lookup is not treated as an empty card', async () => {
  const error = new DOMException('Denied', 'NotAllowedError');
  await assert.rejects(hasInstallFiles({ async getDirectoryHandle() { throw error; } }), error);
});
