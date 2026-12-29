<div align="center">

<img src="docs/images/icon.png" width="96" alt="ReelPost icon">

# ReelPost

**One reel. One click. YouTube Shorts, TikTok, Instagram and Facebook.**

A Windows app that uploads your reel everywhere through your own Chrome – no API keys, no subscription, no cloud in between.

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)
![C++17](https://img.shields.io/badge/App-C%2B%2B17%20%C2%B7%20DirectX%2011-111)
![Node](https://img.shields.io/badge/Engine-Node%20%E2%89%A5%2020.11-339933)

English · [Deutsch](README.de.md)

<img src="docs/images/demo.gif" width="960" alt="ReelPost in 30 seconds: drop in a video, type text and emojis, pick a thumbnail, publish to four platforms, check the views">

<sub>Real app, staged data: accounts, uploads and numbers in the film are examples, waiting times are shortened. The app's interface is in German.</sub>

</div>

## What it does

- **Everywhere at once.** Enter video, text, hashtags and cover once; ReelPost fills in the upload pages of all four platforms.
- **Scheduling.** Pick a day and time, and Windows Task Scheduler posts for you, even when the app is closed.
- **Thumbnail studio.** Grab the best frame from the video, or let ChatGPT or Adobe Firefly edit an image from a written instruction.
- **TikTok Shop.** Search products from your own shop and link them in the video.
- **Views at a glance.** The history shows the views on every platform for each post, and what was added since the last check.
- **Dry run.** Fills in everything but never clicks “Publish”.

| Schedule a post | Thumbnail studio |
| :---: | :---: |
| <img src="docs/images/schedule.jpg" alt="Scheduling dialog with day and time"> | <img src="docs/images/thumbnail.jpg" alt="Thumbnail studio with film strip and AI editing"> |
| **TikTok Shop products** | **Accounts** |
| <img src="docs/images/shop.jpg" alt="TikTok Shop product picker"> | <img src="docs/images/accounts.jpg" alt="Accounts page with the four platforms"> |

## Getting started

**You need:** Windows 10 or 11, [Google Chrome](https://www.google.com/chrome), [Node.js](https://nodejs.org) 20.11 or newer and, to build the app, Visual Studio 2022 with “Desktop development with C++”. Recommended: ffmpeg (`winget install Gyan.FFmpeg`) for the player and the thumbnail studio.

1. Download or clone this repository.
2. Double-click **`setup.bat`**. It checks the requirements, downloads the engine's packages and builds `ReelPost.exe`.
3. Start **`ReelPost.exe`**, go to **Konten → Anmelden** (Accounts → Sign in), sign in on all four tabs and close the window. That's it, the logins are kept.

## How to post

1. Drag a **video** into the window.
2. Type the **Beschreibung** (caption). The smiley opens the emoji picker (search terms are German, `Esc` closes it).
3. **Thumbnail → Erstellen** (create), pick the best frame in the film strip, then **Übernehmen** (apply). Optional.
4. **Veröffentlichen** (publish) or **Planen** (schedule). A Chrome window opens during the upload: just let it work.
5. **Verlauf** (history) shows the views. Click a logo to open the post.

> **Tip:** For your first try, turn on the **Probelauf** (dry run) switch at the bottom.

Everything else, from keyboard shortcuts to the command line, is in the **[manual](docs/MANUAL.md)**.

## How it works

<img src="docs/images/flow.png" width="960" alt="ReelPost.exe hands the job to the engine (Node, Playwright), which drives Chrome with its own profile. Chrome uploads to YouTube, TikTok, Instagram and Facebook.">

| Folder | Contents |
| --- | --- |
| `app` | User interface and build |
| `engine` | Drives Chrome, one file per platform in `engine/src/platforms` |
| `assets` | Fonts, logos, emojis |
| `%LOCALAPPDATA%\ReelPost` | Your data: Chrome profile with the logins, history, error screenshots |

Logins, history and drafts stay on your PC and never end up in the project folder. Videos are only uploaded to the platforms you select. AI image editing sends the image and your instruction to OpenAI or Adobe.

## Please read first

ReelPost operates the platforms' regular websites, because there are hardly any usable APIs for personal accounts. **The platforms do not intend their sites to be automated and may restrict or ban accounts for it.** Use it at your own risk, only for your own accounts and your own content, not for bulk uploads or spam.

If a platform changes its site, the affected step stops with an error message until the flow has been updated.

## Licenses

Third-party components and their licenses are listed in [THIRD-PARTY.md](THIRD-PARTY.md).
