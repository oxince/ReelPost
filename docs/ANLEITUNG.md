# ReelPost – Anleitung

Zurück zur [Übersicht](../README.de.md) · [English](MANUAL.md)

## Bedienung

1. **Konten → Anmelden**: Chrome öffnet sich mit einem eigenen Profil. In allen vier Tabs anmelden, Fenster schließen. Das ist nur einmal nötig (bzw. wenn eine Plattform dich abmeldet). Danach steht auf der Seite **Konten** zu jeder Plattform das Profil, auf dem gepostet wird – Profilbild, Name und @-Name.
2. **Neuer Post**: Video hineinziehen oder auswählen, optional ein Thumbnail erstellen (siehe unten), Beschreibung eingeben, Plattformen wählen, **Veröffentlichen**.
3. **TikTok Shop** (erscheint nur, wenn das angemeldete TikTok-Konto einen Shop hat): Feld anklicken, in der Liste nach Name, Preis oder Produktnummer suchen und die Produkte anhaken, die im Video verknüpft werden sollen. Unter jedem gewählten Produkt steht der „Name im Video“ (höchstens 30 Zeichen) – er ist vorausgefüllt und lässt sich ändern.
4. Während des Uploads öffnet sich Chrome und arbeitet die Plattformen nacheinander ab – das Fenster bitte nicht bedienen.

### Video ansehen

Die Vorschau links in **Neuer Post** ist ein Player:

- **Klick aufs Bild** oder der Knopf unten links spielt ab und hält an; am Ende wird daraus „Noch einmal abspielen“.
- **Zeitbalken:** klicken oder ziehen springt an die Stelle; beim Darüberfahren steht die Zeit dabei. Daneben läuft die Uhr („0:05 / 0:14“).
- **Ton:** Lautsprecher-Knopf schaltet stumm, der Regler daneben stellt die Lautstärke ein (bei sehr schmalem Fenster bleibt nur der Knopf). Beides bleibt gespeichert.
- **Tasten** (solange man nicht gerade in einem Textfeld schreibt): `Leertaste` abspielen/anhalten, `←` / `→` zwei Sekunden zurück/vor, `M` Ton aus/an.
- Oben rechts auf dem Bild: **Anderes Video wählen** und **Video entfernen**.

Abgespielt wird über ffmpeg, also auch iPhone-Videos (HEVC/.MOV). Solange nichts läuft, arbeitet im Hintergrund nichts; beim Öffnen des Thumbnail-Studios, beim Veröffentlichen und beim Wechsel auf eine andere Seite hält der Player an.

### Thumbnail erstellen

Ein Klick auf das Feld **Thumbnail** öffnet das Thumbnail-Studio:

- **Standbild aus dem Video:** im Filmstreifen klicken oder ziehen; die Pfeile (auch Pfeiltasten) gehen bildweise weiter, mit Umschalt sekundenweise. Alternativ **Eigenes Bild laden** (JPG/PNG).
- **Mit KI bearbeiten:** in das Textfeld schreiben, was sich ändern soll („Hintergrund dunkler, oben groß der Schriftzug NEU IM SHOP“), dann **Bearbeiten**. Das dauert meist 30 bis 60 Sekunden. Jedes Ergebnis erscheint unter **Versionen**; eine Änderung wirkt immer auf das gerade angezeigte Bild, man kann also Schritt für Schritt weiterarbeiten oder zum Ausgangsbild zurückgehen.
- **Foto hinzufügen** (links neben „Bearbeiten“): gibt der KI bis zu vier Fotos als Vorlage mit, zum Beispiel ein Produktfoto, das sie ins Thumbnail einbauen soll. Im Text dazu schreiben, wohin es soll („Setze das Produkt unten rechts groß ins Bild“). Fotos lassen sich auch einfach ins geöffnete Studio ziehen; ein Klick auf eine Vorlage entfernt sie wieder. Die Original-Fotos bleiben unangetastet, wo sie sind; für die Bearbeitung entsteht nur eine verkleinerte Arbeitskopie, die danach wieder gelöscht wird.
- **Übernehmen** macht das angezeigte Bild zum Thumbnail (JPG, höchstens 1080×1920).

