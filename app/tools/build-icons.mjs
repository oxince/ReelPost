// Baut assets/icons/brands.png: die Logos der Plattformen und KI-Dienste als einheitliche Kacheln, in mehreren
// Größen vorgerendert (die App nimmt die passende, damit nichts unscharf skaliert wird).
//   node app/tools/build-icons.mjs
// Zeile 1 je Größe: farbig. Zeile 2: Umriss in Weiß (wird in der App eingefärbt, z. B. für „aus“).
// Logo-Pfade: Simple Icons (CC0); die Marken gehören ihren Inhabern.
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';

const root = path.resolve(import.meta.dirname, '..', '..');
const require = createRequire(path.join(root, 'engine', 'package.json'));
const { chromium } = require('playwright-core');
const { findChrome } = await import(new URL('../../engine/src/browser.js', import.meta.url));

export const SIZES = [16, 18, 20, 22, 24, 26, 28, 30, 32, 36, 40, 48, 56, 64, 80, 96];
const PAD = 1; // durchsichtiger Rand je Feld, damit beim Zeichnen nichts vom Nachbarn hereinblutet

const P = {
  tiktok:
    'M12.525.02c1.31-.02 2.61-.01 3.91-.02.08 1.53.63 3.09 1.75 4.17 1.12 1.11 2.7 1.62 4.24 1.79v4.03c-1.44-.05-2.89-.35-4.2-.97-.57-.26-1.1-.59-1.62-.93-.01 2.92.01 5.84-.02 8.75-.08 1.4-.54 2.79-1.35 3.94-1.31 1.92-3.58 3.17-5.91 3.21-1.43.08-2.86-.31-4.08-1.03-2.02-1.19-3.44-3.37-3.65-5.71-.02-.5-.03-1-.01-1.49.18-1.9 1.12-3.72 2.58-4.96 1.66-1.44 3.98-2.13 6.15-1.72.02 1.48-.04 2.96-.04 4.44-.99-.32-2.15-.23-3.02.37-.63.41-1.11 1.04-1.36 1.75-.21.51-.15 1.07-.14 1.61.24 1.64 1.82 3.02 3.5 2.87 1.12-.01 2.19-.66 2.77-1.61.19-.33.4-.67.41-1.06.1-1.79.06-3.57.07-5.36.01-4.03-.01-8.05.02-12.07z',
  instagram: 'M7.0301.084c-1.2768.0602-2.1487.264-2.911.5634-.7888.3075-1.4575.72-2.1228 1.3877-.6652.6677-1.075 1.3368-1.3802 2.127-.2954.7638-.4956 1.6365-.552 2.914-.0564 1.2775-.0689 1.6882-.0626 4.947.0062 3.2586.0206 3.6671.0825 4.9473.061 1.2765.264 2.1482.5635 2.9107.308.7889.72 1.4573 1.388 2.1228.6679.6655 1.3365 1.0743 2.1285 1.38.7632.295 1.6361.4961 2.9134.552 1.2773.056 1.6884.069 4.9462.0627 3.2578-.0062 3.668-.0207 4.9478-.0814 1.28-.0607 2.147-.2652 2.9098-.5633.7889-.3086 1.4578-.72 2.1228-1.3881.665-.6682 1.0745-1.3378 1.3795-2.1284.2957-.7632.4966-1.636.552-2.9124.056-1.2809.0692-1.6898.063-4.948-.0063-3.2583-.021-3.6668-.0817-4.9465-.0607-1.2797-.264-2.1487-.5633-2.9117-.3084-.7889-.72-1.4568-1.3876-2.1228C21.2982 1.33 20.628.9208 19.8378.6165 19.074.321 18.2017.1197 16.9244.0645 15.6471.0093 15.236-.005 11.977.0014 8.718.0076 8.31.0215 7.0301.0839m.1402 21.6932c-1.17-.0509-1.8053-.2453-2.2287-.408-.5606-.216-.96-.4771-1.3819-.895-.422-.4178-.6811-.8186-.9-1.378-.1644-.4234-.3624-1.058-.4171-2.228-.0595-1.2645-.072-1.6442-.079-4.848-.007-3.2037.0053-3.583.0607-4.848.05-1.169.2456-1.805.408-2.2282.216-.5613.4762-.96.895-1.3816.4188-.4217.8184-.6814 1.3783-.9003.423-.1651 1.0575-.3614 2.227-.4171 1.2655-.06 1.6447-.072 4.848-.079 3.2033-.007 3.5835.005 4.8495.0608 1.169.0508 1.8053.2445 2.228.408.5608.216.96.4754 1.3816.895.4217.4194.6816.8176.9005 1.3787.1653.4217.3617 1.056.4169 2.2263.0602 1.2655.0739 1.645.0796 4.848.0058 3.203-.0055 3.5834-.061 4.848-.051 1.17-.245 1.8055-.408 2.2294-.216.5604-.4763.96-.8954 1.3814-.419.4215-.8181.6811-1.3783.9-.4224.1649-1.0577.3617-2.2262.4174-1.2656.0595-1.6448.072-4.8493.079-3.2045.007-3.5825-.006-4.848-.0608M16.953 5.5864A1.44 1.44 0 1 0 18.39 4.144a1.44 1.44 0 0 0-1.437 1.4424M5.8385 12.012c.0067 3.4032 2.7706 6.1557 6.173 6.1493 3.4026-.0065 6.157-2.7701 6.1506-6.1733-.0065-3.4032-2.771-6.1565-6.174-6.1498-3.403.0067-6.156 2.771-6.1496 6.1738M8 12.0077a4 4 0 1 1 4.008 3.9921A3.9996 3.9996 0 0 1 8 12.0077',
  // das „f“ aus dem runden Facebook-Logo (dort ist es ausgespart)
  facebook:
    'M9.101 23.691v-7.98H6.627v-3.667h2.474v-1.58c0-4.085 1.848-5.978 5.858-5.978.401 0 .955.042 1.468.103a8.68 8.68 0 0 1 1.141.195v3.325a8.623 8.623 0 0 0-.653-.036 26.805 26.805 0 0 0-.733-.009c-.707 0-1.259.096-1.675.309a1.686 1.686 0 0 0-.679.622c-.258.42-.374.995-.374 1.752v1.297h3.919l-.386 2.103-.287 1.564h-3.246v8.4H9.101Z',
  openai: 'M22.2819 9.8211a5.9847 5.9847 0 0 0-.5157-4.9108 6.0462 6.0462 0 0 0-6.5098-2.9A6.0651 6.0651 0 0 0 4.9807 4.1818a5.9847 5.9847 0 0 0-3.9977 2.9 6.0462 6.0462 0 0 0 .7427 7.0966 5.98 5.98 0 0 0 .511 4.9107 6.051 6.051 0 0 0 6.5146 2.9001A5.9847 5.9847 0 0 0 13.2599 24a6.0557 6.0557 0 0 0 5.7718-4.2058 5.9894 5.9894 0 0 0 3.9977-2.9001 6.0557 6.0557 0 0 0-.7475-7.0729zm-9.022 12.6081a4.4755 4.4755 0 0 1-2.8764-1.0408l.1419-.0804 4.7783-2.7582a.7948.7948 0 0 0 .3927-.6813v-6.7369l2.02 1.1686a.071.071 0 0 1 .038.052v5.5826a4.504 4.504 0 0 1-4.4945 4.4944zm-9.6607-4.1254a4.4708 4.4708 0 0 1-.5346-3.0137l.142.0852 4.783 2.7582a.7712.7712 0 0 0 .7806 0l5.8428-3.3685v2.3324a.0804.0804 0 0 1-.0332.0615L9.74 19.9502a4.4992 4.4992 0 0 1-6.1408-1.6464zM2.3408 7.8956a4.485 4.485 0 0 1 2.3655-1.9728V11.6a.7664.7664 0 0 0 .3879.6765l5.8144 3.3543-2.0201 1.1685a.0757.0757 0 0 1-.071 0l-4.8303-2.7865A4.504 4.504 0 0 1 2.3408 7.872zm16.5963 3.8558L13.1038 8.364 15.1192 7.2a.0757.0757 0 0 1 .071 0l4.8303 2.7913a4.4944 4.4944 0 0 1-.6765 8.1042v-5.6772a.79.79 0 0 0-.407-.667zm2.0107-3.0231l-.142-.0852-4.7735-2.7818a.7759.7759 0 0 0-.7854 0L9.409 9.2297V6.8974a.0662.0662 0 0 1 .0284-.0615l4.8303-2.7866a4.4992 4.4992 0 0 1 6.6802 4.66zM8.3065 12.863l-2.02-1.1638a.0804.0804 0 0 1-.038-.0567V6.0742a4.4992 4.4992 0 0 1 7.3757-3.4537l-.142.0805L8.704 5.459a.7948.7948 0 0 0-.3927.6813zm1.0976-2.3654l2.602-1.4998 2.6069 1.4998v2.9994l-2.5974 1.4997-2.6067-1.4997Z',
};

