// Startet das echte, installierte Chrome mit einem eigenen Profil und verbindet sich per CDP.
// Chrome wird als ganz normaler Prozess gestartet (ohne --enable-automation), damit sich die
// Sitzung für die Plattformen wie ein gewöhnlicher Browser verhält.
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { chromium } from 'playwright-core';

export const ROOT = path.resolve(import.meta.dirname, '..');
// Alle Nutzerdaten (Logins, Verlauf, Fehler-Screenshots) liegen außerhalb des Programmordners.
export const DATA_DIR =
  process.env.REELPOST_HOME || path.join(process.env.LOCALAPPDATA || path.join(ROOT, '.data'), 'ReelPost');
export const PROFILE_DIR = process.env.REELPOST_PROFILE || path.join(DATA_DIR, 'profile');
export const PORT = Number(process.env.REELPOST_PORT || 9333);
// Eigener Port für kurze Abfragen im Hintergrund (unsichtbares Chrome, z. B. die TikTok-Shop-Produktliste).
export const QUERY_PORT = Number(process.env.REELPOST_QUERY_PORT || PORT + 1);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

export function findChrome() {
  const env = process.env;
  const candidates = [
    env.REELPOST_CHROME,
    path.join(env.PROGRAMFILES || 'C:\\Program Files', 'Google\\Chrome\\Application\\chrome.exe'),
    path.join(env['PROGRAMFILES(X86)'] || 'C:\\Program Files (x86)', 'Google\\Chrome\\Application\\chrome.exe'),
    path.join(env.LOCALAPPDATA || '', 'Google\\Chrome\\Application\\chrome.exe'),
    path.join(env['PROGRAMFILES(X86)'] || 'C:\\Program Files (x86)', 'Microsoft\\Edge\\Application\\msedge.exe'),
    '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
    '/usr/bin/google-chrome',
  ].filter(Boolean);
  const found = candidates.find((p) => fs.existsSync(p));
  if (!found) {
    throw new Error('Chrome nicht gefunden. Setze REELPOST_CHROME auf den Pfad zur chrome.exe.');
  }
  return found;
}

/** Die Kennung eines gewöhnlichen Chrome derselben Version (Version aus dem Programmordner). */
function normalAgent() {
  try {
    const dir = path.dirname(findChrome());
    const version = fs.readdirSync(dir).find((d) => /^\d+\.\d+\.\d+\.\d+$/.test(d));
    if (!version || !/chrome\.exe$/i.test(findChrome())) return null;
    return `Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/${version.split('.')[0]}.0.0.0 Safari/537.36`;
  } catch {
    return null;
  }
}

async function cdpAlive(port = PORT) {
  try {
    const res = await fetch(`http://127.0.0.1:${port}/json/version`, { signal: AbortSignal.timeout(1500) });
    return res.ok;
  } catch {
    return false;
  }
}

/**
 * Räumt Tabs aus einem früheren Lauf (--keep-open) weg. Manche Seiten (z. B. ein offener
 * YouTube-Studio-Upload) blockieren sonst das erneute Verbinden. Läuft rein über die HTTP-Schnittstelle.
 */
async function closeLeftoverTabs() {
  const base = `http://127.0.0.1:${PORT}`;
  try {
    const targets = await (await fetch(`${base}/json/list`, { signal: AbortSignal.timeout(3000) })).json();
    const stale = targets.filter((t) => t.type === 'page' && !t.url.startsWith('about:'));
    if (!stale.length) return;
    await fetch(`${base}/json/new?about:blank`, { method: 'PUT', signal: AbortSignal.timeout(3000) });
    for (const t of stale) await fetch(`${base}/json/close/${t.id}`, { signal: AbortSignal.timeout(3000) }).catch(() => {});
    await sleep(800);
  } catch {
    /* nicht kritisch */
  }
}

/** Läuft gerade eine Hintergrund-Abfrage (Produktliste, Klicks), hält sie das Profil kurz besetzt – abwarten. */
async function queryIdle() {
  for (const deadline = Date.now() + 100_000; (await cdpAlive(QUERY_PORT)) && Date.now() < deadline; ) await sleep(300);
}

const BASE_ARGS = () => [
  `--user-data-dir=${PROFILE_DIR}`,
  '--no-first-run',
  '--no-default-browser-check',
  '--window-size=1440,1000',
];