Die KI-Bearbeitung läuft standardmäßig über **ChatGPT**, genauer über die **Codex-CLI** von OpenAI (`npm install -g @openai/codex`) mit der Anmeldung, die auf diesem PC schon besteht. Unter **Konten → KI-Bildbearbeitung** steht, welches Konto verbunden ist; dort lässt es sich auch verbinden oder wechseln (der Browser öffnet sich für die Anmeldung). Bild, Vorlagen-Fotos und Anweisung gehen für die Bearbeitung an OpenAI und zählen auf das Kontingent dieses ChatGPT-Kontos.

**Adobe Firefly (optional):** Wer ein Adobe-Abo hat, kann unter **Konten → KI-Bildbearbeitung → Adobe Firefly → Verbinden** zusätzlich Firefly anbinden. Es öffnet sich Chrome mit firefly.adobe.com; dort einmal mit der Adobe-ID anmelden und das Fenster schließen – ein API-Schlüssel ist nicht nötig. Danach erscheint im Thumbnail-Studio rechts neben „Mit KI bearbeiten“ ein Umschalter **ChatGPT / Firefly**. Mit Firefly bedient ReelPost die Firefly-Webseite unsichtbar im Hintergrund: Bild und Vorlagen hochladen, Anweisung eintragen, Seitenverhältnis wählen, generieren, Ergebnis herunterladen. Jede Bearbeitung verbraucht dort generative Credits deines Abos; Bild, Fotos und Anweisung gehen dafür an Adobe.

Standbilder und KI-Versionen sind Arbeitsdateien (`%LOCALAPPDATA%\ReelPost\thumbs`). Sie werden gelöscht, sobald das Reel auf allen gewählten Plattformen veröffentlicht ist, außerdem bei „Neuer Post“ und beim Beenden der App. Schlägt eine Plattform fehl, bleiben sie für den nächsten Versuch liegen. Was Codex erzeugt, zieht ReelPost sofort heraus und löscht es dort wieder; eine Codex-Sitzung wird nicht gespeichert.

### Emojis

Titel und Beschreibung zeigen Emojis farbig an – auch zusammengesetzte wie Hauttöne, Flaggen oder Familien. Der Smiley-Knopf am Titel und in der Beschreibung öffnet die Emoji-Auswahl:

- **Suchen** auf Deutsch („daumen“, „herz“, „feuer“); `Enter` fügt den ersten Treffer ein, `Esc` schließt die Auswahl.
- Die Symbole oben springen zu den Gruppen, ganz links stehen die **zuletzt benutzten**.
- Die Punkte unten rechts stellen den **Hautton** ein; er bleibt gespeichert.
- Das Emoji landet dort, wo der Cursor im Feld steht; danach kann man direkt weiterschreiben.

Emojis lassen sich auch einfügen (`Strg` + `V`) oder über die Windows-Auswahl (`Win` + `.`) eingeben. An die Plattformen gehen ganz normale Emoji-Zeichen; wie sie dort aussehen, bestimmt das Gerät des Zuschauers (auf dem iPhone Apple, auf Android Google). Der Zähler der Beschreibung zählt so, wie die Plattformen zählen – ein Emoji kann also mehr als ein Zeichen kosten.

**Probelauf** (Schalter unten in der Leiste neben dem Start-Knopf) füllt alles aus, klickt aber nicht auf Veröffentlichen. Bei YouTube bleibt dabei ein privater Entwurf in YouTube Studio liegen.

**Größe der Oberfläche:** `Strg` + `+` vergrößert, `Strg` + `-` verkleinert, `Strg` + `0` setzt auf den Standard (125 %) zurück. Die Einstellung bleibt gespeichert.

**Fenstergröße:** Das Formular „Neuer Post“ passt sich dem Fenster an – Vorschau und Beschreibungsfeld wachsen und schrumpfen mit, die Leiste unten verdeckt nichts. Die App merkt sich die zuletzt benutzte Fenstergröße.