// Alle Kacheln im Raster 64×64: abgerundetes Quadrat 4..60 (Radius 13), das Zeichen darin.
const TILE = 'x="4" y="4" width="56" height="56" rx="13.5"';
const glyph = (d, size, fill, dx = 0, dy = 0) => `<path transform="translate(${32 - size / 2 + dx} ${32 - size / 2 + dy}) scale(${size / 24})" d="${d}" fill="${fill}"/>`;
const play = (fill) => `<path d="M26.2 21.9c0-1.5 1.6-2.4 2.9-1.7l16.6 10c1.3.8 1.3 2.7 0 3.4l-16.6 10c-1.3.8-2.9-.2-2.9-1.7z" fill="${fill}"/>`;
const fi = (fill) => `<text x="32" y="43.5" text-anchor="middle" font-family="Segoe UI, Arial, sans-serif" font-weight="700" font-size="31" letter-spacing="-0.5" fill="${fill}">Fi</text>`;

const ICONS = [
  { // YouTube
    color: `<defs><linearGradient id="yt" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff2b4f"/><stop offset="1" stop-color="#f5002c"/></linearGradient></defs><rect ${TILE} fill="url(#yt)"/>${play('#fff')}`,
    mono: play('#fff'),
  },
  { // TikTok
    color: `<rect ${TILE} fill="#0b0b0b"/><rect x="4.75" y="4.75" width="54.5" height="54.5" rx="12.75" fill="none" stroke="#fff" stroke-opacity=".2" stroke-width="1.5"/>${glyph(P.tiktok, 31, '#25f4ee', -1.5, -1.4)}${glyph(P.tiktok, 31, '#fe2c55', 1.5, 1.4)}${glyph(P.tiktok, 31, '#fff')}`,
    mono: glyph(P.tiktok, 31, '#fff'),
  },
  { // Instagram
    color: `<defs><radialGradient id="ig" cx="0.3" cy="1.07" r="1.25"><stop offset="0" stop-color="#fd5"/><stop offset=".1" stop-color="#fd5"/><stop offset=".5" stop-color="#ff543e"/><stop offset="1" stop-color="#c837ab"/></radialGradient><radialGradient id="ig2" cx="-.1" cy=".1" r="1"><stop offset="0" stop-color="#3771c8"/><stop offset=".13" stop-color="#3771c8"/><stop offset="1" stop-color="#60f" stop-opacity="0"/></radialGradient></defs><rect ${TILE} fill="url(#ig)"/><rect ${TILE} fill="url(#ig2)"/>${glyph(P.instagram, 34, '#fff')}`,
    mono: glyph(P.instagram, 34, '#fff'),
  },
  { // Facebook
    color: `<defs><linearGradient id="fb" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1a8cff"/><stop offset="1" stop-color="#0866ff"/></linearGradient><clipPath id="fbc"><rect ${TILE}/></clipPath></defs><rect ${TILE} fill="url(#fb)"/><g clip-path="url(#fbc)"><path transform="translate(4 4.2) scale(2.3333)" d="${P.facebook}" fill="#fff"/></g>`,
    mono: `<defs><clipPath id="fbm"><rect ${TILE}/></clipPath></defs><g clip-path="url(#fbm)"><path transform="translate(4 4.2) scale(2.3333)" d="${P.facebook}" fill="#fff"/></g>`,
  },
  { // ChatGPT
    color: `<rect ${TILE} fill="#fff"/>${glyph(P.openai, 37, '#0d0d0d')}`,
    mono: glyph(P.openai, 37, '#fff'),
  },
  { // Adobe Firefly
    color: `<defs><linearGradient id="ff" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#f5361d"/><stop offset="1" stop-color="#e3120b"/></linearGradient></defs><rect ${TILE} fill="url(#ff)"/>${fi('#fff')}`,
    mono: fi('#fff'),
  },
];
// Umriss-Fassung: Rahmen der Kachel + Zeichen, alles weiß
const outline = (inner) => `<rect x="4.9" y="4.9" width="54.2" height="54.2" rx="12.6" fill="none" stroke="#fff" stroke-width="1.8" stroke-opacity=".55"/>${inner}`;

