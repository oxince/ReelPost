#!/usr/bin/env node
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { parseArgs } from 'node:util';
import * as codex from './codex.js';
import * as firefly from './firefly.js';
import * as profiles from './profiles.js';
import * as schedule from './schedule.js';
import { humanize } from './human.js';
import { DATA_DIR, PROFILE_DIR, detach, openBrowser, openForLogin, openForQuery, quitBrowser } from './browser.js';
import * as facebook from './platforms/facebook.js';
import * as instagram from './platforms/instagram.js';
import * as tiktok from './platforms/tiktok.js';
import * as youtube from './platforms/youtube.js';
import * as stats from './stats.js';
import { NotLoggedInError, UnconfirmedError, clip, pause, snapshot } from './util.js';

const PLATFORMS = { youtube, tiktok, instagram, facebook };
const ALIASES = { yt: 'youtube', tt: 'tiktok', ig: 'instagram', insta: 'instagram', fb: 'facebook' };
const SHORT = { youtube: 'yt', tiktok: 'tt', instagram: 'ig', facebook: 'fb' };
const HISTORY_FILE = path.join(DATA_DIR, 'history.jsonl');
const ACCOUNTS_FILE = path.join(DATA_DIR, 'accounts.json');
const PRODUCTS_FILE = path.join(DATA_DIR, 'tiktok-products.json');
const COVERS_DIR = path.join(DATA_DIR, 'products');
const STATS_FILE = path.join(DATA_DIR, 'stats.json');
const LOCK_FILE = path.join(DATA_DIR, 'upload.lock');
const TIKTOK_AUTO_MS = 3 * 60 * 60 * 1000; // so selten fragt das automatische Auffrischen TikTok ab

const HELP = `reelpost – ein Reel auf YouTube, TikTok, Instagram und Facebook hochladen

  node src/cli.js login                    Browser öffnen und bei den Plattformen anmelden (einmalig)
  node src/cli.js check                    prüfen, ob alle Anmeldungen noch gültig sind
  node src/cli.js post <video> [Optionen]  Reel hochladen
  node src/cli.js schedule-add --job <datei.json> --at <zeit>   Post planen (Zeit als ISO, z. B. 2026-12-24T18:00)
  node src/cli.js schedule-list            geplante Posts anzeigen
  node src/cli.js schedule-remove --id <id>                     geplanten Post löschen
  node src/cli.js schedule-run --id <id> [--now]                geplanten Post ausführen (startet die Aufgabenplanung)
  node src/cli.js products                 TikTok-Shop-Produkte des Kontos auflisten (ohne Browserfenster)
  node src/cli.js stats [--auto]           Klicks (Aufrufe) der veröffentlichten Posts je Plattform holen (ohne Browserfenster;
                                           --auto: TikTok höchstens alle 3 Stunden)
  node src/cli.js profiles                 Name und Profilbild der Konten lesen, auf denen gepostet wird (ohne Browserfenster)
  node src/cli.js codex-status             zeigt, welches Codex-Konto (OpenAI) angemeldet ist
  node src/cli.js codex-login              Codex anmelden (öffnet den Browser)
  node src/cli.js thumb-ai --image <bild> --out <neu.png> --prompt "Änderung"   Bild von Codex per KI bearbeiten lassen
                                           (--ref <foto> gibt eine Vorlage mit, z. B. ein Produktfoto; bis zu 4)
                                           (--provider firefly nutzt Adobe Firefly statt Codex)
  node src/cli.js firefly-login            Adobe Firefly verbinden (öffnet Chrome zum Anmelden bei Adobe)
  node src/cli.js firefly-status           prüft, ob Adobe Firefly verbunden ist

Optionen für post:
  -c, --caption <text>     Beschreibung inkl. Hashtags (für alle Plattformen)
  -t, --title <text>       YouTube-Titel (Standard: erste Zeile der Beschreibung)
  -i, --thumbnail <bild>   Thumbnail/Cover als JPG oder PNG (am besten 1080×1920)
  -p, --platforms <liste>  z. B. "yt,tt,ig,fb" (Standard: alle)
      --visibility <v>     YouTube: public | unlisted | private (Standard: public)
      --tt-product <nr>    TikTok Shop: Produkt verknüpfen, mehrfach möglich. Eigener Name: "<nr>=Name im Video" (max. 30 Zeichen)
      --dry-run            alles ausfüllen, aber NICHT veröffentlichen
      --keep-open          Browser danach offen lassen
      --yt-caption, --tt-caption, --ig-caption, --fb-caption   abweichender Text je Plattform

Ohne --caption wird eine Textdatei neben dem Video gelesen: mein-reel.mp4 → mein-reel.txt
Ohne --thumbnail wird ein gleichnamiges Bild neben dem Video verwendet: mein-reel.jpg / .png

Für Programme: --json gibt Ereignisse zeilenweise als JSON aus, --job <datei.json> liest den Auftrag aus einer Datei.
`;

