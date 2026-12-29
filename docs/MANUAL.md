# ReelPost – Manual

Back to the [overview](../README.md) · [Deutsch](ANLEITUNG.md)

The app's interface is in German. This manual uses the labels exactly as they appear in the app and adds the English meaning in brackets.

## Using the app

1. **Konten → Anmelden** (Accounts → Sign in): Chrome opens with its own profile. Sign in on all four tabs and close the window. You only need to do this once (or when a platform signs you out). After that, the **Konten** page shows the profile each platform posts to – picture, name and @handle.
2. **Neuer Post** (New post): drag in or choose a video, optionally create a thumbnail (see below), enter a caption, choose the platforms, then **Veröffentlichen** (Publish).
3. **TikTok Shop** (only shown if the signed-in TikTok account has a shop): click the field, search the list by name, price or product ID and tick the products to link in the video. Below each selected product is the “Name im Video” (name in the video, 30 characters at most) – it is filled in for you and can be changed.
4. During the upload, Chrome opens and works through the platforms one after another – please don't touch that window.

### Watching the video

The preview on the left of **Neuer Post** is a player:

- **Click the picture** or the button at the bottom left to play and pause; at the end it turns into “Noch einmal abspielen” (play again).
- **Timeline:** click or drag to jump to a position; hovering shows the time. The clock runs next to it (“0:05 / 0:14”).
- **Sound:** the speaker button mutes, the slider next to it sets the volume (in a very narrow window only the button remains). Both are remembered.
- **Keys** (as long as you aren't typing in a text field): `Space` play/pause, `←` / `→` two seconds back/forward, `M` sound off/on.
- At the top right of the picture: **Anderes Video wählen** (choose another video) and **Video entfernen** (remove video).

Playback uses ffmpeg, so iPhone videos (HEVC/.MOV) work too. While nothing is playing, nothing runs in the background; the player pauses when you open the thumbnail studio, publish or switch to another page.

### Creating a thumbnail

Click the **Thumbnail** field to open the thumbnail studio:

- **Still from the video:** click or drag in the film strip; the arrows (arrow keys work too) step frame by frame, or second by second with Shift. Alternatively, **Eigenes Bild laden** (load your own image, JPG/PNG).
- **Mit KI bearbeiten** (edit with AI): describe the change in the text field (“darker background, large lettering NEW IN STORE at the top”), then click **Bearbeiten** (Edit). This usually takes 30 to 60 seconds. Every result appears under **Versionen** (Versions); an edit always applies to the image currently shown, so you can keep refining step by step or go back to the original.
- **Foto hinzufügen** (add photo, to the left of “Bearbeiten”): gives the AI up to four reference photos, for example a product photo to place in the thumbnail. Say in the text where it should go (“Put the product large at the bottom right”). You can also drag photos into the open studio; click a reference to remove it. Your original photos are not touched; only a scaled-down working copy is made for the edit and deleted afterwards.
- **Übernehmen** (Apply) turns the image shown into the thumbnail (JPG, 1080×1920 at most).

By default, AI editing uses **ChatGPT**, more precisely OpenAI's **Codex CLI** (`npm install -g @openai/codex`), with the login that already exists on this PC. **Konten → KI-Bildbearbeitung** (Accounts → AI image editing) shows which account is connected; you can also connect or switch it there (the browser opens for signing in). The image, reference photos and instruction are sent to OpenAI for the edit and count towards that ChatGPT account's quota.

**Adobe Firefly (optional):** if you have an Adobe subscription, you can also connect Firefly under **Konten → KI-Bildbearbeitung → Adobe Firefly → Verbinden** (Connect). Chrome opens firefly.adobe.com; sign in once with your Adobe ID and close the window – no API key needed. A **ChatGPT / Firefly** switch then appears in the thumbnail studio, to the right of “Mit KI bearbeiten”. With Firefly, ReelPost operates the Firefly website invisibly in the background: it uploads the image and references, enters the instruction, picks the aspect ratio, generates and downloads the result. Every edit uses generative credits from your subscription; the image, photos and instruction are sent to Adobe for this.

Stills and AI versions are working files (`%LOCALAPPDATA%\ReelPost\thumbs`). They are deleted once the reel has been published on all selected platforms, and also on “Neuer Post” and when the app closes. If a platform fails, they are kept for the next attempt. ReelPost immediately takes whatever Codex generates and deletes it there; no Codex session is saved.

### Emojis

Title and caption show emojis in color – including combined ones such as skin tones, flags or families. The smiley button on the title and caption opens the emoji picker:

- **Search** in German (“daumen” for thumb, “herz” for heart, “feuer” for fire); `Enter` inserts the first match, `Esc` closes the picker.
- The icons at the top jump to the groups; the **recently used** ones are on the far left.
- The dots at the bottom right set the **skin tone**; it is remembered.
- The emoji is inserted at the cursor position, and you can keep typing right away.

You can also paste emojis (`Ctrl` + `V`) or enter them with the Windows picker (`Win` + `.`). The platforms receive ordinary emoji characters; what they look like there depends on the viewer's device (Apple's on an iPhone, Google's on Android). The caption counter counts the way the platforms do, so one emoji can cost more than one character.

**Probelauf** (dry run, the switch in the bottom bar next to the start button) fills in everything but doesn't click Publish. On YouTube, this leaves a private draft in YouTube Studio.

**Interface size:** `Ctrl` + `+` zooms in, `Ctrl` + `-` zooms out, `Ctrl` + `0` resets to the default (125%). The setting is remembered.

**Window size:** the “Neuer Post” form adapts to the window – preview and caption field grow and shrink with it, and the bottom bar never covers anything. The app remembers the last window size.

### Views in the history

**Verlauf** (History), and “Letzte Posts” (Recent posts) on the overview page, show the views for every published video: the total on the left, and each platform's number below its logo. Click a logo to open the post in your browser.

Below each number is **how much was added since the last refresh** – green “+38”, or grey “±0” if nothing changed. Below the total is the gain for the whole video, and above the list on the right the gain across all videos (“+6.830 Klicks seit 16:31”, i.e. 6,830 more views since 16:31). The very first time a post is checked there is nothing to compare with, so the line is missing. The gain always refers to the previous check, whether that was manual or automatic.

- ReelPost fetches the numbers invisibly in the background using your logins – when you open the overview or history and the data is older than a quarter of an hour, after every publish, and via **Klicks aktualisieren** (Refresh views). It takes about ten seconds; the time of the last refresh is shown above the list on the right. It is saved in `%LOCALAPPDATA%\ReelPost\stats.json`.
- It reads the places you would look yourself: the Short's page on YouTube, the video list in TikTok Studio, and the Reels tab of your profile on Instagram and Facebook. Nothing is changed.
- ReelPost matches posts to history entries by time (and by text where available). This works for everything published through ReelPost; videos you upload by hand don't appear in the history.
- From 1,000 views on, **Facebook** only shows rounded numbers (“5,9 Tsd.”, i.e. 5.9K); the total is then marked “ca.” (approx.). **YouTube**'s public count lags behind – right after uploading it often still says 0.
- A dash instead of a number means the post was not found (yet), for example because it was deleted or the platform couldn't be reached. The reason is then shown above the list on the right.

### Scheduling posts

Instead of **Veröffentlichen**, click **Planen** (Schedule), choose the day (arrows, up to 60 days ahead) and the time (type it, e.g. `18:30`, or pick a suggestion) and press **Planen**. The draft is then empty and the post is listed on the **Übersicht** (Overview) under “Geplant” (Scheduled).

- ReelPost posts by itself at the scheduled time – **even when the app is closed**. To do this, it creates a task in Windows Task Scheduler (folder “ReelPost”) that disappears after posting. A Chrome window opens as usual; please don't touch it while it is working.
- At the scheduled time, the PC must be **on or asleep** (it will be woken up) and you must be **signed in** to Windows (a locked screen is fine). If it was off, ReelPost catches up at the next start – up to 2 hours late; after that the post is listed as “Verpasst” (Missed).
- Video and thumbnail are copied when you schedule (`%LOCALAPPDATA%\ReelPost\geplant`), so you can move or delete the original video.
- In the list, **Jetzt posten** (Post now) starts immediately and **Löschen** (Delete) cancels the appointment. If a platform failed, the post stays listed as “Fehlgeschlagen” (Failed); **Erneut versuchen** (Try again) then only posts where it was missing.
- If another upload is running at the scheduled time, the scheduled post waits for it to finish (up to an hour). With **Probelauf** switched on, only a dry run is scheduled.
- Scheduled posts later appear in the history with the tag “GEPLANT”.

### Reading the result

| Shown | Meaning |
| --- | --- |
| Veröffentlicht (Published) | The platform confirmed the post |
| Unbestätigt (Unconfirmed) | The click went out but the confirmation is missing – **check your profile first**, don't just repeat it (you might post twice) |
| Nicht angemeldet (Not signed in) | Session expired → Konten → Anmelden |
| Fehlgeschlagen (Failed) | Details are in the log; a screenshot is in `%LOCALAPPDATA%\ReelPost\debug` |

## Good to know

- Facebook posts as whichever profile or page was last active when you signed in.
- TikTok hashtags are chosen from the suggestion list; unknown tags stay plain text.
- ReelPost reads the profiles on the **Konten** page during “Status prüfen” (Check status) and after signing in. The profile pictures are in `%LOCALAPPDATA%\ReelPost\avatars`. If you switch accounts on a platform, click **Status prüfen** once.
- The Firefly connection operates Adobe's website; there is no official interface for it. If Adobe changes the site, the edit stops with an error message (screenshot in `%LOCALAPPDATA%\ReelPost\debug\firefly-…`). ChatGPT is not affected by this.
- “Konto wechseln” (Switch account) for ChatGPT/Codex starts a new login; Codex removes the previous one immediately. ReelPost backs it up in the meantime and restores it if the new login is cancelled or fails. The Codex login applies to the whole PC, so also to Codex itself.
- ReelPost fetches the product list directly from TikTok Shop at startup and when you open the picker, invisibly in the background (Chrome without a window, with your login); “Aktualisieren” (Refresh) in the picker reloads it right away. It is stored in `%LOCALAPPDATA%\ReelPost\tiktok-products.json`. During the upload, ReelPost looks up each product by its ID in TikTok's dialog for adding product links – if one isn't found there, the TikTok upload stops with an error message instead of posting without the link.
- ReelPost declines TikTok's prompt to turn on automatic content checks, so that no account setting is changed.
- TikTok and Meta do not intend their web interfaces to be automated. For a few posts of your own per day from your own PC the risk is low, but not zero – don't use it for bulk uploads.
- If a platform changes its interface, the affected step stops with an error message. The flow in `engine\src\platforms\<platform>.js` then has to be updated.

## Without the app: command line

The command line's messages are in German, too.

```powershell
cd engine
.\reel post "C:\Videos\my-reel.mp4" -c "Text #hashtag" -i "C:\Videos\cover.jpg"
.\reel post video.mp4 -c "Test" -p yt,tt --dry-run
.\reel check
.\reel schedule-add --job job.json --at 2026-12-24T18:00   # schedule a post (same format as the app's job.json)
.\reel schedule-list                             # list scheduled posts
.\reel schedule-remove --id <id>                 # delete a scheduled post
.\reel products                                  # list TikTok Shop products
.\reel stats                                     # fetch and show the views of published posts
.\reel profiles                                  # read the profile (name, @handle, picture) for each platform
.\reel codex-status                              # which Codex account is signed in?
.\reel firefly-login                             # connect Adobe Firefly (Chrome opens for signing in)
.\reel firefly-status                            # is Firefly connected?
.\reel thumb-ai --image image.png --out new.png --prompt "darker background"
.\reel thumb-ai --image image.png --out new.png --ref product.jpg --prompt "Put the product at the bottom right"
.\reel thumb-ai --image image.png --out new.png --provider firefly --prompt "darker background"   # via Adobe Firefly (uses credits)
.\reel post video.mp4 -c "Text" -p tt --tt-product <product-id>="Name in the video"
```

`.\reel --help` shows all options.

## Rebuilding the app

Requires Visual Studio 2022 with the C++ tools:

```powershell
app\build.bat
```

The source code is in `app\src`: `main.cpp` (window with its own title bar, DirectX, blur for the glass effect), `app.cpp` (pages), `ui.cpp` (design building blocks: colors, glass, line icons), `engine.cpp` (connection to the engine), `emoji.cpp` (emoji images as glyphs, conversion between what is displayed and the real text), `picker.cpp` (emoji picker), `player.cpp` (video player: ffmpeg delivers picture and sound, the sound sets the pace).

The logos (YouTube, TikTok, Instagram, Facebook, ChatGPT, Firefly) are pre-rendered tiles in `assets\icons\brands.png`. To regenerate them (needs Chrome, writes the file straight to that location):

```powershell
node app\tools\build-icons.mjs
```

The emoji images are in `assets\emoji\emoji.pak` (about 14 MB, Google Noto Emoji with German names). If the file is missing, the app still runs but shows no emojis. To regenerate it:

```powershell
npm pack emoji-datasource-google emojibase-data   # unpack both archives
node app\tools\build-emoji.mjs <emoji-datasource-google folder> <emojibase-data folder> assets\emoji\emoji.pak
```

If you prefer Apple's emojis, build an `assets\emoji\apple.pak` the same way from `emoji-datasource-apple`; the app then uses that one. Apple's artwork is not freely licensed, which is why the file is in `.gitignore` and doesn't belong in the repository.

### Developer switches

If an argument starts with `--`, the app runs as a test instance: it may run alongside the normal app and doesn't save any settings. The data folder stays the same, though, so always set a separate one for experiments:

```powershell
$env:REELPOST_HOME = "$env:TEMP\reelpost-test"
.\ReelPost.exe --mute --page=1 --video=C:\Videos\test.mp4 --caption="Hello #test"
```

| Switch | Effect |
| --- | --- |
| `--page=0..3` | Overview, new post, history, accounts |
| `--demo`, `--demo-history` | simulated upload, sample history |
| `--video=`, `--thumb=`, `--caption=`, `--only=0..3` | prefill the draft |
| `--studio`, `--studio-t=`, `--plan`, `--products`, `--confirm` | open that window right away |
| `--size=WxH`, `--zoom=0.9` to `1.5`, `--mute` | window size, interface size, no sound |
| `--autostart` | immediately starts a **dry run** (opens Chrome, never publishes) |

The full list is in `app\src\app.cpp` under “Entwicklerschalter”.
