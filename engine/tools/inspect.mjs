// Fehlersuche: listet die sichtbaren Bedienelemente eines offenen Tabs im ReelPost-Chrome auf.
//   reel post video.mp4 -c "Test" -p ig --dry-run --keep-open     (Tab bleibt offen)
//   node tools/inspect.mjs instagram                              (Elemente anzeigen)
import { chromium } from 'playwright-core';
import { dumpControls } from './dump.mjs';

const needle = process.argv[2] || '';
const port = process.env.REELPOST_PORT || 9333;
const browser = await chromium.connectOverCDP(`http://127.0.0.1:${port}`, { isLocal: true });
const pages = browser.contexts()[0].pages();
pages.forEach((p, i) => console.log(`[${i}] ${p.url()}`));
const page = pages.filter((p) => p.url().includes(needle)).at(-1);
if (page) console.log(`\n== ${page.url()}\n\n${await dumpControls(page)}`);
else console.log(`Kein Tab passt auf "${needle}".`);
await browser.close();