// ---------- Ausgabe: lesbar für Menschen oder als JSON-Zeilen für die App ----------
let jsonMode = false;
let sink = null; // zusätzlicher Empfänger aller Ereignisse (Protokoll eines geplanten Posts)
function emit(event) {
  if (sink) {
    try {
      sink(event);
    } catch {
      /* Protokoll ist Nebensache */
    }
  }
  if (jsonMode) process.stdout.write(`${JSON.stringify(event)}\n`);
}
function say(text) {
  if (!jsonMode) console.log(text);
}
function makeLog(p) {
  return (message) => {
    emit({ type: 'log', platform: p.key, message });
    if (!jsonMode) console.log(`[${new Date().toLocaleTimeString('de-DE')}] ${p.name.padEnd(9)} ${message}`);
  };
}

// ---------- kleine Datenablage ----------
function readAccounts() {
  try {
    return JSON.parse(fs.readFileSync(ACCOUNTS_FILE, 'utf8'));
  } catch {
    return {};
  }
}
function saveAccount(key, loggedIn) {
  const all = readAccounts();
  // Name und Profilbild bleiben stehen, bis sie neu gelesen werden
  all[key] = { ...(all[key] || {}), loggedIn, checkedAt: new Date().toISOString() };
  fs.mkdirSync(DATA_DIR, { recursive: true });
  fs.writeFileSync(ACCOUNTS_FILE, JSON.stringify(all, null, 2));
}
/** Merkt sich, auf welchem Konto je Plattform gepostet wird: { <plattform>: { name, handle, avatar } }. */
function saveProfiles(found) {
  const all = readAccounts();
  for (const [key, p] of Object.entries(found)) all[key] = { ...(all[key] || {}), name: p.name, handle: p.handle, avatar: p.avatar, profileAt: new Date().toISOString() };
  fs.mkdirSync(DATA_DIR, { recursive: true });
  fs.writeFileSync(ACCOUNTS_FILE, JSON.stringify(all, null, 2));
  for (const [key, p] of Object.entries(found)) {
    emit({ type: 'profile', platform: key, ...p });
    say(`   ${PLATFORMS[key].name.padEnd(9)} ${p.name}${p.handle && p.handle !== p.name ? `  ${p.handle}` : ''}`);
  }
}
/**
 * Schreibt einen Eintrag in den Verlauf; gibt es ihn (letzte Zeile, gleiche id) schon, wird er ersetzt.
 * So steht nach jeder fertigen Plattform der Stand auf der Platte – auch wenn der Upload danach abgebrochen wird.
 */
function saveHistory(entry) {
  fs.mkdirSync(DATA_DIR, { recursive: true });
  let text = '';
  try {
    text = fs.readFileSync(HISTORY_FILE, 'utf8');
  } catch (err) {
    if (err.code !== 'ENOENT') throw err;
  }
  const lines = text.split(/\r?\n/).filter((l) => l.trim());
  const line = JSON.stringify(entry);
  let last = null;
  try {
    last = JSON.parse(lines.at(-1) ?? 'null');
  } catch {
    /* kaputte Zeile bleibt stehen */
  }
  if (last?.id !== entry.id) {
    fs.appendFileSync(HISTORY_FILE, `${text && !text.endsWith('\n') ? '\n' : ''}${line}\n`);
    return;
  }
  lines[lines.length - 1] = line;
  schedule.replaceFile(HISTORY_FILE, `${lines.join('\n')}\n`);
}

// ---------- immer nur ein Upload gleichzeitig (App und geplante Posts teilen sich Chrome) ----------
function lockHolder() {
  try {
    const pid = Number(fs.readFileSync(LOCK_FILE, 'utf8'));
    if (pid && pid !== process.pid && schedule.pidAlive(pid)) return pid;
  } catch {
    /* keine Sperre */
  }
  return 0;
}
function takeLock() {
  fs.mkdirSync(DATA_DIR, { recursive: true });
  for (let i = 0; i < 5; i++) {
    try {
      fs.writeFileSync(LOCK_FILE, String(process.pid), { flag: 'wx' });
      return true;
    } catch (err) {
      if (err.code !== 'EEXIST') throw err;
      if (lockHolder()) return false;
      fs.rmSync(LOCK_FILE, { force: true }); // verwaist: der Prozess lebt nicht mehr
    }
  }
  return false;
}
function releaseLock() {
  try {
    if (Number(fs.readFileSync(LOCK_FILE, 'utf8')) === process.pid) fs.rmSync(LOCK_FILE, { force: true });
  } catch {
    /* schon weg */
  }
}
/** Hintergrund-Abfragen würden sonst Tabs im Chrome öffnen, das gerade hochlädt. */
function assertNoUpload() {
  if (lockHolder()) throw new Error(BUSY);
}
const BUSY = 'Gerade läuft schon ein Upload (zum Beispiel ein geplanter Post). Bitte warten, bis er fertig ist.';

function resolvePlatforms(list) {
  if (!list || (Array.isArray(list) && !list.length)) return Object.values(PLATFORMS);
  const items = Array.isArray(list) ? list : list.split(/[,\s]+/);
  return items.filter(Boolean).map((raw) => {
    const k = ALIASES[String(raw).toLowerCase()] || String(raw).toLowerCase();
    if (!PLATFORMS[k]) throw new Error(`Unbekannte Plattform: ${raw} (möglich: yt, tt, ig, fb)`);
    return PLATFORMS[k];
  });
}