### Klicks im Verlauf

Der **Verlauf** (und „Letzte Posts“ in der Übersicht) zeigt zu jedem veröffentlichten Video die Klicks: links die Summe, daneben unter jedem Plattform-Logo die Zahl dieser Plattform. Ein Klick auf ein Logo öffnet den Post im Browser.

Unter jeder Zahl steht, **wie viel seit dem letzten Aktualisieren dazugekommen ist** – grün „+38“, grau „±0“, wenn sich nichts getan hat. Unter der Summe steht der Zuwachs des ganzen Videos, rechts über der Liste der Zuwachs aller Videos zusammen („+6.830 Klicks seit 16:31“). Beim allerersten Abruf eines Posts gibt es noch keinen Vergleichswert, dann fehlt die Zeile. Der Zuwachs bezieht sich immer auf den Abruf davor, egal ob der von Hand oder automatisch kam.

- Die Zahlen holt ReelPost unsichtbar im Hintergrund mit deiner Anmeldung – beim Öffnen von Übersicht oder Verlauf, wenn der Stand älter als eine Viertelstunde ist, nach jedem Veröffentlichen und über **Klicks aktualisieren**. Das dauert etwa zehn Sekunden; rechts über der Liste steht, von wann der Stand ist. Gespeichert wird er in `%LOCALAPPDATA%\ReelPost\stats.json`.
- Gelesen wird dort, wo du selbst nachsehen würdest: die Seite des Shorts bei YouTube, die Videoliste in TikTok Studio, der Reels-Tab deines Profils bei Instagram und Facebook. Es wird nichts verändert.
- Welcher Post zu welchem Eintrag gehört, erkennt ReelPost am Zeitpunkt (und, wo vorhanden, am Text). Das klappt für alles, was über ReelPost veröffentlicht wurde; Videos, die du von Hand hochlädst, stehen nicht im Verlauf.
- **Facebook** nennt ab 1.000 nur gerundete Zahlen („5,9 Tsd.“); die Summe trägt dann ein „ca.“. **YouTube** zählt öffentlich mit Verzögerung – direkt nach dem Hochladen steht dort oft noch 0.
- Ein Strich statt einer Zahl heißt: Der Post wurde (noch) nicht gefunden, zum Beispiel weil er gelöscht wurde oder die Plattform gerade nicht abrufbar war. Dann steht der Grund rechts über der Liste.

### Posts planen

Statt **Veröffentlichen** auf **Planen** klicken, Tag (Pfeile, bis 60 Tage im Voraus) und Uhrzeit wählen (eintippen, z. B. `18:30`, oder einen der Vorschläge) und **Planen** drücken. Der Entwurf ist danach leer, der Post steht auf der **Übersicht** unter „Geplant“.

- Zur geplanten Zeit postet ReelPost von selbst – **auch wenn die App geschlossen ist**. Dafür legt ReelPost eine Aufgabe in der Windows-Aufgabenplanung an (Ordner „ReelPost“), die nach dem Posten wieder verschwindet. Es öffnet sich wie sonst ein Chrome-Fenster; bitte nicht bedienen, solange es arbeitet.
- Der PC muss zur geplanten Zeit **eingeschaltet oder im Energiesparmodus** sein (er wird dann geweckt), und du musst bei Windows **angemeldet** sein (gesperrter Bildschirm ist in Ordnung). War er aus, holt ReelPost den Post beim nächsten Start nach – höchstens 2 Stunden zu spät, danach steht er als „Verpasst“ in der Liste.
- Video und Thumbnail werden beim Planen mitgenommen (`%LOCALAPPDATA%\ReelPost\geplant`). Du kannst das Originalvideo also verschieben oder löschen.
- In der Liste: **Jetzt posten** startet sofort, **Löschen** sagt den Termin ab. Hat es auf einer Plattform nicht geklappt, bleibt der Post als „Fehlgeschlagen“ stehen; **Erneut versuchen** postet dann nur noch dort, wo es fehlte.
- Läuft zur geplanten Zeit gerade ein anderer Upload, wartet der geplante Post, bis er fertig ist (bis zu einer Stunde). Mit eingeschaltetem **Probelauf** wird auch der Probelauf nur geplant.
- Geplante Posts stehen danach im Verlauf mit der Marke „GEPLANT“.

