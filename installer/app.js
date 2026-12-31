import { ROOT, cardEntries, hasInstallFiles, readDisc, readDlc, readTitleUpdate, writeDirectory, writeZip } from './core.js';
import { STAGES, build } from './builder.js';
import { customIcon, withIcon } from './icon.js';
import { downloadSize, loadRelease } from './release.js';

const $ = (id) => document.getElementById(id);
const state = { release: null, disc: null, update: null, built: null, dlc: null, icon: null, busy: null, written: false }; // busy: 'build' or 'write'
const canSave = 'showDirectoryPicker' in window && 'showSaveFilePicker' in window;

// The chart: longitude west and latitude north to its own units. Islands are drawn larger than they are.
const at = (west, north) => [(180 - west) * 40, (30 - north) * 43.8];
const ISLES = [[155.5, 19.6, 26], [156.3, 20.8, 14], [157, 21.13, 8], [158, 21.45, 12], [159.5, 22.05, 11], [160.15, 21.9, 5], [161.92, 23.06, 3],
  [164.7, 23.57, 3], [166.15, 23.75, 4], [168, 25, 3], [170.6, 25.4, 4], [171.73, 25.77, 4], [173.97, 26.06, 4], [175.83, 27.83, 5], [177.35, 28.2, 6], [178.33, 28.42, 4]];
const STOPS = [at(158.3, 21.9), at(162.6, 24.6), at(167.4, 26.4), at(172.4, 27.7), at(177, 28.45)];
const NAMES = ['', 'disc', 'update', 'build', ''];
const line = (points) => 'M' + points.map((p) => p.map(Math.round).join(' ')).join('L');

function drawChart() {
  const svg = [];
  for (let west = 175; west > 155; west -= 5) svg.push(`<path d="M${at(west, 0)[0]} 0V500"/><text x="${at(west, 0)[0] + 6}" y="490">${west}°W</text>`);
  for (const north of [20, 25]) svg.push(`<path d="M0 ${at(0, north)[1]}H1040"/><text x="8" y="${at(0, north)[1] - 7}">${north}°N</text>`);
  $('grid').innerHTML = svg.join('');
  // The chart's edge: black and white, two degrees of longitude and one of latitude to a piece.
  const edge = ['<path d="M0 0H1040V500H0z"/>'];
  for (let x = 0; x < 1040; x += 160) for (const y of [-16, 500]) edge.push(`<rect x="${x}" y="${y}" width="80" height="16"/>`);
  for (let y = 18; y < 500; y += 87.6) for (const x of [-16, 1040]) edge.push(`<rect x="${x}" y="${y}" width="16" height="43.8"/>`);
  $('frame').innerHTML = edge.join('');
  $('isles').innerHTML = ISLES.map(([w, n, r]) => `<circle cx="${at(w, n)[0]}" cy="${at(w, n)[1]}" r="${r}"/>`).join('') +
    '<text class="place" x="866" y="432" text-anchor="end">Pearl Harbor</text><text class="place" x="60" y="128">Midway</text>';
  $('course').setAttribute('d', line(STOPS));
}

function refresh() {
  const done = state.written ? 4 : state.built ? 3 : state.update && state.disc ? 2 : state.disc ? 1 : 0;
  ['s1', 's2', 's3', 's4'].forEach((id, i) => {
    $(id).className = 'step ' + (i < done ? 'finished' : i === done ? 'active' : 'locked');
  });
  $('tu-drop').disabled = !state.disc;
  $('disc-change').hidden = $('tu-change').hidden = Boolean(state.busy);
  for (const kind of ['dlc', 'icon']) $(kind + '-drop').disabled = $(kind + '-change').hidden = $(kind + '-remove').hidden = state.busy === 'write';
  for (const [kind, item] of [['disc', state.disc], ['tu', state.update], ['dlc', state.dlc], ['icon', state.icon]]) {
    $(kind + '-drop').hidden = Boolean(item);
    $(kind + '-found').hidden = !item;
  }
  $('build-start').hidden = $('build-state').hidden = state.busy === 'build' || Boolean(state.built);
  $('build-start').disabled = !state.release || !state.update;
  $('build-progress').hidden = state.busy !== 'build';
  $('write-sd').disabled = $('write-zip').disabled = !state.built || !canSave || Boolean(state.busy);
  $('write-progress').hidden = state.busy !== 'write' && !state.written;
  $('build-found').hidden = !state.built;
  if (state.disc?.size) $('size').textContent = ((state.disc.size + (state.dlc?.file.size ?? 0)) / 1e9).toFixed(1) + ' GB';
  // The ship stands above the course at the last finished step.
  const [x, y] = STOPS[done];
  $('ship').setAttribute('transform', `translate(${x - 105} ${y - 50})`);
  $('sailed').setAttribute('d', line(STOPS.slice(0, done + 1)));
  $('marks').innerHTML = STOPS.map(([cx, cy], i) => `<circle class="${i <= done ? 'past' : ''}" cx="${cx}" cy="${cy}" r="7"/>` +
    (NAMES[i] ? `<text x="${cx - 4}" y="${cy + 32}" text-anchor="middle">${NAMES[i]}</text>` : '')).join('');
}

