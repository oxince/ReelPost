// Auf welchem Konto gepostet wird: Name und Profilbild je Plattform. Es wird nur gelesen – dieselben Angaben,
// die jede Plattform oben rechts bzw. in der Seitenleiste zeigt.
import { execFile } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { DATA_DIR } from './browser.js';
import { embeddedJson, plainPage, userAgent, walk } from './stats.js';
import { sleep } from './util.js';

export const AVATAR_DIR = path.join(DATA_DIR, 'avatars');

const headersFor = (browser) => ({ 'user-agent': userAgent(browser), 'accept-language': 'de-DE,de;q=0.9' });

/** Lädt ein Profilbild und legt es als JPG oder PNG ab (andere Formate wandelt ffmpeg um). Liefert den Dateipfad oder ''. */
async function saveAvatar(context, browser, key, url) {
  if (!url) return '';
  try {
    const res = await context.request.get(url, { headers: headersFor(browser), timeout: 20_000 });
    if (!res.ok()) return '';
    const data = await res.body();
    if (data.length < 200 || data.length > 6_000_000) return '';
    fs.mkdirSync(AVATAR_DIR, { recursive: true });
    for (const f of fs.readdirSync(AVATAR_DIR)) if (f.startsWith(`${key}.`)) fs.rmSync(path.join(AVATAR_DIR, f), { force: true });
    const jpg = data[0] === 0xff && data[1] === 0xd8;
    const png = data[0] === 0x89 && data[1] === 0x50;
    if (jpg || png) {
      const file = path.join(AVATAR_DIR, `${key}.${jpg ? 'jpg' : 'png'}`);
      fs.writeFileSync(file, data);
      return file;
    }
    // z. B. WebP: die App liest nur JPG und PNG
    const raw = path.join(AVATAR_DIR, `${key}.roh`);
    const file = path.join(AVATAR_DIR, `${key}.jpg`);
    fs.writeFileSync(raw, data);
    await new Promise((resolve) => execFile('ffmpeg', ['-y', '-loglevel', 'error', '-i', raw, '-vf', 'scale=192:192:force_original_aspect_ratio=increase,crop=192:192', '-q:v', '3', file], { windowsHide: true }, () => resolve()));
    fs.rmSync(raw, { force: true });
    return fs.existsSync(file) ? file : '';
  } catch {
    return '';
  }
}

// ---------------------------------------------------------------- je Plattform: { name, handle, avatarUrl }

async function youtube(context, browser) {
  const res = await context.request.get('https://www.youtube.com/getAccountSwitcherEndpoint', { headers: headersFor(browser), timeout: 20_000 });
  if (!res.ok()) return null;
  const data = JSON.parse((await res.text()).replace(/^\)\]\}'/, ''));
  const items = [];
  walk(data, (o) => {
    if (o.accountItem) items.push(o.accountItem);
  });
  const it = items.find((i) => i.isSelected) || items[0];
  if (!it) return null;
  const photo = it.accountPhoto?.thumbnails?.at(-1)?.url || '';
  return {
    name: it.accountName?.simpleText || '',
    handle: it.channelHandle?.simpleText || '',
    avatarUrl: photo.replace(/=s\d+-/, '=s160-'),
  };
}

async function tiktok(context, browser) {
  const headers = headersFor(browser);
  const res = await context.request.get('https://www.tiktok.com/passport/web/account/info/', { headers, timeout: 20_000 });
  if (!res.ok()) return null;
  const info = (await res.json()).data || {};
  if (!info.username) return null;
  let avatarUrl = info.avatar_url || '';
  if (!avatarUrl) {
    // das Profilbild steht auf der eigenen Profilseite
    try {
      const html = await (await context.request.get(`https://www.tiktok.com/@${info.username}`, { headers, timeout: 25_000 })).text();
      const m = html.match(/"avatarMedium":"([^"]+)"/) || html.match(/"avatarThumb":"([^"]+)"/);
      if (m) avatarUrl = JSON.parse(`"${m[1]}"`);
    } catch {
      /* dann ohne Bild */
    }
  }
  return { name: info.screen_name || info.username, handle: `@${info.username}`, avatarUrl };
}

