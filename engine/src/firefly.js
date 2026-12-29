// Adobe Firefly als zweite KI für Thumbnails – über das eigene Adobe-Abo im Browser, ohne API-Schlüssel.
// Die Anmeldung liegt im ReelPost-Chrome-Profil (wie bei den Plattformen). Bearbeitet wird auf firefly.adobe.com:
// Bild und Vorlagen als Referenz anhängen, Anweisung eintragen, generieren, Ergebnis abholen.
import { spawnSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { DATA_DIR } from './browser.js';
import { imageSize, MAX_REFS } from './codex.js';
import { plainPage, userAgent, walk } from './stats.js';
import { DEBUG_DIR, sleep } from './util.js';

export const HOME = 'https://firefly.adobe.com/';
const FILE = path.join(DATA_DIR, 'firefly.json');

/** Letzter bekannter Stand der Verbindung (ohne Netz). */
export function account() {
  try {
    const j = JSON.parse(fs.readFileSync(FILE, 'utf8'));
    return { known: true, loggedIn: Boolean(j.loggedIn), name: j.name || '', email: j.email || '', checkedAt: j.checkedAt || null };
  } catch {
    return { known: false, loggedIn: false, name: '', email: '', checkedAt: null };
  }
}

function remember(state) {
  fs.mkdirSync(DATA_DIR, { recursive: true });
  fs.writeFileSync(FILE, JSON.stringify({ ...state, checkedAt: new Date().toISOString() }, null, 1));
}

/** Wartet auf Adobes Anmeldedienst in der Seite und liefert { loggedIn, name, email }. */
async function signedIn(page) {
  let state = null;
  for (const deadline = Date.now() + 25_000; Date.now() < deadline; ) {
    state = await page
      .evaluate(async () => {
        const ims = window.adobeIMS;
        if (!ims || typeof ims.isSignedInUser !== 'function') return null;
        if (!ims.isSignedInUser()) return { loggedIn: false };
        let profile = {};
        try {
          profile = (await ims.getProfile()) || {};
        } catch {
          /* angemeldet, aber ohne Profil */
        }
        return { loggedIn: true, name: profile.displayName || profile.name || [profile.first_name, profile.last_name].filter(Boolean).join(' ') || '', email: profile.email || '' };
      })
      .catch(() => null);
    if (state?.loggedIn) return state;
    // abgemeldet gilt erst, wenn die Seite selbst „Anmelden“ anbietet (der Dienst meldet am Anfang kurz „nein“)
    if (state && (await page.getByRole('button', { name: /^(Anmelden|Sign in)$/ }).first().isVisible().catch(() => false))) return { loggedIn: false, name: '', email: '' };
    await sleep(500);
  }
  return { loggedIn: Boolean(state?.loggedIn), name: state?.name || '', email: state?.email || '' };
}

/** Prüft die Anmeldung bei Adobe (öffnet firefly.adobe.com im übergebenen Browser) und merkt sich das Ergebnis. */
export async function status(context, browser) {
  const page = await plainPage(context, browser);
  try {
    await page.goto(HOME, { waitUntil: 'domcontentloaded', timeout: 45_000 });
    const state = await signedIn(page);
    remember(state);
    return { known: true, ...state };
  } finally {
    await page.close().catch(() => {});
  }
}

async function dismissBanners(page) {
  for (const sel of ['#onetrust-reject-all-handler', 'button:has-text("Nicht aktivieren")', 'button:has-text("Don\'t Enable")']) {
    const b = page.locator(sel).first();
    if (await b.isVisible().catch(() => false)) {
      await b.click({ timeout: 3000 }).catch(() => {});
      break;
    }
  }
}

const stripQuery = (url) => String(url).split('?')[0].slice(0, 200);

/**
 * Lässt Firefly ein Bild nach einer Anweisung bearbeiten und legt das Ergebnis in `out` ab (PNG, Größe des Originals).
 * Braucht ein angemeldetes Adobe-Konto im ReelPost-Chrome; jede Bearbeitung verbraucht dort generative Credits.
 */
export async function editImage({ context, browser, image, out, prompt, refs = [], cancelFile, log = () => {}, timeoutMs = 300_000 }) {
  if (!fs.existsSync(image)) throw new Error(`Bild nicht gefunden: ${image}`);
  if (!String(prompt || '').trim()) throw new Error('Bitte beschreiben, was am Bild geändert werden soll.');
  for (const ref of refs) if (!fs.existsSync(ref)) throw new Error(`Vorlage nicht gefunden: ${ref}`);
  const size = imageSize(image);
  const files = [image, ...refs.slice(0, MAX_REFS)];
  const cancelled = () => Boolean(cancelFile && fs.existsSync(cancelFile));
  const instruction = [
    files.length > 1
      ? `Bearbeite das ERSTE Referenzbild. ${files.length === 2 ? 'Das zweite Bild ist eine Vorlage' : 'Die weiteren Bilder sind Vorlagen'} (z. B. ein Produktfoto): Baue das Gezeigte originalgetreu in das erste Bild ein, wie unten beschrieben.`
      : 'Bearbeite das Referenzbild.',
    'Es ist das Vorschaubild eines Hochkant-Videos: Seitenverhältnis und Bildausschnitt bleiben erhalten. Alles, was nicht ausdrücklich geändert werden soll, bleibt unverändert (Personen, Gesichter, Produkte, Schrift, Farben).',
    `Änderung: ${String(prompt).trim()}`,
  ].join(' ');

  const page = await plainPage(context, browser);
  const seenBefore = new Set();
  const found = { api: [], images: [] }; // Kandidaten für das Ergebnis
  let armed = 0;
  page.on('response', async (res) => {
    const url = res.url();
    const type = res.headers()['content-type'] || '';
    if (!armed) {
      if (/^image\//.test(type)) seenBefore.add(stripQuery(url));
      return;
    }
    try {
      if (/json/.test(type) && /adobe\.(io|com)|firefly/.test(url)) {
        const data = await res.json();
        walk(data, (o) => {
          for (const [key, value] of Object.entries(o)) {
            if (typeof value !== 'string' || !/^https:\/\//.test(value)) continue;
            if (/presigned|imageurl|image_url|^url$|^href$/i.test(key) && /presigned|\.(png|jpe?g|webp)(\?|$)|image/i.test(value)) found.api.push({ url: value, at: Date.now(), output: /output|result|generat/i.test(JSON.stringify(Object.keys(o))) || /output|result|generat/i.test(url) });
          }
        });
      } else if (/^image\/(png|jpeg|webp)/.test(type) && !seenBefore.has(stripQuery(url))) {
        const length = Number(res.headers()['content-length']) || (await res.body()).length;
        if (length > 120_000) found.images.push({ url, at: Date.now(), length });
      }
    } catch {
      /* Antwort war schon weg */
    }
  });

  const dump = async (reason) => {
    // Für die Fehlersuche: was die Seite zeigte und welche Bilder in Frage kamen (Adressen ohne Zugangsteil)
    try {
      fs.mkdirSync(DEBUG_DIR, { recursive: true });
      const stamp = new Date().toISOString().replace(/[:.]/g, '-');
      await page.screenshot({ path: path.join(DEBUG_DIR, `firefly-${stamp}.png`) }).catch(() => {});
      fs.writeFileSync(path.join(DEBUG_DIR, `firefly-${stamp}.json`), JSON.stringify({ reason, url: page.url(), api: found.api.map((c) => ({ ...c, url: stripQuery(c.url) })), images: found.images.map((c) => ({ ...c, url: stripQuery(c.url) })) }, null, 1));
      return path.join(DEBUG_DIR, `firefly-${stamp}.png`);
    } catch {
      return '';
    }
  };

  try {
    log('Firefly wird geöffnet …');
    await page.goto(HOME, { waitUntil: 'domcontentloaded', timeout: 45_000 });
    const state = await signedIn(page);
    if (!state.loggedIn) {
      remember(state);
      throw new Error('Adobe Firefly ist nicht verbunden – bitte unter „Konten“ verbinden.');
    }
    await dismissBanners(page);

    log('Bild und Anweisung eintragen …');
    // Referenzen einzeln anhängen (das Feld nimmt je Auswahl eine Datei); die erste ist das Thumbnail
    for (const file of files) {
      const input = page.locator('input[type="file"]').first();
      await input.waitFor({ state: 'attached', timeout: 30_000 });
      await input.setInputFiles(file);
      await sleep(2500);
    }
    const panel = page.locator('[data-testid="ugi-main-panel"]').first();
    const box = panel.locator('[role="textbox"], [contenteditable="true"], textarea').filter({ visible: true }).first();
    await box.waitFor({ state: 'visible', timeout: 20_000 });
    await box.click();
    await page.keyboard.insertText(instruction);
    await sleep(600);

    // Format: das Seitenverhältnis wählen, das dem Bild am nächsten kommt (Hochkant-Thumbnail → 9:16)
    if (size) {
      try {
        await page.locator('[data-testid="ugi-generative-settings-button"]').first().click({ timeout: 6000 });
        const picker = page.locator('sp-picker[data-testid="ugi-aspect-ratio-picker"]').first();
        await picker.waitFor({ state: 'visible', timeout: 6000 });
        const values = await picker.evaluate((el) => [...el.querySelectorAll('sp-menu-item')].map((i) => i.value));
        const want = size.width / size.height;
        const ratio = (v) => Number(v.split(':')[0]) / Number(v.split(':')[1]);
        const best = values.filter((v) => /^\d+:\d+$/.test(v)).sort((a, b) => Math.abs(Math.log(ratio(a) / want)) - Math.abs(Math.log(ratio(b) / want)))[0];
        if (best && (await picker.evaluate((el) => el.value)) !== best) {
          await picker.click();
          await page.locator('sp-menu-item').filter({ hasText: `(${best})` }).filter({ visible: true }).first().click({ timeout: 5000 });
          await sleep(500);
        }
        await page.keyboard.press('Escape').catch(() => {});
        await sleep(400);
      } catch {
        /* dann im voreingestellten Format – das Ergebnis wird ohnehin auf das Original zugeschnitten */
      }
    }
    if (cancelled()) throw new Error('Abgebrochen.');

    log('Firefly bearbeitet das Bild …');
    armed = Date.now();
    const go = page.locator('[data-testid="ugi-generate-button"]').filter({ visible: true }).first();
    if (await go.isVisible().catch(() => false)) await go.click();
    else {
      await box.click().catch(() => {});
      await page.keyboard.press('Enter');
    }

    // Ergebnis: am liebsten die Adresse aus Fireflys eigener Antwort, sonst das größte neu geladene Bild
    let pick = null;
    for (const deadline = Date.now() + timeoutMs; Date.now() < deadline && !pick; ) {
      if (cancelled()) throw new Error('Abgebrochen.');
      const api = found.api.filter((c) => c.output).at(-1);
      if (api && Date.now() - api.at > 1500) pick = api.url;
      else if (found.images.length && Date.now() - armed > 12_000 && Date.now() - Math.max(...found.images.map((c) => c.at)) > 5000) pick = [...found.images].sort((a, b) => b.length - a.length)[0].url;
      else await sleep(500);
    }
    if (!pick) {
      const shot = await dump('kein Ergebnis');
      throw new Error(`Firefly hat kein Bild geliefert.${shot ? ` Bildschirmfoto: ${shot}` : ''}`);
    }
    const res = await context.request.get(pick, { headers: { 'user-agent': userAgent(browser) }, timeout: 60_000 });
    if (!res.ok()) {
      await dump(`Abruf ${res.status()}`);
      throw new Error('Das Ergebnis von Firefly ließ sich nicht herunterladen.');
    }
    fs.mkdirSync(path.dirname(out), { recursive: true });
    const raw = `${out}.roh`;
    fs.writeFileSync(raw, await res.body());
    // auf die Größe des Originals bringen (wie bei Codex)
    const vf = size ? `scale=${size.width}:${size.height}:force_original_aspect_ratio=increase:flags=lanczos,crop=${size.width}:${size.height}` : 'null';
    const r = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-i', raw, '-vf', vf, '-frames:v', '1', out], { windowsHide: true });
    fs.rmSync(raw, { force: true });
    if (r.status !== 0 || !fs.existsSync(out)) throw new Error('Das Ergebnis von Firefly ließ sich nicht lesen.');
    return { out, ...(imageSize(out) || {}) };
  } finally {
    await page.close().catch(() => {});
    if (cancelFile) fs.rmSync(cancelFile, { force: true });
  }
}
