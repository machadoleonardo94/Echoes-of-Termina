import { joinPath, nameProblem, parentPath, splitName, trackTitle, type Entry, type Folder } from './client';
import { ask, el, openMenu, reason, toast, type App } from './dom';
import { MaskUpload, type PickedFile } from './upload';

const HOME = '/Echoes/Music';
const ICONS = {
  folder: 'M10 4H4a2 2 0 0 0-2 2v12a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-8z',
  song: 'M12 3v10.6A4 4 0 1 0 14 17V7h4V3z',
  file: 'M6 2h8l6 6v12a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2zm7 1.5V9h5.5z',
  more: 'M12 8a2 2 0 1 0 0-4 2 2 0 0 0 0 4zm0 6a2 2 0 1 0 0-4 2 2 0 0 0 0 4zm0 6a2 2 0 1 0 0-4 2 2 0 0 0 0 4z',
};

export const sizeText = (bytes: number) =>
  bytes >= 1048576 ? `${(bytes / 1048576).toFixed(1)} MB` : bytes >= 1024 ? `${Math.round(bytes / 1024)} KB` : `${bytes} bytes`;

function icon(path: string) {
  const NS = 'http://www.w3.org/2000/svg';
  const svg = document.createElementNS(NS, 'svg'), p = document.createElementNS(NS, 'path');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  p.setAttribute('d', path);
  svg.append(p);
  return svg;
}

