// YouTube Studio – Upload-Dialog. Selektoren sind IDs/Attribute und damit sprachunabhängig.
// Ein Hochkant-Video bis 3 Minuten wird von YouTube automatisch als Short eingestuft.
import { pickFile } from '../human.js';
import { UnconfirmedError, assertLanded, clip, fatal, firstVisible, need, pause, replaceText, sleep, waitFor } from '../util.js';

export const key = 'youtube';
export const name = 'YouTube';
export const loginUrl = 'https://studio.youtube.com/';
const UPLOAD_URL = 'https://www.youtube.com/upload';

async function landed(page) {
  await page.goto(UPLOAD_URL, { waitUntil: 'domcontentloaded' });
  const where = await waitFor(
    async () => {
      const host = new URL(page.url()).hostname;
      if (host === 'accounts.google.com') return 'login';
      if (host === 'studio.youtube.com') return 'studio';
      return null;
    },
    { timeout: 30_000 },
  );
  return where;
}

export async function isLoggedIn(page) {
  return (await landed(page)) === 'studio';
}

export async function upload(page, post, { dryRun, log }) {
  assertLanded(await landed(page), 'studio', name);

  log('Datei auswählen …');
  const fileInput = page.locator('ytcp-uploads-file-picker input[type="file"], input[type="file"][name="Filedata"]').first();
  await fileInput.waitFor({ state: 'attached', timeout: 30_000 });
  await pickFile(page, fileInput, post.file, [page.locator('ytcp-uploads-file-picker #select-files-button')]);

  const dialog = page.locator('ytcp-uploads-dialog');
  const titleBox = await need(
    [dialog.locator('#title-textarea #textbox'), dialog.locator('ytcp-video-title #textbox')],
    'YouTube-Titelfeld',
    60_000,
  );
  await pause();

  log('Titel und Beschreibung eintragen …');
  const descBox = await need(
    [dialog.locator('#description-textarea #textbox'), dialog.locator('ytcp-video-description #textbox')],
    'YouTube-Beschreibungsfeld',
  );
  const title = clip(post.title.replace(/[<>]/g, ''), 100);
  // Kontrolle: steht wirklich drin, was drinstehen soll? YouTube setzt die Felder manchmal zurück,
  // während der Upload anläuft (Entwurf wird angelegt) – dann noch einmal eintragen.
  const squash = (t) => String(t).replace(/\s+/g, ' ').trim();
  const fields = [
    [descBox, post.caption, 'YouTube-Beschreibung wurde nicht korrekt übernommen.'],
    [titleBox, title, 'YouTube-Titel wurde nicht korrekt übernommen.'],
  ];
  for (let round = 1; ; round++) {
    for (const [box, text] of fields) {
      if (squash(await box.innerText()) === squash(text)) continue;
      if (round > 1) log(`  Feld wurde geleert – trage es erneut ein (Versuch ${round}) …`);
      await replaceText(page, box, text);
      await pause();
    }
    await sleep(1500);
    const wrong = [];
    for (const [box, text, msg] of fields) if (squash(await box.innerText()) !== squash(text)) wrong.push(msg);
    if (!wrong.length) break;
    if (round >= 3) throw new Error(wrong[0]);
  }

  if (post.thumbnail) {
    log('Thumbnail hochladen …');
    const thumbInput = dialog.locator('ytcp-thumbnail-uploader input[type="file"], input#file-loader').first();
    if ((await thumbInput.count()) === 0) {
      log('  Hinweis: YouTube bietet für diesen Kanal kein eigenes Thumbnail an (Kanal evtl. nicht verifiziert).');
    } else {
      await thumbInput.setInputFiles(post.thumbnail);
      const shown = await waitFor(
        async () => {
          const err = dialog.locator('ytcp-video-thumbnail-editor .error, ytcp-thumbnail-uploader .error, ytcp-form-input-container[invalid] .error').filter({ visible: true }).first();
          if ((await err.count()) > 0) throw fatal(`YouTube lehnt das Thumbnail ab: ${(await err.innerText()).trim()}`);
          return (await dialog.locator('ytcp-video-custom-still-editor img, ytcp-thumbnail-uploader img').filter({ visible: true }).count()) > 0;
        },
        { timeout: 30_000 },
      );
      if (!shown) log('  Hinweis: Thumbnail-Vorschau nicht gesehen – bitte im Ergebnis prüfen.');
      await pause();
    }
  }

  // Pflichtangabe „Nicht speziell für Kinder“
  const notForKids = dialog.locator('tp-yt-paper-radio-button[name="VIDEO_MADE_FOR_KIDS_NOT_MFK"]').first();
  if ((await notForKids.count()) > 0) {
    await notForKids.scrollIntoViewIfNeeded().catch(() => {});
    if ((await notForKids.getAttribute('aria-checked')) !== 'true') await notForKids.click();
    await pause();
    if ((await notForKids.getAttribute('aria-checked')) !== 'true') throw new Error('YouTube: „Nicht für Kinder“ ließ sich nicht auswählen.');
    log('Zielgruppe: nicht speziell für Kinder.');
  } else {
    log('Hinweis: Zielgruppen-Auswahl nicht gefunden (evtl. Kanal-Standard gesetzt).');
  }

  log('Zu „Sichtbarkeit“ wechseln …');
  const visibility = (post.visibility || 'public').toUpperCase();
  const radio = dialog.locator(`tp-yt-paper-radio-button[name="${visibility}"]`).first();
  for (let i = 0; i < 6 && !(await radio.isVisible().catch(() => false)); i++) {
    const next = dialog.locator('#next-button').first();
    if (await next.isVisible().catch(() => false)) await next.click().catch(() => {});
    await sleep(1200);
  }
  if (!(await radio.isVisible().catch(() => false))) {
    // Fallback: direkt auf den letzten Schritt in der Leiste springen
    await dialog.locator('#step-badge-3').click().catch(() => {});
  }
  await (await need([radio], `Sichtbarkeit „${visibility}“`)).click();
  await pause();

  log('Warte, bis der Upload abgeschlossen ist …');
  const progress = dialog.locator('ytcp-video-upload-progress').first();
  const label = dialog.locator('ytcp-video-upload-progress .progress-label').first();
  let lastLabel = '';
  const uploaded = await waitFor(
    async () => {
      // Nur sichtbare Meldungen zählen – im DOM liegt immer eine versteckte Standard-Fehlermeldung.
      const errorEl = dialog.locator('.error-short:visible, .error-area:visible').first();
      const errorText = (await errorEl.count()) ? await errorEl.innerText().catch(() => '') : '';
      if (errorText.trim()) throw fatal(`YouTube meldet: ${errorText.trim()}`);
      const text = ((await label.innerText().catch(() => '')) || '').trim();
      if (text && text !== lastLabel) {
        lastLabel = text;
        log(`  ${text}`);
      }
      const uploading =
        (await progress.getAttribute('uploading').catch(() => null)) !== null ||
        /(upload|hochgeladen|hochladen).*\d+\s?%|\d+\s?%.*(upload|hochgeladen)/i.test(text);
      return !uploading && text ? true : null;
    },
    { timeout: 30 * 60_000, interval: 1500 },
  );
  if (!uploaded) throw new Error('Upload wurde nicht innerhalb von 30 Minuten fertig.');

  const link = await dialog
    .locator('a#video-link, a.ytcp-video-info, .video-url-fadeable a')
    .first()
    .getAttribute('href')
    .catch(() => null);

  const done = await need([dialog.locator('#done-button')], 'YouTube-Button „Veröffentlichen“');
  await waitFor(async () => (await done.getAttribute('aria-disabled')) !== 'true', { timeout: 60_000 });

  if (dryRun) {
    log('Probelauf: Dialog bleibt unveröffentlicht (YouTube legt den Upload als Entwurf ab).');
    return { url: link, note: 'Als Entwurf in YouTube Studio gespeichert – dort löschen oder veröffentlichen.' };
  }

  log('Veröffentlichen …');
  await done.click();

  // „Wir prüfen dein Video noch“ → trotzdem veröffentlichen
  const anyway = await firstVisible([page.locator('ytcp-prechecks-warning-dialog #secondary-action-button')], 4000);
  if (anyway) await anyway.click().catch(() => {});

  const confirmed = await waitFor(
    async () =>
      (await page.locator('ytcp-video-share-dialog').first().isVisible().catch(() => false)) ||
      (await page.locator('ytcp-uploads-still-processing-dialog').first().isVisible().catch(() => false)) ||
      !(await dialog.first().isVisible().catch(() => false)),
    { timeout: 90_000 },
  );
  if (!confirmed) throw new UnconfirmedError('YouTube hat die Veröffentlichung nicht bestätigt – bitte in Studio prüfen.');
  return { url: link };
}