### Ergebnis lesen

| Anzeige | Bedeutung |
| --- | --- |
| Veröffentlicht | Die Plattform hat den Post bestätigt |
| Unbestätigt | Der Klick ging raus, aber die Bestätigung fehlte – **erst im Profil nachsehen**, nicht blind wiederholen (sonst Doppelpost) |
| Nicht angemeldet | Sitzung abgelaufen → Konten → Anmelden |
| Fehlgeschlagen | Details im Protokoll; Screenshot liegt unter `%LOCALAPPDATA%\ReelPost\debug` |

## Gut zu wissen

- Facebook postet als das Profil bzw. die Seite, die beim Anmelden zuletzt aktiv war.
- TikTok-Hashtags werden aus der Vorschlagsliste gewählt; unbekannte Tags bleiben normaler Text.
- Die Profile auf der Seite **Konten** liest ReelPost bei „Status prüfen“ und nach dem Anmelden aus. Die Profilbilder liegen in `%LOCALAPPDATA%\ReelPost\avatars`. Wechselst du auf einer Plattform das Konto, einmal **Status prüfen** klicken.
- Die Firefly-Anbindung bedient Adobes Webseite; es gibt dafür keine offizielle Schnittstelle. Ändert Adobe die Seite, bricht die Bearbeitung mit Fehlermeldung ab (Bildschirmfoto unter `%LOCALAPPDATA%\ReelPost\debug\firefly-…`). ChatGPT bleibt davon unberührt.
- „Konto wechseln“ bei ChatGPT/Codex startet eine neue Anmeldung; Codex entfernt dabei sofort die bisherige. ReelPost sichert sie für diese Zeit und stellt sie wieder her, wenn die neue Anmeldung abgebrochen wird oder scheitert. Die Codex-Anmeldung gilt für den ganzen PC, also auch für Codex selbst.
- Die Produktliste holt ReelPost beim Start und beim Öffnen der Auswahl unsichtbar im Hintergrund direkt aus dem TikTok Shop (Chrome ohne Fenster, mit deiner Anmeldung); „Aktualisieren“ in der Auswahl lädt sie sofort neu. Sie liegt in `%LOCALAPPDATA%\ReelPost\tiktok-products.json`. Beim Upload sucht ReelPost jedes Produkt über seine Produktnummer in TikToks Dialog „Produktlinks hinzufügen“ – wird eines dort nicht gefunden, bricht TikTok mit Fehlermeldung ab, statt ohne Link zu posten.
- Die Abfrage „Automatische Inhaltsprüfungen aktivieren?“ bei TikTok lehnt ReelPost ab, um keine Kontoeinstellung zu ändern.
- TikTok und Meta sehen automatisiertes Bedienen der Web-Oberfläche nicht vor. Für wenige eigene Posts pro Tag vom eigenen PC ist das Risiko gering, aber nicht null – nicht für Massen-Uploads verwenden.
- Ändert eine Plattform ihre Oberfläche, bricht der betroffene Schritt mit Fehlermeldung ab. Dann muss der Ablauf in `engine\src\platforms\<plattform>.js` angepasst werden.

## Ohne App: Kommandozeile

