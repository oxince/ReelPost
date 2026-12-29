// Aufrufzahlen („Klicks“) der eigenen Posts. Es wird nur gelesen: ReelPost öffnet unsichtbar dieselben
// Übersichtsseiten, die man selbst im Browser ansieht (TikTok Studio, den Reels-Tab bei Instagram und
// Facebook), und liest mit, was die Seiten ohnehin laden. Für YouTube genügt die Seite des Shorts.
import { NotLoggedInError, sleep } from './util.js';

const BEFORE = 45 * 60; // so lange vor dem Eintrag im Verlauf darf ein Post entstanden sein (Sekunden)
const AFTER = 5 * 60;
const MAX_SCROLLS = 8;

/**
 * Die Marken-Liste, die ein echtes Chrome dieser Version sendet. Chrome mischt einen Fantasie-Eintrag
 * („Not/A)Brand“ o. Ä.) hinein, dessen Schreibweise, Version und Position von der Hauptversion abhängen.
 */
export function chromeBrands(major, version = major) {
  const seed = Number(major) || 0;
  const chars = [' ', '(', ':', '-', '.', '/', ')', ';', '=', '?', '_'];
  const grease = { brand: `Not${chars[seed % chars.length]}A${chars[(seed + 1) % chars.length]}Brand`, version: ['8', '99', '24'][seed % 3] };
  const orders = [[0, 1, 2], [0, 2, 1], [1, 0, 2], [1, 2, 0], [2, 0, 1], [2, 1, 0]];
  const order = orders[seed % 6];
  const out = [];
  out[order[0]] = grease;
  out[order[1]] = { brand: 'Chromium', version };
  out[order[2]] = { brand: 'Google Chrome', version };
  return out;
}

/** Eine Seite im unsichtbaren Chrome, die sich wie ein gewöhnliches Chrome ausweist. */
export async function plainPage(context, browser) {
  const major = (browser.version().match(/\d+/) || ['140'])[0];
  const full = (browser.version().match(/\d+\.\d+\.\d+\.\d+/) || [`${major}.0.0.0`])[0];
  const page = await context.newPage();
  try {
    const session = await context.newCDPSession(page);
    await session.send('Emulation.setUserAgentOverride', {
      userAgent: userAgent(browser),
      acceptLanguage: 'de-DE,de,en-US,en',
      platform: 'Win32',
      userAgentMetadata: {
        brands: chromeBrands(major),
        fullVersionList: chromeBrands(major, full).map((b) => (b.brand.startsWith('Not') ? { ...b, version: `${b.version}.0.0.0` } : b)),
        fullVersion: full,
        platform: 'Windows',
        platformVersion: '19.0.0',
        architecture: 'x86',
        bitness: '64',
        wow64: false,
        model: '',
        mobile: false,
      },
    });
  } catch {
    /* sichtbares Chrome: bleibt, wie es ist */
  }
  return page;
}

export function userAgent(browser) {
  const major = (browser.version().match(/\d+/) || ['140'])[0];
  return `Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/${major}.0.0.0 Safari/537.36`;
}

/** Besucht jedes Objekt in einem JSON-Baum (ohne Rekursion – die Bäume von Facebook sind tief). */
export function walk(root, visit) {
  const stack = [root];
  while (stack.length) {
    const value = stack.pop();
    if (!value || typeof value !== 'object') continue;
    if (Array.isArray(value)) {
      for (let i = value.length - 1; i >= 0; i--) stack.push(value[i]);
      continue;
    }
    visit(value);
    for (const key of Object.keys(value)) stack.push(value[key]);
  }
}

/** JSON-Blöcke, die eine Seite in ihrem HTML mitliefert. */
export function embeddedJson(html) {
  const out = [];
  for (const m of String(html).matchAll(/<script type="application\/json"[^>]*>([\s\S]*?)<\/script>/g)) {
    try {
      out.push(JSON.parse(m[1]));
    } catch {
      /* kein JSON */
    }
  }
  return out;
}

/** Antworten können aus mehreren JSON-Zeilen bestehen (Facebook). */
function jsonLines(text) {
  const out = [];
  for (const line of String(text).split('\n')) {
    const t = line.trim();
    if (!t.startsWith('{')) continue;
    try {
      out.push(JSON.parse(t));
    } catch {
      /* unvollständig */
    }
  }
  return out;
}

/**
 * Liest eine Zahl, wie Plattformen sie anzeigen: "334", "1.936", "5.9K", "1,3 Tsd.", "2,1 Mio.".
 * approx: die Plattform hat gerundet.
 */
