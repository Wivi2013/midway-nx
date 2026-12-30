// tools/post_codegen.py in the browser: the recompiled code -> the Switch code. The passes run unchanged in Pyodide.
// post_codegen.py starts processes; here the passes run on shares of the tree in helper workers. A pass that needs the
// whole program (tools/pass_groups.py, RANKED) runs in all of them at once, and they tell each other what they found
// (tools/ranks.py): an exchange goes helper -> this worker -> every helper. Any other pass runs in this worker's Python.
import { put, readTree } from './tool.js';

const ROOT = '/w', GENERATED = `${ROOT}/app/generated`;

async function python(folder, files, print) {
  const { loadPyodide } = await import(new URL('pyodide.mjs', folder).href);
  const py = await loadPyodide({ indexURL: folder, stdout: print, stderr: print });
  for (const [path, bytes] of files) put(py.FS, `${ROOT}/${path}`, bytes);
  py.runPython(`
import os, sys
os.chdir('${ROOT}')
os.makedirs('out', exist_ok=True)
os.environ['REXSDK_DIR'] = '${ROOT}/sdk'
sys.path.insert(0, '${ROOT}/tools')
import pass_groups`);
  return py;
}

const COPY = /^hot\/n_[0-9A-F]{8}\.(h|blocks\.json)$/; // as in tools/pass_groups.py, SHARED_OUT
const same = (a, b) => a.length === b.length && a.every((byte, i) => byte === b[i]);

// The helper's side: {files} are written once, then each {steps, share, changed} answers {changed, gone}.
let helper;
const log = [];
let onLine = () => {};
export async function localizeShare({ steps, share, changed, rank, count }, { pyodide, files, port }, report) {
  helper ??= python(pyodide, files, (line) => { log.push(line); onLine(line); });
  const py = await helper, { FS } = py;
  if (!steps) return null;
  for (const [path, bytes] of changed) put(FS, `${ROOT}/${path}`, bytes);
  py.runPython(`import shutil; shutil.rmtree('${GENERATED}', ignore_errors=True)`);
  for (const [path, bytes] of share) FS.mkdirTree(`${GENERATED}/${path}`.replace(/\/[^/]*$/, ''));
  for (const [path, bytes] of share) FS.writeFile(`${GENERATED}/${path}`, bytes);
  let done = 0;
  onLine = (line) => {
    const step = /^pass_groups: (\w+)\.py/.exec(line);
    if (step && rank === 0) report(++done, step[1]);
  };
  py.globals.set('exchange', (bytes) => new Promise((resolve) => {
    const own = bytes; // (a copy already: to_js)
    port.onmessage = ({ data }) => resolve(data);
    port.postMessage(own, [own.buffer]);
  }));
  py.globals.set('steps_json', steps);
  try {
    await py.runPythonAsync(`
import json
from pyodide.ffi import run_sync, to_js
sys.ranks = (${rank}, ${count}, lambda mine: [x.to_bytes() for x in run_sync(exchange(to_js(mine)))])
pass_groups.run_steps(json.loads(steps_json))`);
  } catch (error) {
    throw new Error([...log.slice(-12), String(error.message).slice(-800)].join('\n'));
  }
  const after = readTree(FS, GENERATED), result = { changed: new Map(), gone: [] };
  for (const [path, bytes] of after) if (!share.has(path) || !same(share.get(path), bytes)) result.changed.set(path, bytes);
  for (const path of share.keys()) if (!after.has(path)) result.gone.push(path);
  return result;
}

