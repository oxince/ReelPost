// Geplante Posts: Jeder Auftrag liegt mit einer eigenen Kopie von Video und Thumbnail in
// %LOCALAPPDATA%\ReelPost\geplant\<id>\ und bekommt eine Aufgabe in der Windows-Aufgabenplanung
// (Ordner „ReelPost“). Die Aufgabe startet zur geplanten Zeit „schedule-run --id <id>“ – auch wenn
// ReelPost selbst nicht offen ist, und sie weckt den PC aus dem Energiesparmodus.
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { DATA_DIR, ROOT } from './browser.js';

export const QUEUE_DIR = path.join(DATA_DIR, 'geplant');
// War der PC zur geplanten Zeit aus, holt Windows die Aufgabe beim nächsten Start nach. Später als
// das wird nicht mehr gepostet – der Post steht dann als „verpasst“ in der Liste.
export const LATE_LIMIT_MS = 2 * 3600_000;
export const MAX_AHEAD_MS = 60 * 24 * 3600_000;

export const validId = (id) => /^[a-z0-9]{4,20}$/.test(String(id || ''));
export const dirOf = (id) => path.join(QUEUE_DIR, id);
export const taskName = (id) => `ReelPost\\Post-${id}`;
const jobFile = (id) => path.join(dirOf(id), 'job.json');

export function readItem(id) {
  if (!validId(id)) return null;
  try {
    return JSON.parse(fs.readFileSync(jobFile(id), 'utf8'));
  } catch {
    return null;
  }
}

export function writeItem(id, data) {
  replaceFile(jobFile(id), JSON.stringify(data, null, 2));
}

/** Schreibt über eine Zwischendatei, damit die App nie eine halbe Datei liest. */
export function replaceFile(file, text) {
  const tmp = `${file}.${process.pid}.tmp`;
  fs.writeFileSync(tmp, text);
  for (let i = 0; ; i++) {
    try {
      fs.renameSync(tmp, file);
      return;
    } catch (err) {
      // Liest die App die Datei gerade, verweigert Windows das Ersetzen kurz
      if (i >= 40) throw err;
      Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, 50);
    }
  }
}

export function updateItem(id, patch) {
  const item = readItem(id);
  if (!item) return null;
  const next = { ...item, ...patch };
  writeItem(id, next);
  return next;
}

export function listItems() {
  let names = [];
  try {
    names = fs.readdirSync(QUEUE_DIR);
  } catch {
    return [];
  }
  return names
    .filter(validId)
    .map(readItem)
    .filter(Boolean)
    .sort((a, b) => Date.parse(a.at) - Date.parse(b.at));
}

/** Legt eine Datei im Auftragsordner ab: Video als harter Link (kostet keinen Platz), sonst als Kopie. */
export function storeFile(src, dir, base, { link = false } = {}) {
  const dest = path.join(dir, base + path.extname(src).toLowerCase());
  if (link) {
    try {
      fs.linkSync(src, dest);
      return dest;
    } catch {
      /* anderes Laufwerk o. Ä. – dann kopieren */
    }
  }
  fs.copyFileSync(src, dest);
  return dest;
}

const xmlEscape = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
const pad = (n) => String(n).padStart(2, '0');
/** Ortszeit ohne Zone – so erwartet die Aufgabenplanung den Startzeitpunkt. */
function localIso(d) {
  return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())}T${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

function schtasks(args) {
  return execFileSync('schtasks.exe', args, { windowsHide: true, stdio: ['ignore', 'pipe', 'pipe'], encoding: 'utf8' });
}

/** Meldung von schtasks lesbar machen (die Konsole liefert sie oft in der OEM-Codepage). */
function taskError(err) {
  const text = String(err.stderr || err.message || err).replace(/\s+/g, ' ').trim();
  return text.replace(/^(FEHLER|ERROR):\s*/i, '');
}

export function registerTask(id, at) {
  const cli = path.join(ROOT, 'src', 'cli.js');
  const conhost = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'conhost.exe');
  // conhost --headless: Node läuft ohne aufblitzendes Konsolenfenster
  const args = `--headless "${process.execPath}" "${cli}" schedule-run --id ${id}`;
  const xml = `<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.4" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo>
    <Description>ReelPost: geplanter Post (${xmlEscape(id)}). Wird von ReelPost angelegt und nach dem Posten wieder entfernt.</Description>
  </RegistrationInfo>
  <Triggers>
    <TimeTrigger>
      <StartBoundary>${localIso(at)}</StartBoundary>
      <Enabled>true</Enabled>
    </TimeTrigger>
  </Triggers>
  <Principals>
    <Principal id="Author">
      <LogonType>InteractiveToken</LogonType>
      <RunLevel>LeastPrivilege</RunLevel>
    </Principal>
  </Principals>
  <Settings>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <StartWhenAvailable>true</StartWhenAvailable>
    <WakeToRun>true</WakeToRun>
    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>
    <IdleSettings>
      <StopOnIdleEnd>false</StopOnIdleEnd>
      <RestartOnIdle>false</RestartOnIdle>
    </IdleSettings>
    <ExecutionTimeLimit>PT3H</ExecutionTimeLimit>
    <Enabled>true</Enabled>
  </Settings>
  <Actions Context="Author">
    <Exec>
      <Command>${xmlEscape(conhost)}</Command>
      <Arguments>${xmlEscape(args)}</Arguments>
      <WorkingDirectory>${xmlEscape(ROOT)}</WorkingDirectory>
    </Exec>
  </Actions>
</Task>
`;
  const file = path.join(dirOf(id), 'aufgabe.xml');
  fs.writeFileSync(file, Buffer.concat([Buffer.from([0xff, 0xfe]), Buffer.from(xml, 'utf16le')]));
  try {
    schtasks(['/Create', '/TN', taskName(id), '/XML', file, '/F']);
  } catch (err) {
    throw new Error(`Die Windows-Aufgabenplanung hat den Termin nicht angenommen: ${taskError(err)}`);
  } finally {
    fs.rmSync(file, { force: true });
  }
}

export function deleteTask(id) {
  try {
    schtasks(['/Delete', '/TN', taskName(id), '/F']);
  } catch {
    /* gibt es schon nicht mehr */
  }
}

export function taskExists(id) {
  try {
    schtasks(['/Query', '/TN', taskName(id)]);
    return true;
  } catch {
    return false;
  }
}

export function removeItem(id) {
  deleteTask(id);
  fs.rmSync(dirOf(id), { recursive: true, force: true });
}

export function pidAlive(pid) {
  if (!pid) return false;
  try {
    process.kill(pid, 0);
    return true;
  } catch (err) {
    return err.code === 'EPERM';
  }
}