export function parseCount(raw) {
  if (typeof raw === 'number') return Number.isFinite(raw) ? { views: Math.round(raw), approx: false } : null;
  const text = String(raw ?? '').replace(/ /g, ' ').trim();
  const m = text.match(/^(\d[\d.,\s]*)\s*([A-Za-z]+)?/);
  if (!m) return null;
  const unit = (m[2] || '').toLowerCase();
  const factor = /^(k|t|tsd)/.test(unit) ? 1e3 : /^(m|mio|mill)/.test(unit) ? 1e6 : /^(b|mrd|bn)/.test(unit) ? 1e9 : 0;
  if (!factor) {
    const digits = m[1].replace(/\D/g, '');
    return digits ? { views: Number(digits), approx: false } : null;
  }
  const value = parseFloat(m[1].replace(/\s/g, '').replace(',', '.'));
  return Number.isFinite(value) ? { views: Math.round(value * factor), approx: true } : null;
}

/** Wartet, bis die Seite Daten geliefert hat und danach kurz Ruhe ist. */
async function settle(state, { first = 25_000, quiet = 1800 } = {}) {
  const deadline = Date.now() + first;
  while (!state.count && Date.now() < deadline) await sleep(200);
  for (let last = -1; state.count !== last && Date.now() < deadline + quiet; ) {
    last = state.count;
    await sleep(quiet);
  }
}

/** Lädt durch Scrollen ältere Posts nach, bis `need` (Unix-Sekunden) abgedeckt ist. */
async function scrollBack(page, state, items, need) {
  const oldest = () => Math.min(...[...items.values()].map((i) => i.created || Infinity));
  for (let i = 0; i < MAX_SCROLLS && state.more !== false && items.size && oldest() > need; i++) {
    const before = state.count;
    await page.mouse.move(720, 600).catch(() => {});
    await page.mouse.wheel(0, 6000).catch(() => {});
    await page.evaluate(() => window.scrollTo(0, document.documentElement.scrollHeight)).catch(() => {});
    for (const deadline = Date.now() + 5000; state.count === before && Date.now() < deadline; ) await sleep(250);
    if (state.count === before) break; // es kommt nichts mehr
  }
}

// ---------------------------------------------------------------- YouTube

function youtubeId(url) {
  const m = String(url || '').match(/(?:shorts\/|[?&]v=|youtu\.be\/|\/video\/)([A-Za-z0-9_-]{6,})/);
  return m ? m[1] : null;
}

/** Je Video ein Abruf der Shorts-Seite; dort steht die genaue Zahl. Liefert Map id → { views }. */
async function youtube(context, browser, ids) {
  const out = new Map();
  const queue = [...new Set(ids)];
  const headers = { 'user-agent': userAgent(browser), 'accept-language': 'de-DE,de;q=0.9' };
  const worker = async () => {
    for (let id = queue.shift(); id; id = queue.shift()) {
      try {
        const res = await context.request.get(`https://www.youtube.com/shorts/${id}`, { headers, timeout: 25_000 });
        if (!res.ok()) continue;
        const html = await res.text();
        const at = html.indexOf(`"videoDetails":{"videoId":"${id}"`);
        // die Zahl steht hinter den Videodaten (je nach Seite direkt dort oder im „microformat“)
        const m = at >= 0 && html.slice(at).match(/"viewCount":"(\d+)"/);
        if (m) out.set(id, { id, url: `https://youtube.com/shorts/${id}`, views: Number(m[1]), approx: false });
      } catch {
        /* dieses Video diesmal nicht */
      }
    }
  };
  await Promise.all(Array.from({ length: 3 }, worker));
  return out;
}

// ---------------------------------------------------------------- TikTok

