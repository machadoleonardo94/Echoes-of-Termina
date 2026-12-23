import type { LightChange, Status } from './client';
import { ask, el, toast, type App } from './dom';

export function setupLights(app: App) {
  let hold = 0; // the mask's values are ignored until then, so a control does not jump back
  let timer = 0;
  const bright = el<HTMLInputElement>('bright'), count = el<HTMLInputElement>('count'), budget = el<HTMLInputElement>('budget');

  function choose(id: string, value: number) {
    for (const b of el(id).children) b.setAttribute('aria-checked', String(Number((b as HTMLElement).dataset.value) === value));
  }
  const isMask = (leds: number) => leds === 12 || leds === 28;

  function render(s: Status) {
    const l = s.lights;
    el('draw').textContent = l.ma ? `Up to about ${l.ma} mA at full white` : '';
    el('layout-note').textContent = isMask(l.count) ? '' : `Mask layouts need 12 or 28 LEDs. This mask is set to ${l.count}.`;
    el<HTMLButtonElement>('test-layout').disabled = !isMask(l.count) || l.layout === 0;
    if (Date.now() < hold) return;
    bright.value = String(l.bright);
    el('bright-text').textContent = `${l.bright}%`;
    choose('anim', l.anim);
    choose('layout', l.layout);
    budget.min = String(l.budgetMin);
    budget.max = String(l.budgetMax);
    if (!el('hardware').contains(document.activeElement)) { count.value = String(l.count); budget.value = String(l.budget); }
  }

  async function send(change: LightChange) {
    hold = Date.now() + 4000;
    if (!await app.act((c) => c.setLights(change))) hold = 0;
  }

  bright.addEventListener('input', () => {
    el('bright-text').textContent = `${bright.value}%`;
    hold = Date.now() + 4000;
    clearTimeout(timer);
    timer = window.setTimeout(() => void send({ bright: Number(bright.value) }), 250);
  });
  for (const id of ['anim', 'layout'] as const) {
    el(id).addEventListener('click', (e) => {
      const value = (e.target as HTMLElement).dataset.value;
      if (value === undefined) return;
      choose(id, Number(value));
      void send({ [id]: Number(value) });
    });
  }
  el('test-light').addEventListener('click', () => void app.act((c) => c.testLight()));
  el('test-layout').addEventListener('click', () => void app.act((c) => c.testLayout()));
  el('hardware').addEventListener('submit', async (e) => {
    e.preventDefault();
    const now = app.status()?.lights;
    if (!now) return;
    const change: LightChange = {};
    if (Number(count.value) !== now.count) change.count = Number(count.value);
    if (Number(budget.value) !== now.budget) change.budget = Number(budget.value);
    if (!Object.keys(change).length) { toast('Nothing changed'); return; }
    (document.activeElement as HTMLElement | null)?.blur();
    const text = [change.count && `${change.count} LEDs`, change.budget && `up to ${change.budget} mA`].filter(Boolean).join(', ');
    if (await ask({ title: 'Change the LED hardware?', text: `New setting: ${text}. A running lightshow stops when the number of LEDs changes.`, yes: 'Change' }) === null) return;
    if (await app.act((c) => c.setLights(change))) toast('Saved on the mask');
  });
  return { render };
}