```powershell
cd engine
.\reel post "C:\Videos\mein-reel.mp4" -c "Text #hashtag" -i "C:\Videos\cover.jpg"
.\reel post video.mp4 -c "Test" -p yt,tt --dry-run
.\reel check
.\reel schedule-add --job auftrag.json --at 2026-12-24T18:00   # Post planen (Auftrag wie job.json der App)
.\reel schedule-list                             # geplante Posts anzeigen
.\reel schedule-remove --id <id>                 # Termin löschen
.\reel products                                  # TikTok-Shop-Produkte auflisten
.\reel stats                                     # Klicks der veröffentlichten Posts holen und anzeigen
.\reel profiles                                  # Profil (Name, @-Name, Bild) je Plattform auslesen
.\reel codex-status                              # welches Codex-Konto ist angemeldet?
.\reel firefly-login                             # Adobe Firefly verbinden (Chrome öffnet sich zum Anmelden)
.\reel firefly-status                            # ist Firefly verbunden?
.\reel thumb-ai --image bild.png --out neu.png --prompt "Hintergrund dunkler"
.\reel thumb-ai --image bild.png --out neu.png --ref produkt.jpg --prompt "Setze das Produkt unten rechts ins Bild"
.\reel thumb-ai --image bild.png --out neu.png --provider firefly --prompt "Hintergrund dunkler"   # über Adobe Firefly (verbraucht Credits)
.\reel post video.mp4 -c "Text" -p tt --tt-product <produktnummer>="Name im Video"
```

`.\reel --help` zeigt alle Optionen.

## App neu bauen

Benötigt Visual Studio 2022 mit C++-Werkzeugen:

```powershell
app\build.bat
```

Quelltext liegt in `app\src`: `main.cpp` (Fenster mit eigener Titelleiste, DirectX, Weichzeichner für das Glas), `app.cpp` (Seiten), `ui.cpp` (Design-Bausteine: Farben, Glas, Linien-Icons), `engine.cpp` (Anbindung der Engine), `emoji.cpp` (Emoji-Bilder als Schriftzeichen, Umwandlung zwischen Anzeige und echtem Text), `picker.cpp` (Emoji-Auswahl), `player.cpp` (Videoplayer: ffmpeg liefert Bilder und Ton, der Ton gibt den Takt vor).

Die Logos (YouTube, TikTok, Instagram, Facebook, ChatGPT, Firefly) liegen als fertig gerenderte Kacheln in `assets\icons\brands.png`. Neu erzeugen (braucht Chrome, schreibt die Datei direkt dorthin):

```powershell
node app\tools\build-icons.mjs
```

Die Emoji-Bilder stecken in `assets\emoji\emoji.pak` (rund 14 MB, Google Noto Emoji mit deutschen Namen). Fehlt die Datei, läuft die App trotzdem, zeigt aber keine Emojis an. Neu erzeugen:

```powershell
npm pack emoji-datasource-google emojibase-data   # beide Archive entpacken
node app\tools\build-emoji.mjs <ordner emoji-datasource-google> <ordner emojibase-data> assets\emoji\emoji.pak
```

Wer lieber Apples Emojis sieht, baut sich auf demselben Weg aus `emoji-datasource-apple` eine `assets\emoji\apple.pak`; die App nimmt dann diese. Apples Grafiken haben keine freie Lizenz, die Datei steht deshalb in der `.gitignore` und gehört nicht ins Repository.

### Entwicklerschalter

Beginnt ein Argument mit `--`, läuft die App als Testinstanz: Sie darf neben der normalen App laufen und speichert keine Einstellungen. Der Datenordner bleibt aber derselbe. Für Versuche deshalb immer einen eigenen angeben:

```powershell
$env:REELPOST_HOME = "$env:TEMP\reelpost-test"
.\ReelPost.exe --mute --page=1 --video=C:\Videos\test.mp4 --caption="Hallo #test"
```

| Schalter | Wirkung |
| --- | --- |
| `--page=0..3` | Übersicht, Neuer Post, Verlauf, Konten |
| `--demo`, `--demo-history` | nachgestellter Upload, Beispiel-Verlauf |
| `--video=`, `--thumb=`, `--caption=`, `--only=0..3` | Entwurf vorbelegen |
| `--studio`, `--studio-t=`, `--plan`, `--products`, `--confirm` | Fenster sofort öffnen |
| `--size=BxH`, `--zoom=0.9` bis `1.5`, `--mute` | Fenstergröße, Größe der Oberfläche, ohne Ton |
| `--autostart` | startet sofort einen **Probelauf** (öffnet Chrome, veröffentlicht nie) |

Die ganze Liste steht in `app\src\app.cpp` bei „Entwicklerschalter“.
