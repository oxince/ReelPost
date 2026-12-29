// Facebook – Reel-Composer. Gepostet wird als das Profil bzw. die Seite, die im Browser gerade aktiv ist.
import { pickFile } from '../human.js';
import { UnconfirmedError, assertLanded, exact, firstVisible, need, pause, replaceText, waitFor } from '../util.js';

export const key = 'facebook';
export const name = 'Facebook';
export const loginUrl = 'https://www.facebook.com/login';
const CREATE_URL = 'https://www.facebook.com/reels/create/';

const byLabel = (page, ...labels) =>
  page.locator(labels.map((l) => `div[role="button"][aria-label="${l}"], button[aria-label="${l}"]`).join(', '));

async function landed(page) {
  await page.goto(CREATE_URL, { waitUntil: 'domcontentloaded' });
  return waitFor(
    async () => {
      if (/\/login|checkpoint/.test(page.url())) return 'login';
      if ((await page.locator('form#login_form, input[name="pass"]').count()) > 0) return 'login';
      if ((await page.locator('input[type="file"]').count()) > 0) return 'create';
      return null;
    },
    { timeout: 45_000 },
  );
}

export async function isLoggedIn(page) {
  return (await landed(page)) === 'create';
}

const enabled = async (el) => (await el.getAttribute('aria-disabled').catch(() => null)) !== 'true';

export async function upload(page, post, { dryRun, log }) {
  assertLanded(await landed(page), 'create', name);
  await pause(1000, 1800);

  log('Datei auswählen …');
  const inputs = page.locator('input[type="file"]');
  const videoInput = (await page.locator('input[type="file"][accept*="video"]').count())
    ? page.locator('input[type="file"][accept*="video"]').first()
    : inputs.first();
  await pickFile(page, videoInput, post.file, [
    page.locator('div[role="button"]').filter({ hasText: /^(Video hinzufügen|Add video|Video hochladen|Upload video)/i }),
  ]);
  await pause(2500, 3500);

  const textbox = () =>
    firstVisible([page.locator('div[role="textbox"][contenteditable="true"]'), page.locator('div[contenteditable="true"]')], 1500);

  log('Weiter bis zur Beschreibung …');
  let box = null;
  for (let i = 0; i < 5 && !(box = await textbox()); i++) {
    const next = await firstVisible([byLabel(page, 'Next', 'Weiter')], 30_000);
    if (!next) break;
    await waitFor(() => enabled(next), { timeout: 5 * 60_000, interval: 1000 });
    await next.click();
    await pause(1500, 2400);
  }
  if (!box) throw new Error('Element nicht gefunden: Facebook-Beschreibungsfeld.');

  if (post.thumbnail) {
    log('Thumbnail hochladen …');
    const edit = await firstVisible(
      [page.locator('[aria-label="Edit"], [aria-label="Bearbeiten"]'), page.getByText(exact('Edit', 'Bearbeiten'))],
      6000,
    );
    if (!edit) {
      log('  Hinweis: Thumbnail-Bearbeitung nicht gefunden – Facebook nimmt ein Standbild aus dem Video.');
    } else {
      await edit.click();
      // Der Thumbnail-Dialog liegt im Reel-Dialog; er ist der innerste mit „Abbrechen“ und Bild-Upload.
      const cancelSel = 'div[role="button"][aria-label="Cancel"], div[role="button"][aria-label="Abbrechen"]';
      const thumbDialog = page
        .locator('div[role="dialog"]')
        .filter({ has: page.locator('input[type="file"][accept*=".png"], input[type="file"][accept*="image"]') })
        .filter({ has: page.locator(cancelSel) })
        .last();
      const input = thumbDialog.locator('input[type="file"]').first();
      await input.waitFor({ state: 'attached', timeout: 15_000 });
      await input.setInputFiles(post.thumbnail);
      await pause(2500, 3500);
      const save = await need(
        [thumbDialog.locator('div[role="button"][aria-label="Save"], div[role="button"][aria-label="Speichern"]').filter({ hasText: exact('Save', 'Speichern') })],
        'Facebook-Thumbnail „Speichern“',
      );
      await waitFor(() => enabled(save), { timeout: 30_000 });
      await save.click();
      // Zu, sobald kein „Abbrechen“ mehr sichtbar ist (der Reel-Dialog selbst hat ebenfalls einen „Save“-Button)
      const closed = await waitFor(async () => (await page.locator(cancelSel).filter({ visible: true }).count()) === 0, { timeout: 30_000 });
      if (!closed) throw new Error('Facebook-Thumbnail ließ sich nicht speichern.');
      await pause();
      box = (await textbox()) || box;
    }
  }

  log('Beschreibung eintragen …');
  await replaceText(page, box, post.caption);
  // Endet der Text auf einem Hashtag, bleibt die Vorschlagsliste offen – ein Leerzeichen schließt sie.
  if (/[#@]\S+$/.test(post.caption)) await page.keyboard.type(' ');
  await pause(800, 1200);

  const publish = await need(
    [byLabel(page, 'Publish', 'Veröffentlichen', 'Post', 'Posten', 'Share now', 'Jetzt teilen')],
    'Facebook-Button „Veröffentlichen“',
  );
  log('Warte, bis der Upload abgeschlossen ist …');
  const ready = await waitFor(() => enabled(publish), { timeout: 20 * 60_000, interval: 1500 });
  if (!ready) throw new Error('Facebook-Upload wurde nicht innerhalb von 20 Minuten fertig.');

  if (dryRun) {
    log('Probelauf: „Veröffentlichen“ wird nicht geklickt.');
    return {};
  }

  log('Veröffentlichen …');
  await publish.click();

  await pause(2500, 3500);
  const confirmed = await waitFor(
    async () =>
      !/\/reels\/create/.test(page.url()) ||
      // Der Composer schließt sich nach erfolgreichem Absenden
      !(await publish.isVisible().catch(() => false)) ||
      (await page
        .getByText(/reel is (being processed|now published|published)|Reel wird (verarbeitet|veröffentlicht)|Reel wurde veröffentlicht/i)
        .first()
        .isVisible()
        .catch(() => false)),
    { timeout: 3 * 60_000 },
  );
  if (!confirmed) throw new UnconfirmedError('Facebook hat die Veröffentlichung nicht bestätigt – bitte im Profil prüfen.');
  return {};
}
