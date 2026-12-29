// Anbindung der Codex-CLI (OpenAI): Konto anzeigen, anmelden und ein Bild per Prompt bearbeiten lassen.
// ReelPost benutzt die vorhandene Codex-Anmeldung des PCs – es werden keine Zugangsdaten gelesen oder gespeichert,
// aus der Anmeldedatei wird nur der Kontoname (E-Mail, Tarif) für die Anzeige entnommen.
import { spawn, spawnSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

export const CODEX_HOME = process.env.CODEX_HOME || path.join(os.homedir(), '.codex');
const GENERATED_DIR = path.join(CODEX_HOME, 'generated_images');
const AUTH_FILE = path.join(CODEX_HOME, 'auth.json');
// `codex login` entfernt die bestehende Anmeldung, sobald es startet. Damit ein Abbruch niemanden abmeldet,
// legt ReelPost sie für die Dauer der Anmeldung daneben und stellt sie wieder her, wenn die neue nicht zustande kommt.
const AUTH_BACKUP = `${AUTH_FILE}.reelpost-sicherung`;
const LOGIN_TIMEOUT = 300_000;
export const MAX_REFS = 4; // so viele Vorlagen (Produktfotos) dürfen einer Bearbeitung mitgegeben werden

function restoreAuth() {
  try {
    if (!fs.existsSync(AUTH_BACKUP)) return;
    if (!fs.existsSync(AUTH_FILE)) fs.copyFileSync(AUTH_BACKUP, AUTH_FILE);
    fs.rmSync(AUTH_BACKUP, { force: true });
  } catch {
    /* beim nächsten Aufruf noch einmal */
  }
}

/** Findet die Codex-CLI. Liefert [Programm, ...feste Argumente] oder null. */
export function findCodex() {
  for (const dir of (process.env.PATH || '').split(path.delimiter).filter(Boolean)) {
    // npm-Installation: codex.cmd startet nur node mit codex.js – das rufen wir direkt auf (kein cmd.exe dazwischen)
    const js = path.join(dir, 'node_modules', '@openai', 'codex', 'bin', 'codex.js');
    if (fs.existsSync(js)) return [process.execPath, js];
    const exe = path.join(dir, process.platform === 'win32' ? 'codex.exe' : 'codex');
    try {
      if (fs.statSync(exe).isFile()) return [exe];
    } catch {
      /* hier nicht */
    }
  }
  return null;
}

function claims(jwt) {
  try {
    return JSON.parse(Buffer.from(String(jwt).split('.')[1], 'base64url').toString('utf8'));
  } catch {
    return {};
  }
}

/** Wer ist bei Codex angemeldet? { installed, loggedIn, mode, email, name, plan } */
export function account() {
  const cli = findCodex();
  const out = { installed: Boolean(cli), loggedIn: false, mode: '', email: '', name: '', plan: '' };
  if (!cli) return out;
  try {
    // Sicherung einer Anmeldung, die nie zu Ende lief (App beendet, Absturz): zurücklegen
    if (Date.now() - fs.statSync(AUTH_BACKUP).mtimeMs > LOGIN_TIMEOUT + 60_000) restoreAuth();
  } catch {
    /* keine Sicherung vorhanden */
  }
  try {
    const auth = JSON.parse(fs.readFileSync(path.join(CODEX_HOME, 'auth.json'), 'utf8'));
    if (auth.tokens?.id_token) {
      const c = claims(auth.tokens.id_token);
      out.loggedIn = true;
      out.mode = 'chatgpt';
      out.email = c.email || '';
      out.name = c.name || '';
      out.plan = c['https://api.openai.com/auth']?.chatgpt_plan_type || '';
    } else if (auth.OPENAI_API_KEY) {
      out.loggedIn = true;
      out.mode = 'apikey';
    }
  } catch {
    /* keine Anmeldedatei – unten fragen wir Codex selbst */
  }
  if (!out.loggedIn) {
    // Anmeldung kann auch im Schlüsselbund des Systems liegen
    const r = spawnSync(cli[0], [...cli.slice(1), 'login', 'status'], { encoding: 'utf8', windowsHide: true, timeout: 15_000 });
    const m = /Logged in using (.+)/i.exec(`${r.stdout || ''}\n${r.stderr || ''}`);
    if (m) {
      out.loggedIn = true;
      out.mode = /chatgpt/i.test(m[1]) ? 'chatgpt' : 'apikey';
    }
  }
  return out;
}

/**
 * Startet die Codex-Anmeldung (öffnet den Browser) und wartet, bis sie fertig ist.
 * Taucht die Datei `cancelFile` auf, wird abgebrochen. Kommt die neue Anmeldung nicht zustande, gilt wieder die alte.
 */
export function login({ cancelFile, timeoutMs = LOGIN_TIMEOUT } = {}) {
  const cli = findCodex();
  if (!cli) throw new Error('Die Codex-CLI ist nicht installiert (npm install -g @openai/codex).');
  restoreAuth(); // Rest eines früheren, abgebrochenen Versuchs
  if (fs.existsSync(AUTH_FILE)) fs.copyFileSync(AUTH_FILE, AUTH_BACKUP);
  return new Promise((resolve, reject) => {
    const child = spawn(cli[0], [...cli.slice(1), 'login'], { stdio: ['ignore', 'pipe', 'pipe'], windowsHide: true });
    let text = '';
    let cancelled = false;
    child.stdout.on('data', (d) => (text += d));
    child.stderr.on('data', (d) => (text += d));
    const timer = setTimeout(() => killTree(child), timeoutMs);
    const watch = setInterval(() => {
      if (!cancelFile || cancelled || !fs.existsSync(cancelFile)) return;
      cancelled = true;
      killTree(child);
    }, 250);
    const finish = () => {
      clearTimeout(timer);
      clearInterval(watch);
      if (cancelFile) fs.rmSync(cancelFile, { force: true });
    };
    child.on('error', (err) => {
      finish();
      restoreAuth();
      reject(err);
    });
    child.on('close', (code) => {
      finish();
      if (code === 0 && !cancelled) {
        fs.rmSync(AUTH_BACKUP, { force: true });
        return resolve();
      }
      restoreAuth();
      reject(new Error(cancelled ? 'Anmeldung abgebrochen.' : `Die Codex-Anmeldung wurde nicht abgeschlossen.${text.trim() ? ` (${text.trim().split('\n').pop().slice(0, 160)})` : ''}`));
    });
  });
}

/** Beendet einen Prozess samt Kindprozessen (codex.js startet das eigentliche Codex-Programm als Kind). */
function killTree(child) {
  if (process.platform === 'win32' && child.pid) spawnSync('taskkill', ['/pid', String(child.pid), '/T', '/F'], { windowsHide: true });
  else child.kill();
}

export function imageSize(file) {
  const r = spawnSync('ffprobe', ['-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=width,height', '-of', 'csv=p=0', file], { encoding: 'utf8', windowsHide: true });
  const m = /(\d+),(\d+)/.exec(r.stdout || '');
  return m ? { width: Number(m[1]), height: Number(m[2]) } : null;
}

function newestImage(dir) {
  try {
    return fs
      .readdirSync(dir)
      .filter((f) => /\.(png|jpe?g|webp)$/i.test(f))
      .map((f) => ({ file: path.join(dir, f), time: fs.statSync(path.join(dir, f)).mtimeMs }))
      .sort((a, b) => b.time - a.time)[0]?.file;
  } catch {
    return undefined;
  }
}

/**
 * Lässt Codex ein Bild nach einer Anweisung bearbeiten und legt das Ergebnis in `out` ab (PNG, gleiche Größe wie das Original).
 * Codex arbeitet in einem leeren Wegwerf-Ordner, nur lesend und ohne gespeicherte Sitzung; was Codex erzeugt hat,
 * wird nach dem Herausziehen dort wieder gelöscht. Taucht die Datei `cancelFile` auf, wird abgebrochen und aufgeräumt.
 * `refs` sind Vorlagen (z. B. Produktfotos), die Codex in das Bild einbauen soll; sie werden nur als Kopie mitgegeben.
 */
export async function editImage({ image, out, prompt, refs = [], cancelFile, log = () => {}, timeoutMs = 360_000 }) {
  const cli = findCodex();
  if (!cli) throw new Error('Die Codex-CLI ist nicht installiert (npm install -g @openai/codex).');
  if (!fs.existsSync(image)) throw new Error(`Bild nicht gefunden: ${image}`);
  if (!String(prompt || '').trim()) throw new Error('Bitte beschreiben, was am Bild geändert werden soll.');
  for (const ref of refs) if (!fs.existsSync(ref)) throw new Error(`Vorlage nicht gefunden: ${ref}`);

  const size = imageSize(image);
  const work = fs.mkdtempSync(path.join(os.tmpdir(), 'reelpost-codex-'));
  const input = path.join(work, `bild${path.extname(image).toLowerCase() || '.png'}`);
  fs.copyFileSync(image, input);
  // Vorlagen: verkleinerte Kopien (Handyfotos sind unnötig groß), in der Reihenfolge der Auswahl
  const refFiles = [];
  for (const ref of refs.slice(0, MAX_REFS)) {
    const n = refFiles.length + 1;
    let file = path.join(work, `vorlage-${n}.jpg`);
    const r = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-i', ref, '-vf', "scale='min(2048,iw)':'min(2048,ih)':force_original_aspect_ratio=decrease", '-frames:v', '1', '-q:v', '2', file], { windowsHide: true });
    if (r.status !== 0 || !fs.existsSync(file)) {
      file = path.join(work, `vorlage-${n}${path.extname(ref).toLowerCase() || '.jpg'}`);
      fs.copyFileSync(ref, file);
    }
    refFiles.push(file);
  }
  const instruction = [
    'Bearbeite das angehängte Bild mit dem Bildgenerierungs-Werkzeug (image generation) und erzeuge genau EIN neues Bild.',
    ...(refFiles.length
      ? [
          `Es sind ${refFiles.length + 1} Bilder angehängt. Das ERSTE Bild ist das Thumbnail, das bearbeitet wird.`,
          `${refFiles.length === 1 ? 'Das zweite Bild ist eine Vorlage' : `Die weiteren ${refFiles.length} Bilder sind Vorlagen`} (zum Beispiel ein Produktfoto): Baue das, was die Vorlage zeigt, so in das Thumbnail ein, wie es die Anweisung beschreibt – originalgetreu in Form, Farben, Etikett und Schrift, passend beleuchtet und freigestellt.`,
          'Das Ergebnis ist das bearbeitete Thumbnail im Format des ERSTEN Bildes, nicht die Vorlage.',
        ]
      : []),
    'Regeln:',
    '- Das Bild ist das Vorschaubild (Thumbnail) eines Hochkant-Videos. Seitenverhältnis und Bildausschnitt bleiben erhalten.',
    '- Alles, was nicht ausdrücklich geändert werden soll, bleibt so, wie es ist (Personen, Gesichter, Produkte, Schrift, Farben).',
    '- Lege keine Dateien an, ändere keine Dateien und führe keine Befehle aus.',
    '- Antworte danach nur mit dem Wort FERTIG. Wenn du die Änderung nicht ausführen kannst, antworte mit einem kurzen Satz, warum.',
    '',
    'Gewünschte Änderung:',
    String(prompt).trim(),
  ].join('\n');

  let threadId = '';
  let lastMessage = '';
  let failure = '';
  let cancelled = false;
  try {
    log('Codex bearbeitet das Bild …');
    const args = [...cli.slice(1), 'exec', '--json', '--ephemeral', '--skip-git-repo-check', '--ignore-user-config', '-s', 'read-only', '-C', work, '-i', input, ...refFiles.flatMap((f) => ['-i', f]), '-'];
    const code = await new Promise((resolve, reject) => {
      const child = spawn(cli[0], args, { stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
      const timer = setTimeout(() => {
        failure = 'Codex hat zu lange gebraucht – bitte noch einmal versuchen.';
        killTree(child);
      }, timeoutMs);
      const watch = setInterval(() => {
        if (!cancelFile || cancelled || !fs.existsSync(cancelFile)) return;
        cancelled = true;
        failure = 'Abgebrochen.';
        killTree(child);
      }, 250);
      let buffer = '';
      let errText = '';
      child.stdout.on('data', (chunk) => {
        buffer += chunk;
        for (let nl; (nl = buffer.indexOf('\n')) >= 0; buffer = buffer.slice(nl + 1)) {
          let ev;
          try {
            ev = JSON.parse(buffer.slice(0, nl));
          } catch {
            continue;
          }
          if (ev.type === 'thread.started' && /^[0-9a-f-]{16,}$/i.test(ev.thread_id || '')) threadId = ev.thread_id;
          if (ev.type === 'item.completed' && ev.item?.type === 'agent_message') lastMessage = ev.item.text || lastMessage;
          if (ev.type === 'error' || ev.type === 'turn.failed') failure = ev.message || ev.error?.message || failure || 'Codex hat einen Fehler gemeldet.';
        }
      });
      child.stderr.on('data', (d) => (errText = (errText + d).slice(-4000)));
      child.on('error', reject);
      child.on('close', (c) => {
        clearTimeout(timer);
        clearInterval(watch);
        if (c !== 0 && !failure) failure = /not logged in|login/i.test(errText) ? 'Codex ist nicht angemeldet.' : 'Codex wurde mit einem Fehler beendet.';
        resolve(c);
      });
      child.stdin.end(instruction, 'utf8');
    });

    const generated = !cancelled && threadId ? newestImage(path.join(GENERATED_DIR, threadId)) : undefined;
    if (!generated) {
      const said = lastMessage && !/^fertig\.?$/i.test(lastMessage.trim()) ? lastMessage.trim().replace(/\s+/g, ' ').slice(0, 300) : '';
      throw new Error(failure || (said ? `Codex hat kein Bild geliefert: ${said}` : code === 0 ? 'Codex hat kein Bild geliefert.' : 'Codex wurde mit einem Fehler beendet.'));
    }

    // Aus Codex herausziehen und auf die Größe des Originals bringen
    fs.mkdirSync(path.dirname(out), { recursive: true });
    let scaled = false;
    if (size) {
      const vf = `scale=${size.width}:${size.height}:force_original_aspect_ratio=increase:flags=lanczos,crop=${size.width}:${size.height}`;
      const r = spawnSync('ffmpeg', ['-y', '-loglevel', 'error', '-i', generated, '-vf', vf, '-frames:v', '1', out], { windowsHide: true });
      scaled = r.status === 0 && fs.existsSync(out);
    }
    if (!scaled) fs.copyFileSync(generated, out);
    return { out, ...(imageSize(out) || {}) };
  } finally {
    fs.rmSync(work, { recursive: true, force: true });
    if (cancelFile) fs.rmSync(cancelFile, { force: true });
    if (threadId) fs.rmSync(path.join(GENERATED_DIR, threadId), { recursive: true, force: true });
  }
}