export function setupFiles(app: App, addDemoFile: (dir: string, name: string, size: number) => void) {
  let path = HOME;
  let folder: Folder | null = null;
  let moving: Entry | null = null;
  let request = 0;
  let uploading = false;
  let stopUploads = false;

  const label = (p: string) => (p === '/' ? 'SD card' : p.split('/').pop() ?? p);
  const playing = () => app.status()?.track ?? '';

  function render() {
    el('folder').textContent = label(path);
    el<HTMLButtonElement>('up').disabled = !folder?.parent;
    for (const chip of document.querySelectorAll<HTMLElement>('[data-folder]')) chip.setAttribute('aria-pressed', String(chip.dataset.folder === path));
    el('moving').hidden = !moving;
    if (moving) {
      el('moving-name').textContent = moving.name;
      el<HTMLButtonElement>('move-here').disabled = !folder || parentPath(moving.path) === path;
    }
    const words = el<HTMLInputElement>('filter').value.trim().toLowerCase();
    const shown = (folder?.entries ?? []).filter((e) => e.name.toLowerCase().includes(words));
    el('files').replaceChildren(...shown.map(row));
    if (folder) el('files-note').textContent = shown.length ? '' : words ? 'Nothing here matches.' : 'This folder is empty.';
    mark();
  }

  function row(entry: Entry) {
    const li = document.createElement('li');
    li.dataset.path = entry.path;
    const open = document.createElement('button');
    open.className = 'file';
    const text = document.createElement('span'), name = document.createElement('span'), info = document.createElement('small');
    name.className = 'name';
    name.textContent = entry.playable ? trackTitle(entry.path) : entry.name;
    info.textContent = entry.isDir ? 'Folder' : sizeText(entry.size);
    text.append(name, info);
    open.append(icon(entry.isDir ? ICONS.folder : entry.playable ? ICONS.song : ICONS.file), text);
    open.addEventListener('click', () => { if (entry.isDir) void go(entry.path); else if (entry.playable && !moving) void play(entry); else menu(entry); });
    li.append(open);
    if (!entry.locked && !moving) {
      const more = document.createElement('button');
      more.className = 'icon';
      more.setAttribute('aria-label', `Options for ${entry.name}`);
      more.append(icon(ICONS.more));
      more.addEventListener('click', () => menu(entry));
      li.append(more);
    }
    return li;
  }

  function mark() {
    const now = playing();
    for (const li of el('files').children) li.classList.toggle('now', now !== '' && (li as HTMLElement).dataset.path === now);
  }

  async function go(to: string) {
    const c = app.client(), mine = ++request;
    if (!c || uploading) return;
    if (to !== path) { el<HTMLInputElement>('filter').value = ''; folder = null; }
    path = to;
    if (!folder) { render(); el('files-note').textContent = 'Reading the card…'; }
    try {
      const f = await c.folder(to);
      if (mine !== request) return;
      folder = f;
      path = f.path;
      render();
    } catch (e) {
      if (mine !== request) return;
      folder = { path: to, parent: to === '/' ? null : parentPath(to), entries: [] };
      render();
      el('files-note').textContent = reason(e) === 'Not a directory' ? 'This folder is not on the card.' : `Could not read the card: ${reason(e)}`;
    }
  }

  async function change(run: Parameters<App['act']>[0], done: string) {
    if (await app.act(run)) toast(done);
    await go(path);
  }

  async function play(entry: Entry) {
    if (uploading) { toast('Wait for the upload to finish'); return; }
    if (await app.act((c) => c.play(entry.path), 1500)) toast(`Starting ${trackTitle(entry.path)}`);
  }

  function menu(entry: Entry) {
    if (moving || entry.locked) return;
    openMenu(entry.name, entry.isDir ? 'Folder' : sizeText(entry.size), [
      ...(entry.playable ? [{ label: 'Play', run: () => void play(entry) }] : []),
      { label: 'Rename', run: () => void rename(entry) },
      { label: 'Move', run: () => { moving = entry; render(); } },
      { label: 'Delete', danger: true, run: () => void remove(entry) },
    ]);
  }

  async function rename(entry: Entry) {
    const { stem, ext } = entry.isDir ? { stem: entry.name, ext: '' } : splitName(entry.name);
    const typed = await ask({ title: 'Rename', text: ext ? `The ${ext} ending stays.` : '', yes: 'Rename', value: stem, check: (v) => nameProblem(v + ext) ?? (v.trim() ? null : 'Enter a name') });
    if (typed === null || typed === stem) return;
    await change((c) => c.move(entry.path, joinPath(parentPath(entry.path), typed + ext)), 'Renamed');
  }

  async function remove(entry: Entry) {
    const text = entry.isDir ? 'Only an empty folder can be deleted.' : `${playing() === entry.path ? 'It is loaded in the player, which will stop. ' : ''}This cannot be undone.`;
    if (await ask({ title: `Delete ${entry.name}?`, text, yes: 'Delete' }) === null) return;
    await change((c) => c.remove(entry), 'Deleted');
  }

  async function add() {
    const c = app.client();
    if (!c || uploading) return;
    if (app.demo()) { addDemoFile(path, 'Uploaded song.mp3', 3565158); toast('Demo: added a pretend file'); await go(path); return; }
    if (app.status()?.state === 'playing') { toast('Stop the music first. The mask cannot play and receive files at once.'); return; }
    let files: PickedFile[];
    try { files = (await MaskUpload.pick()).files; } catch { toast('The file picker did not open'); return; }
    if (!files.length) return;
    const bad = files.find((f) => nameProblem(f.name) || f.size < 0);
    if (bad) { toast(`${bad.name}: ${nameProblem(bad.name) ?? 'its size is unknown; save it on the phone first'}`); return; }
    const taken = files.filter((f) => folder?.entries.some((e) => e.name.toLowerCase() === f.name.toLowerCase()));
    if (taken.length && await ask({ title: taken.length === 1 ? `Replace ${taken[0]!.name}?` : `Replace ${taken.length} files?`, text: 'The mask already has files with these names in this folder.', yes: 'Replace' }) === null) return;

    uploading = true; stopUploads = false;
    app.pausePolling(true);
    el('uploading').hidden = false;
    const listener = await MaskUpload.addListener('progress', (p) => {
      el('upload-fill').style.width = `${p.total ? (p.sent / p.total) * 100 : 100}%`;
      el('upload-state').textContent = p.sent >= p.total ? 'Writing to the card…' : `${sizeText(p.sent)} of ${sizeText(p.total)}`;
    });
    let done = 0, problem = '';
    for (const f of files) {
      if (stopUploads) break;
      el('upload-name').textContent = files.length > 1 ? `${f.name} (${done + 1} of ${files.length})` : f.name;
      el('upload-fill').style.width = '0';
      el('upload-state').textContent = 'Connecting…';
      try {
        const r = await MaskUpload.upload({ url: c.uploadUrl(path, f.name, f.size), uri: f.uri, name: f.name, size: f.size });
        if (r.status !== 200) { problem = r.body || `The mask answered ${r.status}`; break; }
        done += 1;
      } catch (e) { problem = e instanceof Error ? e.message : 'Upload failed'; break; }
    }
    await listener.remove();
    uploading = false;
    el('uploading').hidden = true;
    app.pausePolling(false);
    const count = `${done} of ${files.length} added`;
    toast(problem ? `${problem}. ${count}.` : stopUploads ? `Stopped. ${count}.` : `${done === 1 ? '1 file' : `${done} files`} added`);
    await go(path);
  }

  for (const chip of document.querySelectorAll<HTMLElement>('[data-folder]')) chip.addEventListener('click', () => void go(chip.dataset.folder!));
  el('up').addEventListener('click', () => { if (folder?.parent) void go(folder.parent); });
  el('refresh').addEventListener('click', () => void go(path));
  el('filter').addEventListener('input', render);
  el('add').addEventListener('click', () => void add());
  el('upload-cancel').addEventListener('click', () => { stopUploads = true; void MaskUpload.cancel(); });
  el('new-folder').addEventListener('click', async () => {
    const name = await ask({ title: 'New folder', yes: 'Create', value: '', check: nameProblem });
    if (name !== null) await change((c) => c.makeFolder(joinPath(path, name)), 'Folder created');
  });
  el('move-cancel').addEventListener('click', () => { moving = null; render(); });
  el('move-here').addEventListener('click', async () => {
    const entry = moving;
    if (!entry) return;
    moving = null;
    await change((c) => c.move(entry.path, joinPath(path, entry.name)), 'Moved');
  });

  return {
    open: () => void go(path),
    mark,
    reset: () => { request += 1; path = HOME; folder = null; moving = null; el('files').replaceChildren(); },
    /** Android's back button: true when it had something to undo here. */
    back: () => {
      if (moving) { moving = null; render(); return true; }
      if (folder?.parent && path !== HOME) { void go(folder.parent); return true; }
      return false;
    },
  };
}