function probe(file) {
  try {
    const out = execFileSync(
      'ffprobe',
      ['-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height:stream_side_data=rotation:format=duration', '-of', 'json', file],
      { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'], windowsHide: true },
    );
    const json = JSON.parse(out);
    let { width, height, side_data_list: side = [] } = json.streams?.[0] || {};
    // Handys speichern Hochkant oft quer mit einem Drehhinweis
    if (side.some((d) => Math.abs(d.rotation) % 180 === 90)) [width, height] = [height, width];
    return { width, height, duration: Number(json.format?.duration) };
  } catch {
    return null; // ffprobe fehlt – dann eben ohne Prüfung
  }
}

function videoWarnings(file) {
  const warnings = [];
  const info = probe(file);
  if (!info?.width) return warnings;
  const { width, height, duration } = info;
  if (width >= height) warnings.push(`Video ist ${width}×${height} (nicht hochkant) – YouTube behandelt es dann nicht als Short.`);
  if (duration > 180) warnings.push(`Video ist ${Math.round(duration)} s lang – über 3 Minuten wird es auf YouTube kein Short.`);
  if (duration > 90) warnings.push(`Video ist ${Math.round(duration)} s lang – Facebook-Reels sind teils auf 90 s begrenzt.`);
  if (duration < 3) warnings.push('Video ist kürzer als 3 s – Facebook/Instagram lehnen das ab.');
  return warnings;
}

async function cmdLogin() {
  say('Chrome öffnet sich mit einem eigenen Profil.');
  say('Bitte in jedem der vier Tabs anmelden, Cookie-Banner wegklicken und danach das Chrome-Fenster schließen.\n');
  emit({ type: 'start', command: 'login' });
  await openForLogin(Object.values(PLATFORMS).map((p) => p.loginUrl));
  say('Fenster geschlossen – Anmeldungen sind gespeichert. Weiter mit: node src/cli.js check');
  emit({ type: 'done', ok: true });
}

async function cmdCheck(values) {
  const platforms = resolvePlatforms(values.platforms);
  emit({ type: 'start', command: 'check', platforms: platforms.map((p) => p.key) });
  const { browser, context } = await openBrowser();
  let allOk = true;
  const loggedIn = [];
  try {
    for (const p of platforms) {
      emit({ type: 'platform', platform: p.key, state: 'running' });
      const page = await context.newPage();
      let ok = false;
      try {
        ok = await p.isLoggedIn(page);
      } catch {
        ok = false;
      }
      saveAccount(p.key, ok);
      emit({ type: 'account', platform: p.key, loggedIn: ok });
      say(`${ok ? '✅' : '❌'} ${p.name}${ok ? '' : '  → nicht angemeldet'}`);
      allOk &&= ok;
      if (ok) loggedIn.push(p.key);
      await page.close().catch(() => {});
    }
    // auf welchem Konto gepostet wird
    if (loggedIn.length) saveProfiles(await profiles.collect({ context, browser, only: loggedIn }).catch(() => ({})));
    // Adobe Firefly nur prüfen, wenn es schon einmal verbunden wurde
    if (firefly.account().loggedIn && !values.platforms) emit({ type: 'firefly', ...(await firefly.status(context, browser).catch(() => firefly.account())) });
  } finally {
    if (values['keep-open']) await detach(browser);
    else await quitBrowser(browser);
  }
  if (!allOk) {
    say('\nFehlende Anmeldungen nachholen mit: node src/cli.js login');
    process.exitCode = 1;
  }
  emit({ type: 'done', ok: allOk });
}

/** Lädt die Produktbilder klein als JPG herunter; liefert den Dateipfad je Produkt. */
async function fetchCovers(products) {
  fs.mkdirSync(COVERS_DIR, { recursive: true });
  const keep = new Set();
  const queue = [...products];
  const worker = async () => {
    for (let p = queue.shift(); p; p = queue.shift()) {
      const url = p.coverUrl;
      delete p.coverUrl;
      p.cover = '';
      const key = (url.match(/\/([0-9a-f]{16,})~/i) || [])[1];
      if (!key) continue;
      const file = path.join(COVERS_DIR, `${key}.jpg`);
      keep.add(path.basename(file));
      if (!fs.existsSync(file)) {
        // erst die kleine JPG-Fassung, sonst das Bild, wie TikTok es liefert
        for (const candidate of [url.replace(/~tplv-([a-z0-9]+)-[^?]+/i, '~tplv-$1-resize-jpeg:200:200.jpeg'), url]) {
          try {
            const res = await fetch(candidate, { signal: AbortSignal.timeout(15_000) });
            if (!res.ok || !/image\/(jpeg|png)/.test(res.headers.get('content-type') || '')) continue;
            const data = Buffer.from(await res.arrayBuffer());
            if (data.length > 4_000_000) continue;
            fs.writeFileSync(file, data);
            break;
          } catch {
            /* nächster Versuch */
          }
        }
      }
      if (fs.existsSync(file)) p.cover = file;
    }
  };
  await Promise.all(Array.from({ length: 6 }, worker));
  for (const f of fs.readdirSync(COVERS_DIR)) if (!keep.has(f)) fs.rmSync(path.join(COVERS_DIR, f), { force: true });
}

async function cmdProducts() {
  emit({ type: 'start', command: 'products' });
  assertNoUpload();
  const { browser, context, owned, port } = await openForQuery();
  let result;
  try {
    result = await tiktok.listProducts(context, browser);
  } finally {
    if (owned) await quitBrowser(browser, port);
    else await detach(browser);
  }
  await fetchCovers(result.products);
  const data = { fetchedAt: new Date().toISOString(), nameMax: tiktok.PRODUCT_NAME_MAX, ...result };
  fs.mkdirSync(DATA_DIR, { recursive: true });
  fs.writeFileSync(PRODUCTS_FILE, JSON.stringify(data, null, 1));
  emit({ type: 'products', shop: data.shop, count: data.products.length, file: PRODUCTS_FILE });
  if (!data.shop) say('Für dieses TikTok-Konto wurden keine verknüpfbaren Produkte gefunden (kein TikTok Shop oder nicht angemeldet).');
  for (const p of data.products) say(`${p.id}  ${p.price.padStart(9)}  ${String(p.stock ?? '').padStart(5)}  ${p.title}`);
  emit({ type: 'done', ok: true });
}

// ---------- Klicks: Aufrufzahlen der Posts aus dem Verlauf ----------
function readHistory() {
  let lines = [];
  try {
    lines = fs.readFileSync(HISTORY_FILE, 'utf8').split('\n');
  } catch {
    /* noch nichts gepostet */
  }
  const out = [];
  for (const line of lines) {
    try {
      const e = JSON.parse(line);
      if (e && !e.dryRun && Array.isArray(e.results)) out.push({ ...e, id: String(e.id || e.time) });
    } catch {
      /* leere oder kaputte Zeile */
    }
  }
  return out;
}

async function cmdStats(values) {
  emit({ type: 'start', command: 'stats' });
  assertNoUpload();
  const entries = readHistory();
  let previous = {};
  try {
    previous = JSON.parse(fs.readFileSync(STATS_FILE, 'utf8'));
  } catch {
    /* erste Abfrage */
  }
  let only = values.platforms ? resolvePlatforms(values.platforms).map((p) => p.key) : null;
  // Automatisch (die App frischt alle 15 Minuten auf): TikTok Studio nur alle paar Stunden öffnen.
  // Häufige unsichtbare Besuche fallen bei TikTok eher auf als ein Besuch, den man selbst anstößt.
  if (values.auto) {
    const last = Date.parse(previous.platforms?.tiktok?.at || '') || 0;
    if (Date.now() - last < TIKTOK_AUTO_MS) {
      only = (only || Object.keys(PLATFORMS)).filter((k) => k !== 'tiktok');
      say('TikTok: letzter Abruf ist noch frisch – diesmal ausgelassen.');
    }
  }
  let data = { updatedAt: new Date().toISOString(), platforms: previous.platforms || {}, posts: {} };
  if (entries.some((e) => e.results.some((r) => ['ok', 'unconfirmed'].includes(r.status)))) {
    const { browser, context, owned, port } = await openForQuery();
    try {
      data = await stats.collect({ context, browser, entries, previous, only, log: (m) => (emit({ type: 'log', message: m }), say(m)) });
    } finally {
      if (owned) await quitBrowser(browser, port);
      else await detach(browser);
    }
  }
  fs.mkdirSync(DATA_DIR, { recursive: true });
  fs.writeFileSync(STATS_FILE, JSON.stringify(data, null, 1));
  emit({ type: 'stats', file: STATS_FILE, posts: Object.keys(data.posts).length, platforms: data.platforms });

  const num = (v) => (v ? `${v.approx ? 'ca. ' : ''}${v.views.toLocaleString('de-DE')}` : '–').padStart(11);
  say(`\n${'Datum'.padEnd(17)} ${['YouTube', 'TikTok', 'Instagram', 'Facebook'].map((n) => n.padStart(11)).join(' ')}  Titel`);
  for (const e of entries.slice(-40).reverse()) {
    const row = data.posts[e.id] || {};
    say(`${new Date(e.time).toLocaleString('de-DE', { dateStyle: 'short', timeStyle: 'short' }).padEnd(17)} ${Object.keys(PLATFORMS).map((k) => num(row[k])).join(' ')}  ${e.title || path.basename(e.video || '')}`);
  }
  if (!entries.length) say('Noch keine veröffentlichten Posts im Verlauf.');
  emit({ type: 'done', ok: Object.values(data.platforms).every((p) => p.ok !== false) });
}

// ---------- Profile: auf welchem Konto gepostet wird ----------
async function cmdProfiles(values) {
  emit({ type: 'start', command: 'profiles' });
  assertNoUpload();
  const only = values.platforms ? resolvePlatforms(values.platforms).map((p) => p.key) : null;
  const { browser, context, owned, port } = await openForQuery();
  let found = {};
  try {
    found = await profiles.collect({ context, browser, only });
  } finally {
    if (owned) await quitBrowser(browser, port);
    else await detach(browser);
  }
  saveProfiles(found);
  if (!Object.keys(found).length) say('Kein Profil gefunden – sind die Konten angemeldet?');
  emit({ type: 'done', ok: true });
}

// ---------- Adobe Firefly: zweite KI für Thumbnails, über das eigene Adobe-Abo ----------
function showFirefly(acc) {
  emit({ type: 'firefly', ...acc });
  say(acc.loggedIn ? `Adobe Firefly verbunden${acc.name ? ` als ${acc.name}` : ''}.` : 'Adobe Firefly ist nicht verbunden: node src/cli.js firefly-login');
  return acc;
}

async function fireflyStatus() {
  const { browser, context, owned, port } = await openForQuery();
  try {
    return await firefly.status(context, browser);
  } finally {
    if (owned) await quitBrowser(browser, port);
    else await detach(browser);
  }
}

async function cmdFireflyStatus() {
  showFirefly(await fireflyStatus());
  emit({ type: 'done', ok: true });
}

async function cmdFireflyLogin() {
  say('Chrome öffnet sich – dort bei Adobe anmelden und danach das Chrome-Fenster schließen.');
  emit({ type: 'start', command: 'firefly' });
  await openForLogin([firefly.HOME]);
  const acc = showFirefly(await fireflyStatus());
  emit({ type: 'done', ok: acc.loggedIn });
}

// ---------- Codex: Konto und KI-Bildbearbeitung für Thumbnails ----------
function showCodex() {
  const acc = codex.account();
  emit({ type: 'codex', ...acc });
  if (!acc.installed) say('Die Codex-CLI ist nicht installiert (npm install -g @openai/codex).');
  else if (!acc.loggedIn) say('Codex ist installiert, aber nicht angemeldet: node src/cli.js codex-login');
  else say(`Codex angemeldet${acc.email ? ` als ${acc.email}` : ''}${acc.plan ? ` (ChatGPT ${acc.plan})` : acc.mode === 'apikey' ? ' (API-Schlüssel)' : ''}.`);
  return acc;
}

function cmdCodexStatus() {
  showCodex();
  emit({ type: 'done', ok: true });
}

async function cmdCodexLogin(values) {
  say('Der Browser öffnet sich – dort mit dem ChatGPT-Konto anmelden …');
  try {
    await codex.login({ cancelFile: values['cancel-file'] && path.resolve(values['cancel-file']) });
  } catch (err) {
    showCodex(); // gilt wieder: die Anmeldung von vorher
    throw err;
  }
  const acc = showCodex();
  emit({ type: 'done', ok: acc.loggedIn });
}

async function cmdThumbAi(values) {
  if (!values.image || !values.out) throw new Error('thumb-ai braucht --image <bild> und --out <neu.png>.');
  const prompt = values['prompt-file'] ? fs.readFileSync(values['prompt-file'], 'utf8').replace(/^\uFEFF/, '') : values.prompt;
  const started = Date.now();
  const job = { image: path.resolve(values.image), out: path.resolve(values.out), prompt, refs: (values.ref || []).map((f) => path.resolve(f)), cancelFile: values['cancel-file'] && path.resolve(values['cancel-file']), log: (m) => (emit({ type: 'log', message: m }), say(m)) };
  let result;
  if ((values.provider || 'codex') === 'firefly') {
    const { browser, context, owned, port } = await openForQuery();
    try {
      result = await firefly.editImage({ context, browser, ...job });
    } finally {
      if (owned) await quitBrowser(browser, port);
      else await detach(browser);
    }
  } else {
    result = await codex.editImage(job);
  }
  const seconds = Math.round((Date.now() - started) / 1000);
  emit({ type: 'thumb', ...result, seconds });
  say(`Fertig nach ${seconds} s: ${result.out}`);
  emit({ type: 'done', ok: true });
}

/** TikTok-Shop-Produkte eines Auftrags: [{ id, name, source }]. */
function resolveProducts(job, values) {
  let list = job.tiktokProducts;
  if (!list && values['tt-product']?.length) {
    let known = [];
    try {
      known = JSON.parse(fs.readFileSync(PRODUCTS_FILE, 'utf8')).products || [];
    } catch {
      /* Liste noch nie geladen */
    }
    list = values['tt-product'].map((raw) => {
      const [id, ...rest] = String(raw).split('=');
      const hit = known.find((p) => p.id === id.trim());
      return { id: id.trim(), name: rest.join('=').trim() || tiktok.shortName(hit?.title || ''), source: hit?.source || 'shop' };
    });
  }
  return (list || [])
    .filter((p) => p && /^\d{6,}$/.test(String(p.id)))
    .map((p) => ({ id: String(p.id), name: [...String(p.name || '').trim()].slice(0, tiktok.PRODUCT_NAME_MAX).join(''), source: p.source === 'showcase' ? 'showcase' : 'shop' }));
}

/** Führt Kommandozeile bzw. Job-Datei zu einem Auftrag zusammen. */
function buildJob(positionals, values) {
  const job = values.job ? JSON.parse(fs.readFileSync(values.job, 'utf8').replace(/^﻿/, '')) : {};
  const rawVideo = job.video ?? positionals[0];
  const file = rawVideo && path.resolve(rawVideo);
  if (!file || !fs.existsSync(file)) throw new Error(`Video nicht gefunden: ${rawVideo || '(keins angegeben)'}`);
  const stem = file.replace(/\.[^.]+$/, '');

  let caption = job.caption ?? values.caption;
  if (caption === undefined && fs.existsSync(`${stem}.txt`)) caption = fs.readFileSync(`${stem}.txt`, 'utf8').replace(/^﻿/, '');
  caption = String(caption ?? '').replace(/\\n/g, '\n').trim();
  if (!caption) throw new Error('Keine Beschreibung: --caption "…" angeben oder eine .txt-Datei neben das Video legen.');

  let thumbnail = job.thumbnail ?? values.thumbnail;
  if (thumbnail === undefined) thumbnail = ['.jpg', '.jpeg', '.png'].map((e) => stem + e).find((f) => fs.existsSync(f));
  if (thumbnail) {
    thumbnail = path.resolve(thumbnail);
    if (!fs.existsSync(thumbnail)) throw new Error(`Thumbnail nicht gefunden: ${thumbnail}`);
    if (!/\.(jpe?g|png)$/i.test(thumbnail)) throw new Error('Thumbnail muss eine JPG- oder PNG-Datei sein.');
  }

  const firstLine = caption.split(/\r?\n/).find((l) => l.trim()) || '';
  const title =
    (job.title ?? values.title ?? '').trim() ||
    clip(firstLine.replace(/#\S+/g, '').replace(/\s+/g, ' ').trim(), 100) ||
    path.basename(stem);

  const captions = { ...(job.captions || {}) };
  for (const [key, short] of Object.entries(SHORT)) {
    if (values[`${short}-caption`] !== undefined) captions[key] = values[`${short}-caption`];
  }

  return {
    file,
    caption,
    title,
    thumbnail: thumbnail || null,
    captions,
    products: resolveProducts(job, values),
    platforms: resolvePlatforms(job.platforms ?? values.platforms),
    visibility: job.visibility ?? values.visibility ?? 'public',
    dryRun: Boolean(job.dryRun ?? values['dry-run']),
    keepOpen: Boolean(job.keepOpen ?? values['keep-open']),
  };
}

async function cmdPost(positionals, values) {
  const job = buildJob(positionals, values);
  if (!takeLock()) throw new Error(BUSY);
  try {
    await runPost(job);
  } finally {
    releaseLock();
  }
}

/** Lädt einen Auftrag hoch. extra: { historyVideo, scheduledAt } für geplante Posts. Liefert die Ergebnisse. */
async function runPost(job, extra = {}) {
  const { file, platforms, dryRun } = job;

  const warnings = videoWarnings(file);
  for (const w of warnings) {
    emit({ type: 'warning', message: w });
    say(`⚠️  ${w}`);
  }
  emit({ type: 'start', command: 'post', platforms: platforms.map((p) => p.key), dryRun, video: file });
  say(`${dryRun ? 'PROBELAUF' : 'Upload'}: ${path.basename(file)} → ${platforms.map((p) => p.name).join(', ')}\n`);

  const { browser, context } = await openBrowser();
  const results = [];
  const entry = {
    id: Date.now().toString(36),
    time: '',
    video: extra.historyVideo || file,
    ...(extra.scheduledAt ? { scheduledAt: extra.scheduledAt } : {}),
    thumbnail: job.thumbnail,
    title: job.title,
    caption: job.caption,
    products: job.platforms.includes(tiktok) ? job.products : [],
    dryRun,
  };
  try {
    for (const p of platforms) {
      const log = makeLog(p);
      const post = {
        file,
        title: job.title,
        caption: (job.captions[p.key] || '').trim() || job.caption,
        thumbnail: job.thumbnail,
        visibility: job.visibility,
        products: p.key === 'tiktok' ? job.products : [],
      };
      emit({ type: 'platform', platform: p.key, state: 'running' });
      const page = humanize(await context.newPage());
      await page.bringToFront().catch(() => {});
      let result;
      try {
        const res = (await p.upload(page, post, { dryRun, log })) || {};
        const shot = dryRun ? await snapshot(page, p.key, 'probelauf') : null;
        log(dryRun ? 'Probelauf OK.' : 'Fertig.');
        result = { platform: p.key, status: dryRun ? 'dry' : 'ok', url: res.url || null, note: res.note || null, screenshot: shot, at: new Date().toISOString() };
        saveAccount(p.key, true);
        await pause(800, 1500);
        if (!job.keepOpen || !dryRun) await page.close().catch(() => {});
      } catch (err) {
        const shot = await snapshot(page, p.key, 'fehler');
        const message = String(err.message).split('\n')[0]; // Playwright hängt lange Protokolle an
        log(`FEHLER: ${message}`);
        const status = err instanceof UnconfirmedError ? 'unconfirmed' : err instanceof NotLoggedInError ? 'login' : 'fail';
        if (status === 'login') saveAccount(p.key, false);
        result = { platform: p.key, status, error: message, screenshot: shot, at: new Date().toISOString() };
        // Tab bei Fehlern offen lassen, wenn der Browser ohnehin offen bleibt – so kann man von Hand fertig machen.
        if (!job.keepOpen) await page.close().catch(() => {});
      }
      results.push(result);
      saveHistory({
        ...entry,
        time: new Date().toISOString(),
        // at: wann die Plattform fertig war – daran findet „stats“ den Post später wieder
        results: results.map(({ platform, status, url, error, at }) => ({ platform, status, url: url || null, error: error || null, at })),
      });
      emit({ type: 'platform', state: result.status, ...result });
    }
  } finally {
    if (job.keepOpen) await detach(browser);
    else await quitBrowser(browser);
  }

  const icon = { ok: '✅', dry: '🟡', unconfirmed: '❓', login: '🔑', fail: '❌' };
  const text = { ok: 'veröffentlicht', dry: 'Probelauf OK (nicht veröffentlicht)', unconfirmed: 'unbestätigt', login: 'nicht angemeldet', fail: 'fehlgeschlagen' };
  say('\nErgebnis');
  for (const r of results) {
    say(`  ${icon[r.status]} ${PLATFORMS[r.platform].name.padEnd(9)} ${text[r.status]}${r.url ? `  ${r.url}` : ''}`);
    if (r.error) say(`     ${r.error}`);
    if (r.note) say(`     ${r.note}`);
    if (r.screenshot) say(`     Screenshot: ${r.screenshot}`);
  }
  const allOk = results.every((r) => ['ok', 'dry'].includes(r.status));
  if (!allOk) process.exitCode = 1;
  emit({ type: 'done', ok: allOk });
  return { results, allOk };
}

// ---------- geplante Posts ----------
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function cmdScheduleAdd(values) {
  if (process.platform !== 'win32') throw new Error('Planen geht nur unter Windows.');
  if (!values.job) throw new Error('--job <datei.json> fehlt.');
  const at = new Date(values.at || '');
  if (Number.isNaN(at.getTime())) throw new Error(`Ungültiger Zeitpunkt: ${values.at || '(keiner)'}`);
  if (at.getTime() < Date.now() + 60_000) throw new Error('Der Zeitpunkt muss mindestens eine Minute in der Zukunft liegen.');
  if (at.getTime() > Date.now() + schedule.MAX_AHEAD_MS) throw new Error('Weiter als 60 Tage im Voraus lässt sich nicht planen.');

  const raw = JSON.parse(fs.readFileSync(values.job, 'utf8').replace(/^\uFEFF/, ''));
  const job = buildJob([], values); // prüft Video, Beschreibung und Thumbnail wie beim Posten
  let id = Date.now().toString(36);
  while (fs.existsSync(schedule.dirOf(id))) id = (Number.parseInt(id, 36) + 1).toString(36);
  const dir = schedule.dirOf(id);
  fs.mkdirSync(dir, { recursive: true });
  try {
    // eigene Kopien: der Entwurf (und sein Thumbnail-Ordner) wird danach geleert
    const video = schedule.storeFile(job.file, dir, 'video', { link: true });
    const thumbnail = job.thumbnail ? schedule.storeFile(job.thumbnail, dir, 'thumbnail') : '';
    schedule.writeItem(id, {
      ...raw,
      video,
      thumbnail,
      platforms: job.platforms.map((p) => p.key),
      id,
      at: at.toISOString(),
      createdAt: new Date().toISOString(),
      originalVideo: job.file,
      displayTitle: job.title,
      status: 'geplant',
    });
    schedule.registerTask(id, at);
  } catch (err) {
    fs.rmSync(dir, { recursive: true, force: true });
    throw err;
  }
  emit({ type: 'scheduled', id, at: at.toISOString() });
  say(`Geplant (${id}): ${at.toLocaleString('de-DE')} → ${job.platforms.map((p) => p.name).join(', ')}`);
  emit({ type: 'done', ok: true });
}

function cmdScheduleList() {
  const items = schedule.listItems().map((i) => ({ ...i, task: schedule.taskExists(i.id) }));
  if (jsonMode) emit({ type: 'schedule', items });
  else if (!items.length) say('Nichts geplant.');
  else for (const i of items) say(`${i.id}  ${new Date(i.at).toLocaleString('de-DE')}  ${i.status.padEnd(9)} ${i.title || path.basename(i.originalVideo || '')}${i.task ? '' : '  (keine Aufgabe)'}`);
}

function cmdScheduleRemove(values) {
  const item = schedule.readItem(values.id);
  if (!item) throw new Error('Diesen geplanten Post gibt es nicht mehr.');
  if (item.status === 'läuft' && schedule.pidAlive(item.pid)) throw new Error('Dieser Post wird gerade hochgeladen und lässt sich jetzt nicht löschen.');
  schedule.removeItem(item.id);
  say(`Gelöscht: ${item.id}`);
  emit({ type: 'done', ok: true });
}

async function cmdScheduleRun(values) {
  const id = values.id;
  const item = schedule.readItem(id);
  if (!item) throw new Error('Diesen geplanten Post gibt es nicht mehr.');
  const now = Boolean(values.now); // „Jetzt posten“ aus der App
  if (!now) {
    if (item.status !== 'geplant') return; // schon erledigt, gelöscht oder von Hand gestartet
    if (Date.now() - Date.parse(item.at) > schedule.LATE_LIMIT_MS) {
      // der PC war zur geplanten Zeit aus – so spät wird nicht mehr gepostet
      schedule.updateItem(id, { status: 'verpasst', error: 'Der PC war zur geplanten Zeit aus.' });
      schedule.deleteTask(id);
      return;
    }
  }
  if (item.status === 'läuft' && schedule.pidAlive(item.pid)) throw new Error('Dieser Post wird schon hochgeladen.');

  const logFile = path.join(schedule.dirOf(id), 'protokoll.jsonl');
  sink = (event) => {
    fs.appendFileSync(logFile, `${JSON.stringify({ at: new Date().toISOString(), ...event })}\n`);
    if (event.type === 'log' && event.platform) schedule.updateItem(id, { step: { platform: event.platform, message: event.message } });
  };

  // Läuft gerade ein anderer Upload (z. B. aus der App), bis zu einer Stunde warten
  if (!takeLock()) {
    if (now) throw new Error(BUSY);
    schedule.updateItem(id, { status: 'wartet', pid: process.pid });
    const deadline = Date.now() + 3600_000;
    while (!takeLock()) {
      if (Date.now() > deadline) {
        schedule.updateItem(id, { status: 'fehler', error: 'Ein anderer Upload lief über eine Stunde – nicht gepostet.' });
        schedule.deleteTask(id);
        return;
      }
      await sleep(5000);
    }
  }
  schedule.updateItem(id, { status: 'läuft', pid: process.pid, startedAt: new Date().toISOString(), error: null, step: null });
  try {
    const job = buildJob([], { job: path.join(schedule.dirOf(id), 'job.json') });
    const { results, allOk } = await runPost(job, { historyVideo: item.originalVideo, scheduledAt: item.at });
    schedule.deleteTask(id);
    // nur, was wirklich fehlschlug, kann erneut versucht werden („unbestätigt“ ist vermutlich online)
    const retry = results.filter((r) => r.status === 'fail' || r.status === 'login').map((r) => r.platform);
    if (allOk || !retry.length) {
      schedule.removeItem(id); // steht jetzt im Verlauf
    } else {
      const names = retry.map((k) => PLATFORMS[k].name).join(', ');
      schedule.updateItem(id, {
        status: 'fehler',
        platforms: retry,
        results,
        error: `Nicht gepostet auf: ${names}`,
        finishedAt: new Date().toISOString(),
        pid: null,
        step: null,
      });
    }
  } catch (err) {
    schedule.deleteTask(id);
    schedule.updateItem(id, { status: 'fehler', error: String(err.message).split('\n')[0], finishedAt: new Date().toISOString(), pid: null, step: null });
    throw err;
  } finally {
    releaseLock();
  }
}

async function main() {
  const { positionals, values } = parseArgs({
    allowPositionals: true,
    options: {
      caption: { type: 'string', short: 'c' },
      title: { type: 'string', short: 't' },
      thumbnail: { type: 'string', short: 'i' },
      platforms: { type: 'string', short: 'p' },
      visibility: { type: 'string' },
      'dry-run': { type: 'boolean' },
      auto: { type: 'boolean' },
      'keep-open': { type: 'boolean' },
      'yt-caption': { type: 'string' },
      'tt-caption': { type: 'string' },
      'ig-caption': { type: 'string' },
      'fb-caption': { type: 'string' },
      'tt-product': { type: 'string', multiple: true },
      job: { type: 'string' },
      image: { type: 'string' },
      out: { type: 'string' },
      prompt: { type: 'string' },
      'prompt-file': { type: 'string' },
      'cancel-file': { type: 'string' },
      ref: { type: 'string', multiple: true },
      provider: { type: 'string' },
      json: { type: 'boolean' },
      id: { type: 'string' },
      at: { type: 'string' },
      now: { type: 'boolean' },
      help: { type: 'boolean', short: 'h' },
    },
  });
  jsonMode = Boolean(values.json);
  const [command, ...rest] = positionals;
  if (values.help || !command) return console.log(HELP);
  if (command === 'login') return cmdLogin();
  if (command === 'check') return cmdCheck(values);
  if (command === 'post') return cmdPost(rest, values);
  if (command === 'schedule-add') return cmdScheduleAdd(values);
  if (command === 'schedule-list') return cmdScheduleList();
  if (command === 'schedule-remove') return cmdScheduleRemove(values);
  if (command === 'schedule-run') return cmdScheduleRun(values);
  if (command === 'products') return cmdProducts();
  if (command === 'stats') return cmdStats(values);
  if (command === 'codex-status') return cmdCodexStatus();
  if (command === 'codex-login') return cmdCodexLogin(values);
  if (command === 'thumb-ai') return cmdThumbAi(values);
  if (command === 'profiles') return cmdProfiles(values);
  if (command === 'firefly-status') return cmdFireflyStatus();
  if (command === 'firefly-login') return cmdFireflyLogin();
  if (command === 'paths') return console.log(JSON.stringify({ data: DATA_DIR, profile: PROFILE_DIR, history: HISTORY_FILE, accounts: ACCOUNTS_FILE, stats: STATS_FILE }));
  throw new Error(`Unbekannter Befehl: ${command}\n\n${HELP}`);
}

main().catch((err) => {
  const message = String(err.message).split('\n')[0];
  emit({ type: 'error', message });
  emit({ type: 'done', ok: false });
  if (!jsonMode) console.error(`\nFehler: ${err.message}`);
  process.exitCode = 1;
});