const svg = (body, size, uid) => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="${size}" height="${size}">${body.replace(/id="(\w+)"/g, `id="$1${uid}"`).replace(/url\(#(\w+)\)/g, `url(#$1${uid})`)}</svg>`;

let html = '<!doctype html><html><body style="margin:0;background:transparent">';
let y = 0;
const rows = [];
for (const size of SIZES) {
  const cell = size + PAD * 2;
  rows.push({ size, y });
  for (const [row, kind] of ['color', 'mono'].entries()) {
    ICONS.forEach((icon, i) => {
      const body = kind === 'color' ? icon.color : outline(icon.mono);
      html += `<div style="position:absolute;left:${i * cell + PAD}px;top:${y + row * cell + PAD}px;width:${size}px;height:${size}px">${svg(body, size, `${kind[0]}${size}_${i}`)}</div>`;
    });
  }
  y += cell * 2;
}
html += '</body></html>';
const width = ICONS.length * (SIZES.at(-1) + PAD * 2);

const browser = await chromium.launch({ executablePath: findChrome(), headless: true });
try {
  const page = await browser.newPage({ viewport: { width, height: y }, deviceScaleFactor: 1 });
  await page.setContent(html);
  const out = path.join(root, 'assets', 'icons', 'brands.png');
  fs.mkdirSync(path.dirname(out), { recursive: true });
  await page.screenshot({ path: out, omitBackground: true, clip: { x: 0, y: 0, width, height: y } });
  console.log(`${out}  ${width}×${y}`);
  console.log('Tabelle für ui.cpp (Größe, y):', rows.map((r) => `{${r.size}, ${r.y}}`).join(', '));
} finally {
  await browser.close();
}
