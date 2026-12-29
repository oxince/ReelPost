// Instagram Web – „Erstellen“-Dialog. Videos werden dort automatisch als Reel geteilt.
// Texte/aria-labels sind sprachabhängig, deshalb überall Deutsch + Englisch.
import { pickFile } from '../human.js';
import { UnconfirmedError, assertLanded, clickIfVisible, clip, exact, fatal, firstVisible, need, pause, replaceText, sleep, waitFor } from '../util.js';

export const key = 'instagram';
export const name = 'Instagram';
export const loginUrl = 'https://www.instagram.com/accounts/login/';
const HOME_URL = 'https://www.instagram.com/';

// seit Dez. 2026 steht in der Seitenleiste direkt „Beitrag“ statt „Neuer Beitrag“ mit Untermenü
const NEW_POST = 'svg[aria-label="New post"], svg[aria-label="Neuer Beitrag"], a[role="link"] svg[aria-label="Beitrag"], a[role="link"] svg[aria-label="Post"]';
const clickable = 'xpath=ancestor::*[self::a or self::button or @role="link" or @role="button"][1]';

async function landed(page) {
  await page.goto(HOME_URL, { waitUntil: 'domcontentloaded' });
  return waitFor(
    async () => {
      if (/accounts\/login|\/challenge\//.test(page.url())) return 'login';
      if ((await page.locator('input[name="username"]').count()) > 0) return 'login';
      if ((await page.locator(NEW_POST).count()) > 0) return 'home';
      return null;
    },
    { timeout: 45_000 },
  );
}

export async function isLoggedIn(page) {
  return (await landed(page)) === 'home';
}

async function dismissPopups(page) {
  await clickIfVisible(
    [page.getByRole('button', { name: exact('Not now', 'Jetzt nicht', 'Decline optional cookies', 'Optionale Cookies ablehnen') })],
    1200,
  );
}

export async function upload(page, post, { dryRun, log }) {
  assertLanded(await landed(page), 'home', name);
  await pause(1000, 1800);
  await dismissPopups(page);

  log('„Erstellen“ öffnen …');
  const create = await need(
    [page.locator(NEW_POST).locator(clickable), page.getByRole('link', { name: exact('Create', 'Erstellen', 'New post', 'Neuer Beitrag') })],
    'Instagram-Button „Erstellen“',
  );
  await create.click();
  await pause(900, 1500);

  const fileInputSel = 'div[role="dialog"] input[type="file"], form[enctype="multipart/form-data"] input[type="file"]';
  if ((await page.locator(fileInputSel).count()) === 0) {
    // Untermenü „Beitrag“
    await clickIfVisible(
      [
        page.locator('svg[aria-label="Post"], svg[aria-label="Beitrag"]').locator(clickable),
        page.getByRole('link', { name: exact('Post', 'Beitrag') }),
        page.getByText(exact('Post', 'Beitrag')),
      ],
      4000,
    );
    await pause(900, 1500);
  }

  log('Datei auswählen …');
  const fileInput = page.locator(fileInputSel).first();
  await fileInput.waitFor({ state: 'attached', timeout: 20_000 });
  const fromComputer = page.locator('div[role="dialog"]').getByRole('button', { name: exact('Select from computer', 'Vom Computer auswählen', 'Von Computer auswählen', 'Auf dem Computer auswählen') });
  await pickFile(page, fileInput, post.file, [fromComputer]);
  await pause(2500, 3500);

  const dialog = page.locator('div[role="dialog"]').last();

  // Hinweis „Videobeiträge werden jetzt als Reels geteilt“
  await clickIfVisible([page.getByRole('button', { name: exact('OK') })], 4000);

  log('Format auf 9:16 stellen …');
  const crop = await firstVisible(
    [page.locator('svg[aria-label="Select crop"], svg[aria-label="Zuschnitt auswählen"], svg[aria-label="Zuschneiden auswählen"]').locator(clickable)],
    15_000,
  );
  if (crop) {
    await crop.click();
    await pause(500, 900);
    const picked = await clickIfVisible(
      [page.getByText('9:16', { exact: true }), page.getByText(exact('Original'))],
      4000,
    );
    if (!picked) log('  Hinweis: 9:16-Option nicht gefunden – Instagram schneidet evtl. quadratisch zu.');
    await pause(500, 900);
  } else {
    log('  Hinweis: Zuschnitt-Button nicht gefunden – bitte Format im Ergebnis prüfen.');
  }

  const captionBox = () =>
    firstVisible(
      [
        page.locator('div[role="dialog"] div[contenteditable="true"][role="textbox"]'),
        page.locator('div[role="dialog"] div[contenteditable="true"]'),
      ],
      1500,
    );

  log('Weiter bis zur Bildunterschrift …');
  let box = null;
  for (let i = 0; i < 5 && !(box = await captionBox()); i++) {
    const next = await firstVisible(
      [
        page.locator('div[role="dialog"]').getByRole('button', { name: exact('Next', 'Weiter') }),
        page.locator('div[role="dialog"] div[role="button"]').filter({ hasText: exact('Next', 'Weiter') }),
      ],
      20_000,
    );
    if (!next) break;
    await next.click();
    await pause(1800, 2600);
    // Nach dem ersten „Weiter“ folgt der Bearbeiten-Schritt mit dem Titelbild
    if (i === 0 && post.thumbnail) {
      const coverInput = page.locator('div[role="dialog"] input[type="file"][accept*="image"]').first();
      if ((await coverInput.count()) > 0) {
        log('Titelbild hochladen …');
        await pickFile(page, coverInput, post.thumbnail, [fromComputer]);
        await pause(2000, 3000);
      } else {
        log('  Hinweis: Titelbild-Auswahl nicht gefunden – Instagram nimmt ein Standbild aus dem Video.');
      }
    }
  }
  if (!box) throw new Error('Element nicht gefunden: Instagram-Feld für die Bildunterschrift.');

  log('Bildunterschrift eintragen …');
  await replaceText(page, box, clip(post.caption, 2200));
  // Endet der Text auf einem Hashtag, bleibt die Vorschlagsliste offen – ein Leerzeichen schließt sie.
  if (/[#@]\S+$/.test(post.caption)) await page.keyboard.type(' ');
  await pause(800, 1200);

  const share = await need(
    [
      page.locator('div[role="dialog"]').getByRole('button', { name: exact('Share', 'Teilen') }),
      page.locator('div[role="dialog"] div[role="button"]').filter({ hasText: exact('Share', 'Teilen') }),
    ],
    'Instagram-Button „Teilen“',
  );

  if (dryRun) {
    log('Probelauf: „Teilen“ wird nicht geklickt.');
    return {};
  }

  log('Teilen … (Instagram verarbeitet das Video, das kann ein paar Minuten dauern)');
  await share.click();

  const confirmed = await waitFor(
    async () => {
      if (
        await page
          .getByText(/has been shared|wurde geteilt|Reel shared|Reel geteilt|Beitrag geteilt/i)
          .first()
          .isVisible()
          .catch(() => false)
      )
        return true;
      const failed = await page
        .getByText(/couldn.t be shared|could not be shared|konnte nicht geteilt werden|Something went wrong|Etwas ist schiefgelaufen/i)
        .first()
        .isVisible()
        .catch(() => false);
      if (failed) throw fatal('Instagram meldet einen Fehler beim Teilen.');
      return null;
    },
    { timeout: 10 * 60_000, interval: 1500 },
  );
  if (!confirmed) {
    // Kein eindeutiger Text, aber der Dialog ist zu → sehr wahrscheinlich geteilt.
    if (!(await dialog.isVisible().catch(() => false))) return { note: 'Dialog geschlossen, Bestätigungstext nicht gesehen.' };
    throw new UnconfirmedError('Instagram hat das Teilen nicht bestätigt – bitte im Profil prüfen.');
  }
  await sleep(1000);
  return {};
}
