// Baut die Emoji-Datei der App: alle Emojis als Bilder (64 px) samt deutschen Namen und Suchwörtern.
//
//   mkdir tmp && cd tmp && mkdir bilder namen
//   npm pack emoji-datasource-google emojibase-data
//   tar -xzf emoji-datasource-google-<version>.tgz -C bilder
//   tar -xzf emojibase-data-<version>.tgz -C namen
//   node ..\app\tools\build-emoji.mjs bilder\package namen\package ..\assets\emoji\emoji.pak
//
// Mitgeliefert ist die Fassung mit Googles Noto-Emojis (emoji.pak, frei lizenziert). Mit dem Paket
// emoji-datasource-apple und dem Ziel assets\emoji\apple.pak entsteht eine Fassung mit Apples Grafiken; die App
// bevorzugt sie. Apples Grafiken stehen unter keiner freien Lizenz: nur für den eigenen PC, nicht weitergeben.
import fs from 'node:fs';
import path from 'node:path';

const [imagesDir, namesDir, outFile] = process.argv.slice(2);
if (!imagesDir || !namesDir || !outFile) {
  console.error('Aufruf: node build-emoji.mjs <emoji-datasource-google|apple> <emojibase-data> <ausgabe.pak>');
  process.exit(1);
}

// Bilderpaket: google, apple, …
const vendor = fs.readdirSync(path.join(imagesDir, 'img')).find((d) => fs.existsSync(path.join(imagesDir, 'img', d, '64')));
if (!vendor) throw new Error(`Keine Emoji-Bilder in ${imagesDir}`);

const GROUPS = ['Smileys & Emotion', 'People & Body', 'Animals & Nature', 'Food & Drink', 'Travel & Places', 'Activities', 'Objects', 'Symbols', 'Flags'];
const TONES = ['1F3FB', '1F3FC', '1F3FD', '1F3FE', '1F3FF'];
const VS = 0xfe0f;

const parse = (unified) => unified.split('-').map((h) => parseInt(h, 16));
const key = (cps) => cps.filter((c) => c !== VS).map((c) => c.toString(16)).join('-');
const lower = (text) => text.toLocaleLowerCase('de');

// Deutsche Namen und Suchwörter
const german = new Map();
for (const e of JSON.parse(fs.readFileSync(path.join(namesDir, 'de', 'data.json'), 'utf8'))) {
  german.set(key(parse(e.hexcode)), { label: e.label, tags: e.tags || [] });
  for (const sk of e.skins || []) german.set(key(parse(sk.hexcode)), { label: sk.label, tags: e.tags || [] });
}

const source = JSON.parse(fs.readFileSync(path.join(imagesDir, 'emoji.json'), 'utf8'));
source.sort((a, b) => a.sort_order - b.sort_order);

const entries = [];
const blobs = [];
let blobSize = 0;
let missing = 0;

function add(e, base, parent, toneKey) {
  if (!e[`has_img_${vendor}`]) return -1;
  const file = path.join(imagesDir, 'img', vendor, '64', e.image);
  if (!fs.existsSync(file)) {
    missing++;
    return -1;
  }
  const png = fs.readFileSync(file);
  const cps = parse(e.unified);
  const de = german.get(key(cps)) || (base && german.get(key(parse(base.unified))));
  const english = lower((base || e).name || (base || e).short_name || '');
  const name = de ? de.label : english;
  const words = new Set([lower(name), english]);
  for (const t of (de && de.tags) || []) words.add(lower(t));
  for (const sn of (base || e).short_names || []) words.add(lower(sn.replace(/[_-]/g, ' ')));

  let tone = 0;
  if (toneKey) tone = TONES.includes(toneKey) ? TONES.indexOf(toneKey) + 1 : 6;
  const group = GROUPS.indexOf((base || e).category);
  let flags = 0;
  // Zeichen wie © oder ™ sind ohne Variantenwähler normaler Text und bleiben das auch
  if (cps.length === 2 && cps[1] === VS && cps[0] < 0x2600) flags |= 1;
  if (parent >= 0) flags |= 2;

  entries.push({ group: group < 0 ? 255 : group, flags, tone, cps, parent, name, keywords: [...words].filter(Boolean).join(' '), off: blobSize, len: png.length });
  blobs.push(png);
  blobSize += png.length;
  return entries.length - 1;
}

for (const e of source) {
  const index = add(e, null, -1, null);
  if (index < 0 || !e.skin_variations) continue;
  const tones = Object.keys(e.skin_variations).sort((a, b) => (TONES.includes(a) ? 0 : 1) - (TONES.includes(b) ? 0 : 1) || a.localeCompare(b));
  for (const t of tones) add(e.skin_variations[t], e, index, t);
}

if (entries.length > 6000) throw new Error('Zu viele Emojis für den privaten Zeichenbereich.');

const parts = [];
for (const e of entries) {
  const name = Buffer.from(e.name, 'utf8');
  const kw = Buffer.from(e.keywords, 'utf8');
  const head = Buffer.alloc(20 + e.cps.length * 4);
  head.writeUInt8(e.group, 0);
  head.writeUInt8(e.flags, 1);
  head.writeUInt8(e.tone, 2);
  head.writeUInt8(e.cps.length, 3);
  head.writeUInt16LE(e.parent < 0 ? 0xffff : e.parent, 4);
  head.writeUInt16LE(name.length, 6);
  head.writeUInt16LE(kw.length, 8);
  head.writeUInt16LE(0, 10);
  head.writeUInt32LE(e.off, 12);
  head.writeUInt32LE(e.len, 16);
  e.cps.forEach((c, i) => head.writeUInt32LE(c, 20 + i * 4));
  parts.push(head, name, kw);
}
const table = Buffer.concat(parts);
const header = Buffer.alloc(16);
header.write('RPEMOJI1', 0, 'latin1');
header.writeUInt32LE(entries.length, 8);
header.writeUInt32LE(table.length, 12);

fs.mkdirSync(path.dirname(outFile), { recursive: true });
fs.writeFileSync(outFile, Buffer.concat([header, table, ...blobs]));
const withGerman = entries.filter((e) => german.has(key(e.cps))).length;
console.log(`${entries.length} Emojis, ${withGerman} mit deutschem Namen, ${missing} Bilder fehlen, ${(fs.statSync(outFile).size / 1048576).toFixed(1)} MB -> ${outFile}`);
