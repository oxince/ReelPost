// Menschliche Bedienung: Die Maus fährt in einem Bogen zum Ziel statt zu springen, klickt nicht exakt in die
// Mitte, hält die Taste kurz gedrückt, und Text wird in wechselndem Tempo getippt. Gilt nur für Seiten, die
// mit humanize() angemeldet wurden (die Upload-Seiten); Abfragen im Hintergrund bleiben, wie sie sind.
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const rand = (min, max) => min + Math.random() * (max - min);
/** Zufallswert um die Mitte gehäuft (Summe dreier Zufallszahlen). */
const bell = (min, max) => min + ((Math.random() + Math.random() + Math.random()) / 3) * (max - min);

const human = new WeakSet(); // Seiten mit menschlicher Bedienung
const cursor = new WeakMap(); // Seite → letzte Mausposition
let patched = false;

export const isHuman = (page) => human.has(page);

async function viewport(page) {
  return (
    page.viewportSize() ||
    (await page.evaluate(() => ({ width: window.innerWidth, height: window.innerHeight })).catch(() => null)) || { width: 1400, height: 900 }
  );
}

async function position(page) {
  let p = cursor.get(page);
  if (!p) {
    const v = await viewport(page);
    p = { x: v.width * rand(0.25, 0.75), y: v.height * rand(0.25, 0.75) };
    cursor.set(page, p);
  }
  return p;
}

/** Fährt die Maus in einem leichten Bogen mit An- und Auslauf zum Punkt. */
export async function moveTo(page, x, y) {
  const from = await position(page);
  const dx = x - from.x;
  const dy = y - from.y;
  const dist = Math.hypot(dx, dy);
  if (dist < 2) return;
  // Zwei Stützpunkte seitlich der Geraden ergeben den Bogen
  const bend = dist * rand(0.05, 0.22) * (Math.random() < 0.5 ? -1 : 1);
  const nx = -dy / dist;
  const ny = dx / dist;
  const c1 = { x: from.x + dx * rand(0.2, 0.4) + nx * bend, y: from.y + dy * rand(0.2, 0.4) + ny * bend };
  const c2 = { x: from.x + dx * rand(0.6, 0.8) + nx * bend * rand(0.3, 0.9), y: from.y + dy * rand(0.6, 0.8) + ny * bend * rand(0.3, 0.9) };
  const steps = Math.round(Math.min(70, Math.max(9, dist / rand(9, 14))));
  const duration = Math.min(1300, 170 + dist * rand(0.75, 1.25) + rand(0, 120));
  for (let i = 1; i <= steps; i++) {
    const t = i / steps;
    const e = t < 0.5 ? 2 * t * t : 1 - (-2 * t + 2) ** 2 / 2; // langsam los, langsam ankommen
    const u = 1 - e;
    const last = i === steps;
    const px = u ** 3 * from.x + 3 * u * u * e * c1.x + 3 * u * e * e * c2.x + e ** 3 * x + (last ? 0 : rand(-0.7, 0.7));
    const py = u ** 3 * from.y + 3 * u * u * e * c1.y + 3 * u * e * e * c2.y + e ** 3 * y + (last ? 0 : rand(-0.7, 0.7));
    await page.mouse.move(px, py);
    cursor.set(page, { x: px, y: py });
    await sleep((duration / steps) * rand(0.6, 1.4));
  }
}

/** Trifft der Punkt wirklich das Element (oder etwas darin)? */
function hits(locator, x, y) {
  return locator
    .evaluate(
      (el, p) => {
        let t = document.elementFromPoint(p.x, p.y);
        while (t && t.shadowRoot) {
          const inner = t.shadowRoot.elementFromPoint(p.x, p.y);
          if (!inner || inner === t) break;
          t = inner;
        }
        for (let n = t; n; n = n.parentNode || n.host) if (n === el) return true;
        return false;
      },
      { x, y },
      { timeout: 3000 },
    )
    .catch(() => false);
}

/** Rollt mit dem Mausrad, bis das Element im Fenster liegt (soweit das Rad die richtige Fläche bewegt). */
async function wheelIntoView(locator, page) {
  const v = await viewport(page);
  let stuck = 0;
  for (let i = 0; i < 14; i++) {
    const box = await locator.boundingBox({ timeout: 2000 }).catch(() => null);
    if (!box) return;
    const mid = box.y + box.height / 2;
    if (mid > 40 && mid < v.height - 40) return;
    const delta = Math.sign(mid - v.height / 2) * Math.min(Math.abs(mid - v.height / 2), rand(160, 420));
    await page.mouse.wheel(0, delta);
    await sleep(rand(70, 190));
    const after = await locator.boundingBox({ timeout: 2000 }).catch(() => null);
    if (!after || Math.abs(after.y - box.y) < 2) {
      if (++stuck >= 2) return; // das Rad bewegt hier nichts – Playwright rückt das Element gleich selbst ins Bild
    } else stuck = 0;
  }
}