async function tiktok(page, need) {
  const items = new Map();
  const state = { count: 0, more: undefined };
  page.on('response', async (res) => {
    if (!/\/creator\/manage\/item_list\//.test(res.url())) return;
    try {
      const data = await res.json();
      for (const it of data.item_list || []) {
        const count = parseCount(Number(it.play_count));
        if (!it.item_id || !count) continue;
        items.set(String(it.item_id), {
          id: String(it.item_id),
          url: `https://www.tiktok.com/@/video/${it.item_id}`,
          created: Number(it.create_time || it.post_time) || 0,
          text: String(it.desc || ''),
          ...count,
        });
      }
      state.more = Boolean(data.has_more);
      state.count++;
    } catch {
      /* Antwort war schon weg */
    }
  });
  await page.goto('https://www.tiktok.com/tiktokstudio/content', { waitUntil: 'domcontentloaded' });
  await settle(state);
  if (/\/login/.test(page.url())) throw new NotLoggedInError('TikTok');
  if (!state.count) throw new Error('TikTok Studio hat keine Videoliste geliefert.');
  await scrollBack(page, state, items, need);
  return items;
}

// ---------------------------------------------------------------- Instagram

const IG_ALPHABET = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';

/** Instagram-Nummern tragen ihren Entstehungszeitpunkt in sich. */
function instagramTime(pk, code) {
  try {
    let n = 0n;
    if (pk && /^\d+$/.test(String(pk))) n = BigInt(pk);
    else for (const ch of String(code)) n = n * 64n + BigInt(IG_ALPHABET.indexOf(ch));
    return Number(((n >> 23n) + 1314220021721n) / 1000n);
  } catch {
    return 0;
  }
}

async function instagram(page, context, need) {
  const items = new Map();
  const state = { count: 0, more: undefined };
  const owner = (await context.cookies('https://www.instagram.com')).find((c) => c.name === 'ds_user_id')?.value;
  const take = (tree) => {
    let found = false;
    walk(tree, (o) => {
      if (typeof o.code !== 'string' || !('play_count' in o)) return;
      const user = o.user?.pk ?? o.user?.id ?? o.owner?.pk ?? o.owner?.id;
      if (owner && user && String(user) !== owner) return; // Reel eines anderen Kontos
      const count = parseCount(typeof o.play_count === 'number' ? o.play_count : o.view_count);
      if (!count) return;
      items.set(o.code, { id: o.code, url: `https://www.instagram.com/reel/${o.code}/`, created: instagramTime(o.pk, o.code), text: String(o.caption?.text || ''), ...count });
      found = true;
    });
    walk(tree, (o) => {
      if (o.clips_connection?.page_info && typeof o.clips_connection.page_info.has_next_page === 'boolean') state.more = o.clips_connection.page_info.has_next_page;
    });
    if (found) state.count++;
  };
  page.on('response', async (res) => {
    if (!/instagram\.com\/(api\/)?graphql/.test(res.url())) return;
    try {
      for (const tree of jsonLines(await res.text())) take(tree);
    } catch {
      /* Antwort war schon weg */
    }
  });

  await page.goto('https://www.instagram.com/', { waitUntil: 'domcontentloaded' });
  let name = '';
  for (const deadline = Date.now() + 15_000; !name && Date.now() < deadline; ) {
    if (/accounts\/login|\/challenge\//.test(page.url())) throw new NotLoggedInError('Instagram');
    name = await page
      .evaluate(() => {
        let fallback = '';
        for (const a of document.querySelectorAll('a[href^="/"]')) {
          const href = a.getAttribute('href') || '';
          const img = a.querySelector('img[alt]');
          if (!img || !/profil/i.test(img.alt) || !/^\/[A-Za-z0-9._]+\/$/.test(href)) continue;
          // der Eintrag „Profil“ in der Seitenleiste – nicht die Profilbilder im Feed
          if (/^\s*(Profil|Profile)\s*$/.test(a.textContent || '')) return href.slice(1, -1);
          if (!a.closest('main, article')) fallback ||= href.slice(1, -1);
        }
        return fallback;
      })
      .catch(() => '');
    if (!name) await sleep(400);
  }
  if (!name) throw new Error('Instagram: das eigene Profil wurde nicht gefunden.');
  items.clear(); // die Startseite zeigt Reels anderer Konten
  state.count = 0;

  const res = await page.goto(`https://www.instagram.com/${name}/reels/`, { waitUntil: 'domcontentloaded' });
  try {
    for (const tree of embeddedJson(await res.text())) take(tree);
  } catch {
    /* dann eben nur die nachgeladenen Daten */
  }
  await settle(state);
  if (/accounts\/login|\/challenge\//.test(page.url())) throw new NotLoggedInError('Instagram');
  if (!state.count) throw new Error('Instagram hat keine Reels geliefert.');
  await scrollBack(page, state, items, need);
  return items;
}

// ---------------------------------------------------------------- Facebook

async function facebook(page, context, need) {
  const items = new Map();
  const state = { count: 0, more: undefined };
  const take = (tree) => {
    let found = false;
    const add = (media, story) => {
      const count = parseCount(media.play_count ?? media.play_count_reduced);
      if (!media.id || !count) return;
      const id = String(media.id);
      const known = items.get(id);
      items.set(id, {
        id,
        url: media.permalink_url || `https://www.facebook.com/reel/${id}/`,
        created: Number(story?.creation_time || media.created_time || media.publish_time) || known?.created || 0,
        text: String(story?.message?.text || known?.text || ''),
        ...count,
      });
      found = true;
    };
    walk(tree, (o) => {
      const media = Array.isArray(o.attachments) ? o.attachments[0]?.media : null;
      if (media && typeof media === 'object' && 'play_count_reduced' in media) add(media, o);
      else if ('play_count_reduced' in o && !items.has(String(o.id))) add(o, null);
    });
    if (found) state.count++;
  };
  page.on('response', async (res) => {
    if (!/facebook\.com\/api\/graphql/.test(res.url())) return;
    try {
      for (const tree of jsonLines(await res.text())) take(tree);
    } catch {
      /* Antwort war schon weg */
    }
  });

  // Als wer gepostet wird: die Seite (i_user), sonst das Profil (c_user).
  const cookies = await context.cookies('https://www.facebook.com');
  const actor = cookies.find((c) => c.name === 'i_user')?.value || cookies.find((c) => c.name === 'c_user')?.value;
  if (!actor) throw new NotLoggedInError('Facebook');
  const res = await page.goto(`https://www.facebook.com/profile.php?id=${actor}&sk=reels_tab`, { waitUntil: 'domcontentloaded' });
  if (/\/login|checkpoint/.test(page.url())) throw new NotLoggedInError('Facebook');
  try {
    for (const tree of embeddedJson(await res.text())) take(tree);
  } catch {
    /* dann eben nur die nachgeladenen Daten */
  }
  if (!state.count) await settle(state, { first: 12_000 });
  if (!state.count) {
    // Profil ohne Reels – oder die Seite sieht anders aus als erwartet
    const tab = await page.locator('a[href*="reels_tab"], a[href*="/reels/"]').count().catch(() => 0);
    if (!tab) throw new Error('Facebook hat keinen Reels-Tab geliefert.');
    return items;
  }
  await scrollBack(page, state, items, need);
  return items;
}

// ---------------------------------------------------------------- Zuordnung

const norm = (text) => String(text || '').replace(/\s+/g, '').toLowerCase().slice(0, 40);
const sameText = (a, b) => Boolean(a && b && (a.startsWith(b) || b.startsWith(a)));

/**
 * Ordnet Posts einer Plattform den Einträgen im Verlauf zu.
 * wanted: [{ entry, at (Unix-Sekunden), caption, id (schon bekannt) }], items: Map id → Post.
 * Liefert Map entry → Post. Bekannte Posts werden über ihre Nummer gefunden, neue über den Zeitpunkt
 * (der Post entstand kurz vor dem Eintrag); stimmt auch der Text, gewinnt dieser Treffer.
 */
export function match(wanted, items) {
  const out = new Map();
  const taken = new Set();
  for (const w of wanted) {
    if (w.id && items.has(w.id)) {
      out.set(w.entry, items.get(w.id));
      taken.add(w.id);
    }
  }
  const open = wanted.filter((w) => !out.has(w.entry) && !w.id).sort((a, b) => a.at - b.at);
  for (const w of open) {
    const text = norm(w.caption);
    let best = null;
    for (const item of items.values()) {
      if (taken.has(item.id) || !item.created) continue;
      if (item.created < w.at - BEFORE || item.created > w.at + AFTER) continue;
      const score = (sameText(norm(item.text), text) ? 0 : 1e9) + Math.abs(w.at - item.created);
      if (!best || score < best.score) best = { item, score };
    }
    if (best) {
      out.set(w.entry, best.item);
      taken.add(best.item.id);
    }
  }
  return out;
}

// ---------------------------------------------------------------- alles zusammen

const withTimeout = (promise, ms, what) =>
  Promise.race([promise, new Promise((_, reject) => setTimeout(() => reject(new Error(`${what} hat nicht rechtzeitig geantwortet.`)), ms).unref?.())]);

/**
 * Holt die Aufrufzahlen für die Einträge des Verlaufs.
 * entries: der ganze Verlauf, älteste zuerst: [{ id, time (ISO), caption, results: [{ platform, status, url, at }] }].
 * Abgefragt werden die neuesten `limit` Einträge; ältere behalten ihren letzten Stand.
 * previous: der Inhalt der letzten stats.json (bekannte Zuordnungen und Zahlen bleiben erhalten).
 * Liefert { posts: { <id>: { <plattform>: { views, approx, url, id, at, gain } } }, previousAt, platforms: { <plattform>: { ok, error, at } } }.
 */
export async function collect({ context, browser, entries, previous = {}, only = null, limit = 40, log = () => {} }) {
  const now = new Date().toISOString();
  const posts = structuredClone(previous.posts || {});
  // Zuwachs gilt immer nur für die Abfrage, in der er gemessen wurde
  for (const row of Object.values(posts)) for (const p of Object.values(row)) delete p.gain;
  const platforms = { ...(previous.platforms || {}) };
  const wanted = { youtube: [], tiktok: [], instagram: [], facebook: [] };
  for (const e of entries.slice(-limit)) {
    for (const r of e.results || []) {
      if (!wanted[r.platform] || !['ok', 'unconfirmed'].includes(r.status)) continue;
      if (only && !only.includes(r.platform)) continue;
      const known = posts[e.id]?.[r.platform];
      const at = Math.floor(Date.parse(r.at || e.time) / 1000);
      wanted[r.platform].push({ entry: e.id, at, caption: e.caption, id: r.platform === 'youtube' ? youtubeId(r.url) || known?.id : known?.id });
    }
  }

  const store = (platform, found) => {
    for (const [entry, item] of found) {
      posts[entry] ||= {};
      // gain: so viele Klicks kamen seit der letzten Abfrage dazu (fehlt, wenn der Post zum ersten Mal gezählt wird)
      const before = previous.posts?.[entry]?.[platform];
      const gain = before && Number.isFinite(before.views) ? Math.max(0, item.views - before.views) : undefined;
      posts[entry][platform] = { views: item.views, approx: item.approx, url: item.url, id: item.id, at: now, ...(gain === undefined ? {} : { gain }) };
    }
  };
  const run = async (platform, name, job) => {
    const list = wanted[platform];
    if (!list.length) return;
    const need = Math.min(...list.map((w) => w.at)) - BEFORE;
    let page = null;
    try {
      if (platform !== 'youtube') page = await plainPage(context, browser);
      const items = await withTimeout(job(page, need, list), 70_000, name);
      const found = platform === 'youtube' ? new Map(list.filter((w) => items.has(w.id)).map((w) => [w.entry, items.get(w.id)])) : match(list, items);
      store(platform, found);
      platforms[platform] = { ok: true, at: now, found: found.size, wanted: list.length, seen: items.size };
      log(`${name}: ${found.size} von ${list.length} Posts gefunden (${items.size} gesichtet).`);
    } catch (err) {
      const message = err instanceof NotLoggedInError ? 'Nicht angemeldet' : String(err.message).split('\n')[0];
      platforms[platform] = { ...(platforms[platform] || {}), ok: false, error: message, failedAt: now };
      log(`${name}: ${message}`);
    } finally {
      await page?.close().catch(() => {});
    }
  };

  await Promise.all([
    run('youtube', 'YouTube', (_page, _need, list) => youtube(context, browser, list.map((w) => w.id).filter(Boolean))),
    run('tiktok', 'TikTok', (page, need) => tiktok(page, need)),
    run('instagram', 'Instagram', (page, need) => instagram(page, context, need)),
    run('facebook', 'Facebook', (page, need) => facebook(page, context, need)),
  ]);

  // Einträge, die es im Verlauf nicht mehr gibt, fallen heraus
  const alive = new Set(entries.map((e) => e.id));
  for (const id of Object.keys(posts)) if (!alive.has(id)) delete posts[id];
  // previousAt: der Stand, auf den sich der Zuwachs bezieht
  return { updatedAt: now, previousAt: previous.updatedAt || null, platforms, posts };
}

/** Alle eigenen Posts je Plattform (TikTok, Instagram, Facebook), so weit die Plattform sie beim Zurückblättern hergibt. Liest nur. */
export async function listAll({ context, browser, only = null }) {
  const jobs = {
    tiktok: (page) => tiktok(page, 0),
    instagram: (page) => instagram(page, context, 0),
    facebook: (page) => facebook(page, context, 0),
  };
  const out = {};
  await Promise.all(
    Object.entries(jobs)
      .filter(([key]) => !only || only.includes(key))
      .map(async ([key, job]) => {
        const page = await plainPage(context, browser);
        try {
          out[key] = [...(await withTimeout(job(page), 120_000, key)).values()].sort((a, b) => b.created - a.created);
        } catch (err) {
          out[key] = { error: String(err.message).split('\n')[0] };
        } finally {
          await page.close().catch(() => {});
        }
      }),
  );
  return out;
}