/** Öffnet Chrome OHNE Fernsteuerung zum manuellen Einloggen. Kehrt zurück, wenn das Fenster geschlossen wird. */
export async function openForLogin(urls) {
  if (await cdpAlive()) {
    throw new Error('Es läuft noch ein reelpost-Chrome. Bitte dieses Fenster zuerst schließen.');
  }
  await queryIdle();
  fs.mkdirSync(PROFILE_DIR, { recursive: true });
  const child = spawn(findChrome(), [...BASE_ARGS(), ...urls], { stdio: 'ignore' });
  await new Promise((resolve, reject) => {
    child.once('exit', resolve);
    child.once('error', reject);
  });
}

/** Startet (oder übernimmt) Chrome mit Debug-Port und liefert den verbundenen Playwright-Kontext. */
export async function openBrowser() {
  let spawned = false;
  await queryIdle();
  if (!(await cdpAlive())) {
    fs.mkdirSync(PROFILE_DIR, { recursive: true });
    const child = spawn(
      findChrome(),
      [
        ...BASE_ARGS(),
        `--remote-debugging-port=${PORT}`,
        // Uploads sollen weiterlaufen, auch wenn das Fenster verdeckt oder der Tab im Hintergrund ist.
        '--disable-background-timer-throttling',
        '--disable-backgrounding-occluded-windows',
        '--disable-renderer-backgrounding',
        'about:blank',
      ],
      { stdio: 'ignore', detached: true },
    );
    child.unref();
    spawned = true;
    const deadline = Date.now() + 25_000;
    while (!(await cdpAlive())) {
      if (Date.now() > deadline) {
        throw new Error(
          'Chrome ließ sich nicht fernsteuerbar starten. Läuft noch ein Login-Fenster mit dem reelpost-Profil? ' +
            'Bitte alle reelpost-Chrome-Fenster schließen und erneut versuchen.',
        );
      }
      await sleep(300);
    }
  }
  if (!spawned) await closeLeftoverTabs();
  const browser = await chromium.connectOverCDP(`http://127.0.0.1:${PORT}`, { isLocal: true });
  const context = browser.contexts()[0];
  if (!context) throw new Error('Kein Browser-Kontext gefunden.');
  context.setDefaultTimeout(30_000);
  context.setDefaultNavigationTimeout(60_000);
  return { browser, context, spawned };
}

/**
 * Verbindung für eine kurze Abfrage ohne sichtbares Fenster: Läuft bereits ein ferngesteuertes Chrome,
 * wird es mitbenutzt; sonst startet Chrome unsichtbar mit demselben Profil. Es dient nur als Quelle der
 * Anmeldung (Cookies) – Seiten werden darin nicht geöffnet.
 */
export async function openForQuery() {
  let port = PORT;
  if (!(await cdpAlive(PORT))) {
    port = QUERY_PORT;
    if (!(await cdpAlive(port))) {
      fs.mkdirSync(PROFILE_DIR, { recursive: true });
      const child = spawn(
        findChrome(),
        [
          `--user-data-dir=${PROFILE_DIR}`,
          '--headless=new',
          `--remote-debugging-port=${port}`,
          '--no-first-run',
          '--no-default-browser-check',
          // Maße wie ein gewöhnliches Fenster auf einem Full-HD-Bildschirm mit Taskleiste
          // (ohne das meldet Chrome ein Fenster, das größer ist als sein eigener Bildschirm)
          '--window-size=1440,1000',
          '--screen-info={1920x1080 workAreaBottom=40}',
          // ohne „HeadlessChrome“ in der Kennung – auch für Anfragen, die nicht von einer Seite kommen
          ...(normalAgent() ? [`--user-agent=${normalAgent()}`] : []),
          'about:blank',
        ],
        { stdio: 'ignore', detached: true },
      );
      child.unref();
      const deadline = Date.now() + 20_000;
      while (!(await cdpAlive(port))) {
        if (Date.now() > deadline) throw new Error('Chrome ließ sich nicht starten. Ist noch ein ReelPost-Anmeldefenster offen?');
        await sleep(250);
      }
    }
  }
  const browser = await chromium.connectOverCDP(`http://127.0.0.1:${port}`, { isLocal: true });
  const context = browser.contexts()[0];
  if (!context) throw new Error('Kein Browser-Kontext gefunden.');
  return { browser, context, owned: port === QUERY_PORT, port };
}

/** Beendet Chrome sauber (damit Cookies/Sitzungen auf die Platte geschrieben werden). */
export async function quitBrowser(browser, port = PORT) {
  try {
    const session = await browser.newBrowserCDPSession();
    await session.send('Browser.close');
  } catch {
    /* schon zu */
  }
  const deadline = Date.now() + 8000;
  while ((await cdpAlive(port)) && Date.now() < deadline) await sleep(250);
}

/** Trennt nur die Verbindung, Chrome bleibt offen. */
export async function detach(browser) {
  try {
    await browser.close();
  } catch {
    /* egal */
  }
}