function picker(kind, read) {
  const drop = $(kind + '-drop'), input = $(kind + '-input'), prompt = drop.textContent;
  const take = async (file) => {
    if (!file || drop.disabled || state.busy && kind !== 'dlc' && kind !== 'icon') return;
    $(kind + '-error').hidden = true;
    drop.textContent = 'Checking ' + file.name + '…';
    try {
      await read(file);
    } catch (error) {
      $(kind + '-error').textContent = error.message;
      $(kind + '-error').hidden = false;
    }
    drop.textContent = prompt;
    refresh();
  };
  drop.addEventListener('click', () => input.click());
  $(kind + '-change').addEventListener('click', () => input.click());
  input.addEventListener('change', () => { take(input.files[0]); input.value = ''; });
  drop.addEventListener('dragover', (e) => { e.preventDefault(); drop.classList.add('over'); });
  drop.addEventListener('dragleave', () => drop.classList.remove('over'));
  drop.addEventListener('drop', (e) => { e.preventDefault(); drop.classList.remove('over'); take(e.dataTransfer.files[0]); });
}

picker('disc', async (file) => {
  const disc = await readDisc(file);
  state.disc = { ...disc, file };
  state.update = state.built = null;
  $('disc-note').textContent = '· USA and Europe · ' + (file.size / 1e9).toFixed(1) + ' GB image';
});
picker('tu', async (file) => {
  state.update = await readTitleUpdate(file);
  state.built = null;
  $('tu-note').textContent = '· ' + file.name;
});

picker('dlc', async (file) => {
  state.dlc = await readDlc(file);
  $('dlc-title').textContent = state.dlc.name;
  $('dlc-note').textContent = '· ' + (file.size / 1e6).toFixed(0) + ' MB';
});
picker('icon', async (file) => {
  const icon = await customIcon(file);
  state.icon = icon.jpeg;
  URL.revokeObjectURL($('icon-preview').src);
  $('icon-preview').src = URL.createObjectURL(new Blob([icon.jpeg], { type: 'image/jpeg' }));
  $('icon-title').textContent = file.name;
  $('icon-note').textContent = `· ${icon.width}×${icon.height}` + (icon.cropped ? ', cut to a square from the middle' : '') +
    (icon.small ? '. It is smaller than 256×256, so it will look blurry.' : '');
});
for (const kind of ['dlc', 'icon']) $(kind + '-remove').addEventListener('click', () => { state[kind] = null; fail(kind); refresh(); });

function fail(where, error) {
  $(where + '-error').textContent = error?.message ?? '';
  $(where + '-error').hidden = !error;
}

const tasks = (current) => {
  $('tasks').innerHTML = STAGES.map((name, i) => `<li class="${i < current ? 'done' : i === current ? 'now' : ''}">${name}</li>`).join('');
};

let stop = null;
$('build-cancel').addEventListener('click', () => stop?.abort());
$('build-start').addEventListener('click', async () => {
  state.busy = 'build';
  stop = new AbortController();
  fail('build');
  tasks(0);
  refresh();
  const started = performance.now();
  try {
    const { files, kept } = await build({ release: state.release, disc: state.disc, update: state.update, signal: stop.signal, onStage: tasks,
      onProgress(fraction) {
        const percent = Math.floor(fraction * 100);
        $('bar').style.width = percent + '%';
        $('bar').parentElement.setAttribute('aria-valuenow', percent);
        $('build-note').textContent = percent + '% done. Keep this tab open.';
      } });
    state.built = files;
    const minutes = Math.max(1, Math.round((performance.now() - started) / 60000));
    $('build-title').textContent = kept ? 'Already built in this browser' : `Built in ${minutes} minute${minutes === 1 ? '' : 's'}`;
  } catch (error) {
    if (!stop.signal.aborted) fail('build', error);
  }
  state.busy = null;
  refresh();
});

async function write(kind) {
  const built = new Map(state.built); // the kept build stays as it is
  if (state.icon) built.set('midway-nx.nro', withIcon(built.get('midway-nx.nro'), state.icon));
  const list = cardEntries(state.disc.file, state.disc, state.update, built, state.dlc);
  const total = list.reduce((sum, { size }) => sum + size, 0), { signal } = new AbortController();
  let done = 0;
  const onFile = (path) => { $('write-note').textContent = path.slice(ROOT.length); };
  const onBytes = (count) => { $('write-bar').style.width = ((done += count) / total * 100).toFixed(1) + '%'; };
  const begin = () => { state.busy = 'write'; state.written = false; refresh(); };
  fail('write');
  try {
    if (kind === 'sd') {
      const root = await window.showDirectoryPicker({ id: 'sd', mode: 'readwrite' });
      begin();
      if (await hasInstallFiles(root) && !window.confirm(
        ROOT + ' already contains files. Reinstalling will replace midway-nx.toml and matching game files, ' +
        'including custom translations. Cancel to back them up first. Continue?'
      )) return;
      await writeDirectory(list, root, signal, onFile, onBytes);
    } else {
      const handle = await window.showSaveFilePicker({ suggestedName: 'midway-nx-sd.zip',
        types: [{ description: 'Zip', accept: { 'application/zip': ['.zip'] } }] });
      begin();
      const stream = await handle.createWritable();
      try {
        await writeZip(list, (data) => stream.write(data), signal, onFile, onBytes);
        await stream.close();
      } catch (error) {
        await stream.abort().catch(() => {});
        throw error;
      }
    }
    $('write-note').textContent = 'Done.';
    state.written = true;
  } catch (error) {
    if (error.name !== 'AbortError') fail('write', error);
  } finally {
    state.busy = null;
    refresh();
  }
}
$('write-sd').addEventListener('click', () => write('sd'));
$('write-zip').addEventListener('click', () => write('zip'));
window.addEventListener('beforeunload', (e) => { if (state.busy) e.preventDefault(); });

$('browser').hidden = canSave;
drawChart();
refresh();
loadRelease(new URL('.', location.href).href).then((release) => {
  state.release = release;
  $('build-state').textContent = `Version ${release.version} is ready to build. The first build downloads ${Math.ceil(downloadSize(release) / 1e6)} MB.`;
}, (error) => { $('build-state').textContent = error.message; }).then(refresh);
