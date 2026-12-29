// TikTok Studio – Web-Upload. Die Sprache folgt dem Konto, deshalb data-e2e-Attribute und DE/EN-Texte.
import { pickFile } from '../human.js';
import { UnconfirmedError, assertLanded, exact, firstVisible, need, pause, sleep, waitFor } from '../util.js';

export const key = 'tiktok';
export const name = 'TikTok';
export const loginUrl = 'https://www.tiktok.com/login';
const UPLOAD_URL = 'https://www.tiktok.com/tiktokstudio/upload?from=webapp';

async function landed(page) {
  await page.goto(UPLOAD_URL, { waitUntil: 'domcontentloaded' });
  return waitFor(
    async () => {
      if (/\/login/.test(page.url())) return 'login';
      if ((await page.locator('input[type="file"]').count()) > 0) return 'upload';
      return null;
    },
    { timeout: 45_000 },
  );
}

export async function isLoggedIn(page) {
  return (await landed(page)) === 'upload';
}

export async function dismissOverlays(page) {
  // Cookie-Banner (Shadow DOM) – notfalls einfach entfernen
  const banner = page.locator('tiktok-cookie-banner');
  if ((await banner.count()) > 0) {
    await banner.locator('button').last().click({ timeout: 2000 }).catch(() => {});
    await page.evaluate(() => document.querySelector('tiktok-cookie-banner')?.remove()).catch(() => {});
  }
  // Die Hinweise erscheinen zeitversetzt: so lange prüfen, bis zweimal hintereinander nichts mehr kam.
  for (let i = 0, quiet = 0; i < 10 && quiet < 2; i++) {
    let acted = false;
    // Abfragen wie „Automatische Inhaltsprüfungen aktivieren?“ → ablehnen, damit keine Einstellung verändert wird
    const modal = page.locator('.TUXModal[role="dialog"]').last();
    if (await modal.isVisible().catch(() => false)) {
      const decline = modal.getByRole('button', { name: exact('Abbrechen', 'Cancel', 'Not now', 'Jetzt nicht') }).first();
      if (await decline.isVisible().catch(() => false)) await decline.click().catch(() => {});
      else await modal.locator('.common-modal-close-icon').first().click().catch(() => {});
      acted = true;
    }
    // Tutorial-Hinweise
    const gotIt = page.getByRole('button', { name: exact('Verstanden', 'Got it') }).first();
    if (await gotIt.isVisible().catch(() => false)) {
      await gotIt.click().catch(() => {});
      acted = true;
    }
    const tour = page.locator('button[data-test-id="button-primary"], button[data-test-id="button-skip"]').first();
    if (await tour.isVisible().catch(() => false)) {
      await tour.click().catch(() => {});
      acted = true;
    }
    quiet = acted ? 0 : quiet + 1;
    await sleep(900);
  }
  // Die Tutorial-Tour legt ein Overlay über die Seite, das Klicks abfängt
  await page.evaluate(() => document.querySelector('#react-joyride-portal')?.remove()).catch(() => {});
}

async function setCover(page, image) {
  const entry = await need(
    [page.locator('[data-e2e="cover_container"] .cover-container'), page.locator('[data-e2e="cover_container"]').getByText(/Cover bearbeiten|Edit cover/i)],
    'TikTok „Cover bearbeiten“',
  );
  await entry.click();
  const editor = page.locator('.cover-editor-container').last();
  await editor.waitFor({ state: 'visible', timeout: 20_000 });
  await pause(800, 1200);
  const input = editor.locator('input[type="file"][accept*="image"]').first();
  await input.waitFor({ state: 'attached', timeout: 15_000 });
  await input.setInputFiles(image);
  await pause(2500, 3500); // Bild wird in den Editor geladen
  const save = await need(
    [editor.locator('.cover-editor-header button').filter({ hasText: exact('Speichern', 'Save', 'Confirm', 'Bestätigen') })],
    'TikTok-Cover „Speichern“',
  );
  await waitFor(async () => (await save.getAttribute('aria-disabled')) !== 'true', { timeout: 30_000 });
  await save.click();
  const closed = await waitFor(async () => !(await editor.isVisible().catch(() => false)), { timeout: 30_000 });
  if (!closed) throw new Error('TikTok-Cover-Editor ließ sich nicht speichern.');
  await pause();
}

