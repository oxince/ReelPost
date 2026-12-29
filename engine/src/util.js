import fs from 'node:fs';
import path from 'node:path';
import { DATA_DIR } from './browser.js';
import { isHuman } from './human.js';

export const DEBUG_DIR = path.join(DATA_DIR, 'debug');

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

/** Kleine, zufällige Pause – wirkt weniger maschinell und gibt der UI Zeit zu reagieren. */
export const pause = (min = 400, max = 1100) => sleep(min + Math.random() * (max - min));

export class NotLoggedInError extends Error {
  constructor(platform) {
    super(`Nicht eingeloggt bei ${platform}. Bitte "node src/cli.js login" ausführen und dort anmelden.`);
    this.name = 'NotLoggedInError';
  }
}

/**
 * Prüft, wo die Plattform nach dem Öffnen gelandet ist. Eine unbekannte Seite ist kein „nicht angemeldet“ –
 * meist hat die Plattform dann ihre Oberfläche geändert.
 */
export function assertLanded(where, wanted, name) {
  if (where === wanted) return;
  if (where === 'login') throw new NotLoggedInError(name);
  throw new Error(`${name}: Die Seite wurde nicht erkannt. Entweder lädt sie nicht oder ihre Oberfläche hat sich geändert.`);
}

/** Der letzte Klick ist raus, aber die Plattform hat den Erfolg nicht eindeutig bestätigt. */
export class UnconfirmedError extends Error {
  constructor(message) {
    super(message);
    this.name = 'UnconfirmedError';
  }
}

export function makeLogger(name) {
  return (msg) => {
    const t = new Date().toLocaleTimeString('de-DE');
    console.log(`[${t}] ${name.padEnd(9)} ${msg}`);
  };
}

/**
 * Wartet, bis einer der Locator sichtbar ist, und gibt ihn zurück (sonst null).
 * Locator werden in Reihenfolge geprüft; der erste sichtbare gewinnt.
 */
export async function firstVisible(locators, timeout = 10_000) {
  const list = (Array.isArray(locators) ? locators : [locators]).filter(Boolean);
  const deadline = Date.now() + timeout;
  for (;;) {
    for (const loc of list) {
      // Oft liegen unsichtbare Duplikate im DOM – deshalb den ersten SICHTBAREN Treffer nehmen.
      const el = loc.filter({ visible: true }).first();
      if (await el.isVisible().catch(() => false)) return el;
    }
    if (Date.now() >= deadline) return null;
    await sleep(250);
  }
}

/** Wie firstVisible, wirft aber mit sprechender Meldung, wenn nichts gefunden wird. */
export async function need(locators, what, timeout = 20_000) {
  const el = await firstVisible(locators, timeout);
  if (!el) throw new Error(`Element nicht gefunden: ${what}. Die Oberfläche hat sich vermutlich geändert.`);
  return el;
}

/** Klickt den ersten sichtbaren Treffer, falls vorhanden. Gibt true zurück, wenn geklickt wurde. */
export async function clickIfVisible(locators, timeout = 2000) {
  const el = await firstVisible(locators, timeout);
  if (!el) return false;
  await el.click({ timeout: 5000 }).catch(() => {});
  return true;
}

/** Wartet, bis fn() etwas Wahres liefert. Gibt den Wert zurück oder null bei Timeout. */
export async function waitFor(fn, { timeout = 30_000, interval = 500 } = {}) {
  const deadline = Date.now() + timeout;
  for (;;) {
    let value = null;
    try {
      value = await fn();
    } catch (err) {
      if (err?.fatal) throw err; // echte Fehlermeldung der Plattform, nicht weiter warten
    }
    if (value) return value;
    if (Date.now() >= deadline) return null;
    await sleep(interval);
  }
}

/** Fehler, der ein waitFor sofort abbricht (z. B. eine Fehlermeldung der Plattform). */
export function fatal(message) {
  const err = new Error(message);
  err.fatal = true;
  return err;
}

/** Kürzt auf höchstens max Zeichen (UTF-16, so zählen die Plattformen), ohne ein Emoji zu zerschneiden. */
export function clip(text, max) {
  const str = String(text);
  if (str.length <= max) return str;
  let out = '';
  for (const { segment } of new Intl.Segmenter(undefined, { granularity: 'grapheme' }).segment(str)) {
    if (out.length + segment.length > max) break;
    out += segment;
  }
  return out;
}

/** Leert ein contenteditable-/Eingabefeld und fügt Text zeilenweise ein (Enter zwischen Zeilen). */
export async function replaceText(page, locator, text, { newline = 'Enter' } = {}) {
  await locator.click();
  await pause(200, 400);
  await page.keyboard.press('Control+A');
  await page.keyboard.press('Backspace');
  await pause(150, 300);
  const lines = String(text).split(/\r?\n/);
  for (let i = 0; i < lines.length; i++) {
    if (i > 0) await page.keyboard.press(newline);
    if (lines[i] && isHuman(page)) {
      // getippt statt eingefügt; nach einem Hashtag am Zeilenende schließt ein Leerzeichen die Vorschlagsliste,
      // sonst würde Enter einen Vorschlag übernehmen
      await page.keyboard.type(lines[i]);
      if (i < lines.length - 1 && /[#@]\S+$/.test(lines[i])) await page.keyboard.type(' ');
    } else if (lines[i]) await page.keyboard.insertText(lines[i]);
    await sleep(60);
  }
}

/** Screenshot + HTML für die Fehlersuche ablegen. Gibt den Screenshot-Pfad zurück. */
export async function snapshot(page, platform, label) {
  try {
    fs.mkdirSync(DEBUG_DIR, { recursive: true });
    const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
    const base = path.join(DEBUG_DIR, `${stamp}-${platform}-${label}`);
    await page.screenshot({ path: `${base}.png` });
    const html = await page.content().catch(() => '');
    if (html) fs.writeFileSync(`${base}.html`, html);
    return `${base}.png`;
  } catch {
    return null;
  }
}

/** Regex-Helfer: exakter Buttontext in mehreren Sprachen. */
export const exact = (...words) => new RegExp(`^\\s*(${words.join('|')})\\s*$`, 'i');
