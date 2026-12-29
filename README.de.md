<div align="center">

<img src="docs/images/icon.png" width="96" alt="ReelPost-Icon">

# ReelPost

**Ein Reel. Ein Klick. YouTube Shorts, TikTok, Instagram und Facebook.**

Windows-App, die dein Reel über dein eigenes Chrome überall hochlädt – ohne API-Schlüssel, ohne Abo, ohne Cloud dazwischen.

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)
![C++17](https://img.shields.io/badge/App-C%2B%2B17%20%C2%B7%20DirectX%2011-111)
![Node](https://img.shields.io/badge/Engine-Node%20%E2%89%A5%2020.11-339933)

[English](README.md) · Deutsch

<img src="docs/images/demo.gif" width="960" alt="ReelPost in 30 Sekunden: Video hineinziehen, Text und Emojis eingeben, Thumbnail wählen, auf vier Plattformen veröffentlichen, Klicks ansehen">

<sub>Echte App, nachgestellte Daten: Konten, Uploads und Zahlen im Film sind Beispiele, Wartezeiten sind gerafft.</sub>

</div>

## Was es kann

- **Überall auf einmal.** Video, Text, Hashtags und Titelbild einmal eingeben, ReelPost füllt die Upload-Seiten der vier Plattformen aus.
- **Planen.** Tag und Uhrzeit wählen, die Windows-Aufgabenplanung postet dann von selbst, auch bei geschlossener App.
- **Thumbnail-Studio.** Bestes Standbild aus dem Video picken oder ein Bild per Anweisung von ChatGPT oder Adobe Firefly bearbeiten lassen.
- **TikTok Shop.** Produkte aus dem eigenen Shop suchen und im Video verlinken.
- **Klicks im Blick.** Der Verlauf zeigt je Post die Aufrufe aller Plattformen und was seit dem letzten Mal dazukam.
- **Probelauf.** Füllt alles aus, klickt aber nicht auf „Veröffentlichen“.

| Post planen | Thumbnail-Studio |
| :---: | :---: |
| <img src="docs/images/schedule.jpg" alt="Fenster „Post planen“ mit Tag und Uhrzeit"> | <img src="docs/images/thumbnail.jpg" alt="Thumbnail-Studio mit Filmstreifen und KI-Bearbeitung"> |
| **TikTok-Shop-Produkte** | **Konten** |
| <img src="docs/images/shop.jpg" alt="Auswahl der TikTok-Shop-Produkte"> | <img src="docs/images/accounts.jpg" alt="Seite „Konten“ mit den vier Plattformen"> |

## Loslegen

**Du brauchst:** Windows 10 oder 11, [Google Chrome](https://www.google.com/chrome), [Node.js](https://nodejs.org) ab 20.11 und zum Bauen Visual Studio 2022 mit „Desktopentwicklung mit C++“. Empfohlen: ffmpeg (`winget install Gyan.FFmpeg`) für Player und Thumbnail-Studio.

1. Repository herunterladen oder klonen.
2. **`setup.bat`** doppelklicken. Das prüft die Voraussetzungen, lädt die Bausteine der Engine und baut `ReelPost.exe`.
3. **`ReelPost.exe`** starten, **Konten → Anmelden**, in den vier Tabs einloggen, Fenster schließen. Fertig, das bleibt gespeichert.

## So postest du

1. **Video** ins Fenster ziehen.
2. **Beschreibung** tippen. Der Smiley öffnet die Emoji-Auswahl (Suche auf Deutsch, `Esc` schließt).
3. **Thumbnail → Erstellen**, im Filmstreifen das beste Bild wählen, **Übernehmen**. Kannst du auch weglassen.
4. **Veröffentlichen** oder **Planen**. Beim Hochladen öffnet sich ein Chrome-Fenster: einfach machen lassen.
5. Im **Verlauf** siehst du die Klicks. Ein Klick auf ein Logo öffnet den Post.

> **Tipp:** Für den ersten Versuch unten den Schalter **Probelauf** einschalten.

Alles Weitere, von Tastenkürzeln bis zur Kommandozeile, steht in der **[Anleitung](docs/ANLEITUNG.md)**.

## Wie es funktioniert

<img src="docs/images/flow.de.png" width="960" alt="ReelPost.exe gibt den Auftrag an die Engine (Node, Playwright), die Chrome mit eigenem Profil bedient. Chrome lädt zu YouTube, TikTok, Instagram und Facebook hoch.">

| Ordner | Inhalt |
| --- | --- |
| `app` | Oberfläche und Build |
| `engine` | Steuerung von Chrome, je Plattform eine Datei in `engine/src/platforms` |
| `assets` | Schriften, Logos, Emojis |
| `%LOCALAPPDATA%\ReelPost` | deine Daten: Chrome-Profil mit den Anmeldungen, Verlauf, Fehler-Screenshots |

Anmeldungen, Verlauf und Entwürfe liegen nur auf deinem PC und nie im Projektordner. Hochgeladen wird nur zu den Plattformen, die du auswählst. Bei der KI-Bildbearbeitung gehen Bild und Anweisung an OpenAI oder Adobe.

## Bitte vorher lesen

ReelPost bedient die normalen Webseiten der Plattformen, weil es für private Konten kaum brauchbare Schnittstellen gibt. **Die Plattformen sehen automatisiertes Bedienen nicht vor und können Konten deswegen einschränken oder sperren.** Benutzung auf eigenes Risiko, nur für eigene Konten und eigene Inhalte, nicht für Massen-Uploads oder Spam.

Ändert eine Plattform ihre Seite, bricht der betroffene Schritt mit einer Fehlermeldung ab, bis der Ablauf angepasst ist.

## Lizenzen

Die verwendeten Bausteine und ihre Lizenzen stehen in [THIRD-PARTY.md](THIRD-PARTY.md).