// `files`: Map of path in the repository -> bytes, the recompiled code and its image dump included.
// Resolves to the finished app/generated, as a Map of path in it -> bytes.
export async function localize({ files, threads }, { pyodide }, report) {
  const log = [];
  let steps = 0;
  const print = (line) => {
    log.push(line);
    const step = /^pass_groups: (\w+)\.py/.exec(line);
    if (step) report(++steps, step[1]);
  };
  const base = new Map([...files].filter(([path]) => !path.startsWith('app/generated/')));
  const helpers = Array.from({ length: threads }, () => startHelper({ pyodide, files: base }));
  const py = await python(pyodide, files, print), { FS } = py;

  const sent = new Map(); // what the helpers have of the files outside app/generated: path -> time and size
  const otherFiles = () => {
    const changed = new Map();
    for (const folder of ['app/config', 'app/src', 'out', 'pgo-inplace']) {
      if (!FS.analyzePath(`${ROOT}/${folder}`).exists) continue;
      const walk = (at) => {
        for (const name of FS.readdir(`${ROOT}/${at}`)) {
          if (name === '.' || name === '..') continue;
          const path = `${at}/${name}`, { mode, size, mtime } = FS.stat(`${ROOT}/${path}`);
          if (FS.isDir(mode)) { walk(path); continue; }
          const stamp = `${size} ${mtime.getTime()}`;
          if (sent.get(path) !== stamp && !(base.has(path) && mtime.getTime() === 1e12)) changed.set(path, FS.readFile(`${ROOT}/${path}`));
          sent.set(path, stamp);
        }
      };
      walk(folder);
    }
    return changed;
  };

  py.globals.set('run_shares', async (text) => {
    const { steps: list, shares, common } = JSON.parse(text);
    const read = (path) => FS.readFile(`${GENERATED}/${path}`);
    const everywhere = common.map((path) => [path, read(path)]), changed = otherFiles();
    const results = await Promise.race([exchanges(helpers), Promise.all(shares.map((own, i) => helpers[i].call(
      { steps: JSON.stringify(list), share: new Map([...own.map((path) => [path, read(path)]), ...everywhere]), changed,
        rank: i, count: shares.length }, (step, note) => report(steps + step, note))))]);
    steps += list.length;
    const shared = new Map();
    results.forEach((result, i) => {
      const own = new Set(shares[i]);
      for (const path of result.gone) {
        if (!own.has(path)) throw new Error(`${path} was deleted by a pass that works file by file`);
        FS.unlink(`${GENERATED}/${path}`);
      }
      for (const [path, bytes] of result.changed) {
        if (own.has(path)) FS.writeFile(`${GENERATED}/${path}`, bytes);
        else shared.set(path, [...(shared.get(path) ?? []), bytes]);
      }
    });
    for (const [path, texts] of shared) {
      const count = COPY.test(path) ? 1 : shares.length; // (a function's copy is made by one share)
      if (texts.length !== count || !texts.every((bytes) => same(bytes, texts[0]))) {
        const other = texts.find((bytes) => !same(bytes, texts[0])) ?? texts[0];
        const at = other.findIndex((byte, i) => byte !== texts[0][i]);
        const near = (bytes) => new TextDecoder().decode(bytes.slice(Math.max(0, at - 40), at + 80));
        throw new Error(`${path} differs between two shares (${texts.map(({ length }) => length)}): ${near(texts[0])} | ${near(other)}`);
      }
      FS.mkdirTree(`${GENERATED}/${path}`.replace(/\/[^/]*$/, ''));
      FS.writeFile(`${GENERATED}/${path}`, texts[0]);
    }
  });
  try {
    await py.runPythonAsync(`
import json
from pyodide.ffi import run_sync
os.environ['RENUT_POST_CODEGEN_JOBS'] = '${threads}'

class Groups(pass_groups.Groups):
    ranked = hasattr(pass_groups, 'RANKED')     # (a payload before 1.0.1 has none: its passes for the whole tree run here)
    shared = False

    def start(self, steps, log):
        if self.ranked and self.shared:     # (what the shares left in out/ is not here)
            sys.exit('localize: %s needs the whole tree after the shared passes (tools/pass_groups.py)' % steps[0][0])
        pass_groups.run_steps(steps)

    def flush(self):
        steps, self.held = self.held, []
        if steps:
            self.shared = True
            files = pass_groups.listing(self.gen)
            run_sync(run_shares(json.dumps({'steps': steps, 'shares': pass_groups.shares(files, self.jobs),
                                            'common': [f for f in files if not pass_groups.SHARED_OUT.match(f)]})))

pass_groups.Groups = Groups
import post_codegen
sys.argv = ['${ROOT}/tools/post_codegen.py']
post_codegen.main()`);
  } catch (error) {
    throw new Error([...log.slice(-12), String(error.message).slice(-1500)].join('\n'));
  } finally {
    for (const { worker } of helpers) worker.terminate();
  }
  return readTree(FS, GENERATED);
}

// Hands every helper what all of them sent, in their order, once the last one has. Only ever fails: when a helper is
// done while others wait for it.
function exchanges(helpers) {
  let got = [], count = 0;
  return new Promise((_, reject) => {
    const check = () => { if (count && helpers.some(({ done }) => done)) reject(new Error('the shares did not run the same passes')); };
    helpers.forEach((helper, i) => {
      helper.done = false;
      helper.onDone = check;
      helper.port.onmessage = ({ data }) => {
        got[i] = data;
        if (++count < helpers.length) { check(); return; }
        const all = got;
        got = []; count = 0;
        for (const { port } of helpers) port.postMessage(all);
      };
    });
  });
}

function startHelper(setup) {
  const worker = new Worker(new URL('./worker.js', import.meta.url), { type: 'module' });
  const { port1, port2 } = new MessageChannel();
  worker.postMessage({ setup: { ...setup, port: port2 } }, [port2]);
  const call = (args, onStep = () => {}) => new Promise((resolve, reject) => {
    worker.onmessage = ({ data }) => {
      if (data.step !== undefined) onStep(data.step, data.note);
      else if (data.error === undefined) resolve(data.result);
      else reject(new Error(data.error));
    };
    worker.onerror = (event) => { event.preventDefault(); reject(new Error(event.message ?? 'a helper could not start')); };
    worker.postMessage({ args: { task: 'localizeShare', ...args } });
  });
  const ready = call({});
  ready.catch(() => {});
  const helper = { worker, port: port1, done: false, onDone: () => {} };
  helper.call = async (args, onStep) => {
    await ready;
    const result = await call(args, onStep);
    helper.done = true;
    helper.onDone();
    return result;
  };
  return helper;
}