async function instagram(context, browser) {
  const page = await plainPage(context, browser);
  try {
    await page.goto('https://www.instagram.com/', { waitUntil: 'domcontentloaded' });
    for (const deadline = Date.now() + 15_000; Date.now() < deadline; ) {
      if (/accounts\/login|\/challenge\//.test(page.url())) return null;
      const hit = await page
        .evaluate(() => {
          let fallback = null;
          for (const a of document.querySelectorAll('a[href^="/"]')) {
            const href = a.getAttribute('href') || '';
            const img = a.querySelector('img[alt]');
            if (!img || !/profil/i.test(img.alt) || !/^\/[A-Za-z0-9._]+\/$/.test(href)) continue;
            const item = { name: href.slice(1, -1), src: img.currentSrc || img.src };
            // der Eintrag „Profil“ in der Seitenleiste – nicht die Profilbilder im Feed
            if (/^\s*(Profil|Profile)\s*$/.test(a.textContent || '')) return item;
            if (!a.closest('main, article')) fallback ||= item;
          }
          return fallback;
        })
        .catch(() => null);
      if (hit) return { name: hit.name, handle: `@${hit.name}`, avatarUrl: hit.src };
      await sleep(400);
    }
    return null;
  } finally {
    await page.close().catch(() => {});
  }
}

async function facebook(context, browser) {
  // Als wer gepostet wird: die Seite (i_user), sonst das Profil (c_user).
  const cookies = await context.cookies('https://www.facebook.com');
  const actor = cookies.find((c) => c.name === 'i_user')?.value || cookies.find((c) => c.name === 'c_user')?.value;
  if (!actor) return null;
  const page = await plainPage(context, browser);
  try {
    const res = await page.goto(`https://www.facebook.com/profile.php?id=${actor}`, { waitUntil: 'domcontentloaded' });
    if (/\/login|checkpoint/.test(page.url())) return null;
    const html = await res.text();
    let hit = null;
    for (const tree of embeddedJson(html)) {
      walk(tree, (o) => {
        if (hit || String(o.id) !== actor || typeof o.name !== 'string') return;
        const uri = o.profilePicLarge?.uri || o.profilePicMedium?.uri || o.profilePicSmall?.uri || o.profile_picture?.uri;
        if (uri) hit = { name: o.name, handle: '', avatarUrl: uri };
      });
      if (hit) break;
    }
    if (hit) return hit;
    const m = html.match(/"CurrentUserInitialData",\[\],\{[^}]*?"NAME":("(?:[^"\\]|\\.)*")/);
    return m ? { name: JSON.parse(m[1]), handle: '', avatarUrl: '' } : null;
  } finally {
    await page.close().catch(() => {});
  }
}

const READERS = { youtube, tiktok, instagram, facebook };

const withTimeout = (promise, ms) => Promise.race([promise, new Promise((resolve) => setTimeout(() => resolve(null), ms).unref?.())]);

/**
 * Liest für die genannten Plattformen (Standard: alle) Name, Kennung und Profilbild.
 * Liefert { <plattform>: { name, handle, avatar (Dateipfad oder '') } } – nur für Plattformen, bei denen es geklappt hat.
 */
export async function collect({ context, browser, only = null, log = () => {} }) {
  const out = {};
  await Promise.all(
    Object.entries(READERS)
      .filter(([key]) => !only || only.includes(key))
      .map(async ([key, read]) => {
        try {
          const p = await withTimeout(read(context, browser), 45_000);
          if (!p || !(p.name || p.handle)) return;
          out[key] = { name: p.name || p.handle, handle: p.handle || '', avatar: await saveAvatar(context, browser, key, p.avatarUrl) };
          log(`${key}: ${out[key].handle || out[key].name}`);
        } catch {
          /* dieses Konto diesmal ohne Profil */
        }
      }),
  );
  return out;
}