/** Wartet, bis das Element sichtbar, bedienbar und zur Ruhe gekommen ist; liefert seinen Rahmen (sonst null). */
async function settled(locator, timeout) {
  const deadline = Date.now() + timeout;
  await locator.waitFor({ state: 'visible', timeout });
  let last = null;
  while (Date.now() < deadline) {
    const box = await locator.boundingBox({ timeout: 2000 }).catch(() => null);
    const usable = box && box.width >= 3 && box.height >= 3 && (await locator.isEnabled({ timeout: 2000 }).catch(() => false));
    if (usable && last && Math.abs(box.x - last.x) < 1 && Math.abs(box.y - last.y) < 1 && Math.abs(box.width - last.width) < 1) return box;
    last = usable ? box : null;
    await sleep(90);
  }
  return null;
}

async function humanClick(locator, original, options) {
  const page = locator.page();
  const timeout = options.timeout ?? 30_000;
  const started = Date.now();
  let box = await settled(locator, timeout);
  if (!box) return original.call(locator, options);
  await wheelIntoView(locator, page).catch(() => {});
  await locator.scrollIntoViewIfNeeded({ timeout: 5000 }).catch(() => {}); // falls das Rad es nicht ins Bild gebracht hat
  // ein Punkt im mittleren Bereich, nicht die exakte Mitte; er muss das Element wirklich treffen (nichts liegt darüber)
  let point = null;
  for (let attempt = 0; !point && Date.now() - started < timeout; attempt++) {
    box = await settled(locator, Math.max(1000, timeout - (Date.now() - started)));
    if (!box) break;
    const tries = [
      { x: box.x + box.width * bell(0.28, 0.72), y: box.y + box.height * bell(0.3, 0.7) },
      { x: box.x + box.width / 2, y: box.y + box.height / 2 },
    ];
    for (const p of tries) {
      if (await hits(locator, p.x, p.y)) {
        point = p;
        break;
      }
    }
    if (!point) await sleep(250);
  }
  // nicht frei geworden: Playwright entscheiden lassen (wartet weiter oder meldet den Fehler wie bisher)
  if (!point) return original.call(locator, { ...options, timeout: Math.max(1000, timeout - (Date.now() - started)) });
  await moveTo(page, point.x, point.y);
  await sleep(bell(70, 260)); // kurzes Zögern über dem Ziel
  await page.mouse.down();
  await sleep(bell(45, 135));
  await page.mouse.up();
  await sleep(rand(40, 120));
}

/** Tippt Text mit wechselndem Tempo; Emojis und Zeichen ohne Taste kommen am Stück (wie aus der Emoji-Auswahl). */
async function humanType(page, original, text) {
  const chars = [...new Intl.Segmenter(undefined, { granularity: 'grapheme' }).segment(String(text))].map((s) => s.segment);
  const pace = chars.length > 240 ? 0.6 : 1; // lange Texte etwas zügiger
  for (let i = 0; i < chars.length; i++) {
    const ch = chars[i];
    if (ch.length > 1 || /[\u2000-\uFFFF]/.test(ch)) await page.keyboard.insertText(ch);
    else await original(ch);
    let wait = bell(45, 215) * pace;
    if (ch === ' ' && Math.random() < 0.14) wait += rand(180, 620) * pace; // kurzes Nachdenken zwischen Wörtern
    else if (/[.,!?]/.test(ch)) wait += rand(60, 260) * pace;
    if (i < chars.length - 1) await sleep(wait);
  }
}

/** Schaltet die menschliche Bedienung für diese Seite ein. */
export function humanize(page) {
  human.add(page);
  const type = page.keyboard.type.bind(page.keyboard);
  page.keyboard.type = (text) => humanType(page, type, text);
  if (patched) return page;
  patched = true;
  const proto = Object.getPrototypeOf(page.locator('body'));
  const original = proto.click;
  proto.click = function (options = {}) {
    if (!human.has(this.page()) || options.force || options.trial || options.position) return original.call(this, options);
    return humanClick(this, original, options);
  };
  return page;
}

/**
 * Wählt eine Datei so aus, wie man es von Hand tut: Klick auf den Auswahl-Knopf, dann die Datei im Dialog.
 * (Der Dateidialog von Windows erscheint dabei nicht – Chrome reicht die Auswahl direkt weiter.)
 * triggers: mögliche Auswahl-Knöpfe; greift keiner, wird die Datei wie bisher direkt ins Feld gesetzt.
 */
export async function pickFile(page, input, file, triggers = []) {
  if (human.has(page)) {
    for (const candidate of triggers) {
      const el = candidate.filter({ visible: true }).first();
      if (!(await el.isVisible().catch(() => false))) continue;
      const waiting = page.waitForEvent('filechooser', { timeout: 6000 }).catch(() => null);
      await el.click({ timeout: 5000 }).catch(() => {});
      const chooser = await waiting;
      if (process.env.REELPOST_TRACE) console.error(`[pickFile] ${chooser ? 'per Klick' : 'kein Dialog, direkt'}`);
      if (chooser) {
        await sleep(bell(900, 2600)); // so lange dauert es, die Datei im Dialog zu finden
        await chooser.setFiles(file);
        return true;
      }
      break;
    }
  }
  await input.setInputFiles(file);
  return false;
}