async function typeCaption(page, editor, caption) {
  await editor.click();
  await pause(200, 400);
  await page.keyboard.press('Control+A');
  await page.keyboard.press('Backspace');
  await pause(200, 400);

  const lines = caption.split(/\r?\n/);
  for (let l = 0; l < lines.length; l++) {
    if (l > 0) await page.keyboard.press('Enter');
    const words = lines[l].split(' ');
    for (let w = 0; w < words.length; w++) {
      const word = words[w];
      const last = w === words.length - 1;
      if (/^[#@]\S+/.test(word)) {
        // Hashtags/Erwähnungen werden erst durch Auswahl aus der Vorschlagsliste zu echten Tags.
        // Die Liste lädt verzögert nach – deshalb auf den exakt passenden Eintrag warten und ihn anklicken.
        await page.keyboard.type(word, { delay: 70 });
        const wanted = word.toLowerCase();
        const option = await waitFor(
          async () => {
            const options = page.locator('[class*="mention-list-popover"] [role="option"]');
            const texts = await options.allInnerTexts();
            const index = texts.findIndex((t) => {
              const first = t.trim().split(/\s+/)[0].toLowerCase();
              return first === wanted || first === wanted.slice(1);
            });
            return index >= 0 ? options.nth(index) : null;
          },
          { timeout: 5000, interval: 300 },
        );
        if (option) {
          await option.click().catch(() => {});
          await sleep(400); // TikTok hängt selbst ein Leerzeichen an
        } else {
          await page.keyboard.type(' '); // kein Vorschlag: als normaler Text, TikTok erkennt #tag meist trotzdem
        }
      } else {
        const text = last ? word : `${word} `;
        // Emojis bestehen oft aus mehreren Zeichen (Hautton, Flaggen): am Stück einfügen, nicht Zeichen für Zeichen
        if (/[\u2000-\uFFFF]/.test(text)) await page.keyboard.insertText(text);
        else await page.keyboard.type(text, { delay: 15 });
      }
    }
  }
}

// ---------------------------------------------------------------- TikTok Shop

const SHOP_API = 'https://shop.tiktok.com/api/v1/streamer_desktop';
export const PRODUCT_NAME_MAX = 30; // so viele Zeichen lässt TikTok für den Namen im Video zu

/** Kürzt einen Produkttitel an einer Wortgrenze auf die erlaubte Länge. */
export function shortName(title, max = PRODUCT_NAME_MAX) {
  const chars = [...String(title || '').replace(/\s+/g, ' ').trim()];
  if (chars.length <= max) return chars.join('');
  const cut = chars.slice(0, max + 1).join('');
  const space = cut.lastIndexOf(' ');
  return (space >= max / 2 ? cut.slice(0, space) : chars.slice(0, max).join('')).replace(/[\s,;:&+\-–]+$/, '');
}

/**
 * Liest die Produkte, die das Konto in Videos verlinken darf: den eigenen TikTok Shop und das Schaufenster.
 * Genutzt wird dieselbe Abfrage wie im Dialog „Produktlinks hinzufügen“ von TikTok Studio; es wird keine Seite geöffnet.
 * Ohne TikTok Shop (oder ohne Anmeldung) ist die Liste leer.
 */
export async function listProducts(context, browser) {
  const major = (browser.version().match(/\d+/) || ['140'])[0];
  const headers = {
    accept: 'application/json, text/plain, */*',
    referer: 'https://www.tiktok.com/',
    'user-agent': `Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/${major}.0.0.0 Safari/537.36`,
  };
  const get = async (url) => {
    try {
      const res = await context.request.get(url, { headers, timeout: 25_000 });
      const json = res.ok() ? await res.json() : null;
      return json && json.code === 0 ? json.data || {} : null;
    } catch {
      return null;
    }
  };
  const account = await get(`${SHOP_API}/account_info/get`);
  const byId = new Map();
  const add = (p, source) => {
    if (!p?.product_id || byId.has(p.product_id)) return false;
    const cover = p.cover?.url_list?.[0] || p.cover?.thumb_url_list?.[0] || '';
    byId.set(p.product_id, {
      id: String(p.product_id),
      title: String(p.title || '').trim(),
      price: String(p.format_available_price || ''),
      stock: Number.isFinite(p.stock_num) ? p.stock_num : null,
      available: p.stock_status === undefined || p.stock_status === 1,
      source,
      coverUrl: cover,
    });
    return true;
  };
  const page = 50;
  const collect = async (source, urlFor) => {
    for (let offset = 0; offset < 1000; offset += page) {
      const data = await get(urlFor(offset));
      const list = data?.products || [];
      let fresh = 0;
      for (const p of list) if (add(p, source)) fresh++;
      // Ende: letzte Seite erreicht – oder die Seite brachte nichts Neues (dann zählt der Server anders als gedacht)
      if (list.length < page || !fresh || (data.total && offset + list.length >= data.total)) break;
    }
  };
  await collect('shop', (o) => `${SHOP_API}/selection/search?search_type=3&keyword=&origin=2&cursor=${o}&count=${page}&aid=1180`);
  await collect('showcase', (o) => `${SHOP_API}/showcase_product/list?offset=${o}&count=${page}`);
  return {
    shop: byId.size > 0,
    account: account ? { name: account.user_name || '', nick: account.nick_name || '', seller: Boolean(account.shop_account_official || account.seller_type) } : null,
    products: [...byId.values()],
  };
}

/** Verknüpft Produkte über „Link hinzufügen → Produkte“ mit dem Video (mehrere möglich). */
async function addProducts(page, products, log) {
  const anchor = page.locator('[data-e2e="anchor_container"]').first();
  if (!(await anchor.isVisible().catch(() => false)))
    throw new Error('TikTok bietet hier kein „Link hinzufügen“ an – ist TikTok Shop für dieses Konto aktiv?');
  await anchor.scrollIntoViewIfNeeded().catch(() => {});
  const modal = () => page.locator('.TUXModal[role="dialog"]').last();
  const proceed = async (words, what) => {
    const btn = await need([modal().getByRole('button', { name: exact(...words) })], what, 20_000);
    if (!(await waitFor(async () => (await btn.getAttribute('aria-disabled')) !== 'true', { timeout: 15_000 }))) throw new Error(`${what} bleibt gesperrt.`);
    await btn.click();
  };

  for (const product of products) {
    const label = product.name || product.title || product.id;
    log(`Produkt verknüpfen: ${label} …`);
    const tags = anchor.locator('.anchor-tag');
    const before = await tags.count();
    const addBtn = anchor.locator('button').first();
    if ((await addBtn.getAttribute('aria-disabled')) === 'true') throw new Error(`TikTok lässt keine weiteren Produktlinks zu (${before} sind verknüpft).`);
    await addBtn.click();

    // 1) Link-Typ „Produkte“
    const combo = await need([page.locator('.TUXModal[role="dialog"] button[role="combobox"]')], 'TikTok-Dialog „Link hinzufügen“', 15_000);
    if (!/Produkt|Product/i.test(await combo.innerText())) {
      await combo.click();
      const option = await need([page.locator('[role="option"]').filter({ hasText: /Produkt|Product/i })], 'TikTok-Link-Typ „Produkte“', 8000);
      await option.click();
      await pause(300, 600);
    }
    await proceed(['Weiter', 'Next'], 'TikTok-Button „Weiter“');

    // 2) Produkt über seine Nummer suchen und auswählen
    const tabs = modal().locator('.TUXTabBar-itemTitle');
    await tabs.first().waitFor({ state: 'visible', timeout: 25_000 });
    if (product.source === 'showcase' && (await tabs.count()) > 1) {
      await tabs.nth(1).click();
      await pause(900, 1400);
    }
    const radios = modal().locator('input[type="radio"]');
    // Erst wenn die erste Liste da ist, nimmt der Dialog eine Suche zuverlässig an (vorher leert er das Feld wieder).
    await waitFor(async () => (await radios.count()) > 0, { timeout: 15_000 });
    await pause(500, 800);
    let index = null;
    for (let attempt = 0; attempt < 3 && !index; attempt++) {
      const search = await need([modal().locator('input.TUXTextInputCore-input')], 'TikTok-Produktsuche', 15_000);
      await search.click();
      await page.keyboard.press('Control+A');
      await page.keyboard.type(product.id, { delay: 25 });
      await pause(250, 400);
      if ((await search.inputValue().catch(() => '')) !== product.id) continue; // Eingabe wurde verschluckt
      await page.keyboard.press('Enter');
      await pause(1100, 1500); // die alte Liste weicht dem Suchergebnis
      index = await waitFor(
        async () => {
          // die Zeile, in der die Produktnummer steht
          const hit = await radios.evaluateAll((els, id) => {
            return els.findIndex((el) => {
              for (let n = el.parentElement, i = 0; n && i < 7; n = n.parentElement, i++) {
                if (n.querySelectorAll('input[type="radio"]').length > 1) return false;
                if ((n.innerText || '').includes(id)) return true;
              }
              return false;
            });
          }, product.id);
          return hit >= 0 ? hit + 1 : null;
        },
        { timeout: 9000, interval: 400 },
      );
      if (!index) continue;
      await radios.nth(index - 1).click({ force: true, timeout: 5000 }).catch(() => {});
      await pause(300, 600);
      // Gegenprobe: Ausgewählt ist wirklich die Zeile mit dieser Produktnummer (die Liste kann sich noch verschoben haben)
      const right = await radios.evaluateAll((els, id) => {
        const el = els.find((e) => e.checked);
        for (let n = el?.parentElement, i = 0; n && i < 7; n = n.parentElement, i++) {
          if (n.querySelectorAll('input[type="radio"]').length > 1) return false;
          if ((n.innerText || '').includes(id)) return true;
        }
        return false;
      }, product.id);
      if (!right) index = null;
    }
    if (!index) throw new Error(`Produkt ${product.id} („${label}“) wurde in TikTok nicht gefunden – bitte die Produktliste aktualisieren.`);
    await proceed(['Weiter', 'Next'], 'TikTok-Button „Weiter“ (Produkt)');

    // 3) Name, der im Video erscheint
    await waitFor(async () => (await modal().locator('input[type="radio"]').count()) === 0, { timeout: 15_000 });
    const nameInput = await need([modal().locator('input.TUXTextInputCore-input')], 'TikTok-Feld „Produktname“', 15_000);
    const name = [...String(product.name || '').trim()].slice(0, PRODUCT_NAME_MAX).join('');
    if (name) {
      await nameInput.click();
      await page.keyboard.press('Control+A');
      await page.keyboard.type(name, { delay: 20 });
      await pause(200, 400);
    }
    await proceed(['Hinzufügen', 'Add'], 'TikTok-Button „Hinzufügen“');
    const added = await waitFor(async () => (await tags.count()) > before, { timeout: 20_000 });
    if (!added) {
      const why = (await modal().innerText().catch(() => '')).replace(/\s+/g, ' ').trim().slice(0, 160);
      throw new Error(`TikTok hat den Produktlink „${label}“ nicht übernommen${why ? `: ${why}` : '.'}`);
    }
    await pause(500, 900);
  }
}

export async function upload(page, post, { dryRun, log }) {
  assertLanded(await landed(page), 'upload', name);
  await dismissOverlays(page);

  log('Datei auswählen …');
  await pickFile(page, page.locator('input[type="file"]').first(), post.file, [
    page.locator('button[data-e2e="select_video_button"]'),
    page.getByRole('button', { name: exact('Video auswählen', 'Videos auswählen', 'Select video', 'Select videos') }),
  ]);

  const editor = await need(
    [page.locator('.public-DraftEditor-content'), page.locator('div[contenteditable="true"]')],
    'TikTok-Beschreibungsfeld',
    90_000,
  );
  await pause(1500, 2500);
  await dismissOverlays(page);

  if (post.thumbnail) {
    log('Cover hochladen …');
    await setCover(page, post.thumbnail);
  }

  log('Beschreibung eintragen …');
  await typeCaption(page, editor, post.caption);
  await pause();

  if (post.products?.length) await addProducts(page, post.products, log);

  log('Warte, bis der Upload abgeschlossen ist …');
  const postBtn = await need([page.locator('button[data-e2e="post_video_button"]')], 'TikTok-Button „Post“');
  const ready = await waitFor(
    async () => {
      const disabled = await postBtn.getAttribute('data-disabled');
      const ariaDisabled = await postBtn.getAttribute('aria-disabled');
      const native = await postBtn.isDisabled().catch(() => false);
      return disabled !== 'true' && ariaDisabled !== 'true' && !native;
    },
    { timeout: 20 * 60_000, interval: 2000 },
  );
  if (!ready) throw new Error('TikTok-Upload wurde nicht innerhalb von 20 Minuten fertig.');
  await pause(1500, 2500);

  if (dryRun) {
    log('Probelauf: „Post“ wird nicht geklickt.');
    return {};
  }

  log('Veröffentlichen …');
  await postBtn.scrollIntoViewIfNeeded().catch(() => {});
  await postBtn.click();

  // Falls die Inhaltsprüfung noch läuft, fragt TikTok nach: trotzdem jetzt posten
  const ask = await firstVisible([page.locator('.TUXModal[role="dialog"]')], 6000);
  if (ask) {
    const now = ask
      .getByRole('button', { name: /Post now|Jetzt posten|Jetzt veröffentlichen|Trotzdem (posten|veröffentlichen)|Post anyway/i })
      .first();
    if (await now.isVisible().catch(() => false)) await now.click().catch(() => {});
    else throw new UnconfirmedError('TikTok zeigt nach dem Klick eine unbekannte Rückfrage – bitte im Browser prüfen.');
  }

  const confirmed = await waitFor(
    async () =>
      /tiktokstudio\/content/.test(page.url()) ||
      (await page
        .getByText(/Your video has been uploaded|Video published|has been published|Manage posts|Video wurde (hochgeladen|veröffentlicht)|Beiträge verwalten/i)
        .first()
        .isVisible()
        .catch(() => false)),
    { timeout: 120_000 },
  );
  if (!confirmed) throw new UnconfirmedError('TikTok hat die Veröffentlichung nicht bestätigt – bitte im Profil prüfen.');
  return {};
}
