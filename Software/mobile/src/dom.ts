import { MaskError, type MaskClient, type Status } from './client';

export const el = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;

/** What a tab may use from the connection, so no tab holds a stale client. */
export interface App {
  client(): MaskClient | null;
  status(): Status | null;
  demo(): boolean;
  /** Runs an action, shows the mask's own explanation if it refuses, then refreshes. */
  act(run: (c: MaskClient) => Promise<void>, settleMs?: number): Promise<boolean>;
  /** Status polling off while something else needs the mask's only connection. */
  pausePolling(paused: boolean): void;
}

let toastTimer = 0;
export function toast(message: string) {
  el('toast').textContent = message;
  el('toast').hidden = false;
  clearTimeout(toastTimer);
  toastTimer = window.setTimeout(() => { el('toast').hidden = true; }, 5000);
}
export const reason = (e: unknown) => (e instanceof MaskError ? e.message : 'The mask did not answer');

export interface MenuAction { label: string; danger?: boolean; run: () => void }
export function openMenu(title: string, info: string, actions: MenuAction[]) {
  const menu = el<HTMLDialogElement>('menu');
  el('menu-title').textContent = title;
  el('menu-info').textContent = info;
  el('menu-actions').replaceChildren(...[...actions, { label: 'Close', run: () => undefined } as MenuAction].map((a) => {
    const b = document.createElement('button');
    b.textContent = a.label;
    if (a.danger) b.className = 'danger';
    b.addEventListener('click', () => { menu.close(); a.run(); });
    return b;
  }));
  menu.showModal();
}
el('menu').addEventListener('click', (e) => { if (e.target === el('menu')) el<HTMLDialogElement>('menu').close(); });

export interface Question { title: string; text?: string; yes: string; value?: string; check?: (value: string) => string | null }
/** Resolves with the text (or "" for a plain confirmation), or null when cancelled. */
export function ask(q: Question): Promise<string | null> {
  const dialog = el<HTMLDialogElement>('ask');
  const input = el<HTMLInputElement>('ask-input');
  const form = dialog.querySelector('form')!;
  el('ask-title').textContent = q.title;
  el('ask-text').textContent = q.text ?? '';
  el('ask-yes').textContent = q.yes;
  el('ask-error').textContent = '';
  input.hidden = q.value === undefined;
  input.value = q.value ?? '';
  return new Promise((resolve) => {
    let answer: string | null = null;
    form.onsubmit = (e) => {
      const problem = input.hidden ? null : (q.check?.(input.value) ?? null);
      if (problem) { e.preventDefault(); el('ask-error').textContent = problem; return; }
      answer = input.hidden ? '' : input.value;
    };
    el('ask-no').onclick = () => dialog.close();
    dialog.onclose = () => resolve(answer);
    dialog.showModal();
    if (!input.hidden) input.focus();
  });
}
