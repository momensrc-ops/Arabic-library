# ArabicLib — native Kindle app (GTK2, like KinAMP)

Full-screen app, no KOReader. Search the Arabic catalog on an Arabic/English
on-screen keyboard, open a book, download PDF/EPUB/DOC… into the Kindle library.
Starts from the home screen (booklet) or KUAL, same way as KinAMP.

**Status:** version 0.1 source. Logic and screens are tested on a PC with a fake
GTK and a fake wget (`make test`). It has NOT been compiled against the real GTK
headers or run on a Kindle yet — that is the next step.

## What it does (matches the KOReader plugin)
Same screens, wording and order as the plugin, in a KOReader-style list (title bar, flat rows with the
source on the right, page bar `« ‹ Page 1 of N › »`; tap the page number to jump). About 13 rows per
page on a 1072x1448 screen; everything scales with the screen width.

| Plugin function | Native app |
|---|---|
| Home menu | Browse libraries / Search / Download folder / Test connection / Reload saved catalog / Exit |
| Search (all words, Arabic spelling folded, ranked: phrase at start > phrase > shorter title, best 300) | yes |
| New search…, Filter these results… (Clear) | yes |
| Browse libraries: source list, list of all books of a source, Filter this list… | yes (from the catalog, not from the live site tree) |
| Book screen: Download PDF / EPUB…, `#2` for repeated formats, Download ALL book formats, Cover / Metadata rows, Download EVERYTHING | yes |
| Download report ("Saved N file(s) for…", already existed, Failed: …), HTML-error and file-type check | yes |
| Download folder… (saved in config.txt), Test connection | yes |
| Arabic / English keyboard on the input screen | yes (inside the window, with Shift for English capitals) |
| islamport.com browsing, Update index / background update, Export catalog pack, author index | **not in the native app** – the catalog is the plugin's `index.txt`; update it with the plugin or on a PC |

**Why the old version crashed on Search:** the keyboard was a modal GTK dialog = a second X window.
The Kindle window manager only manages windows titled `L:A_N:application_…`, so the extra window made
the app vanish. The keyboard is now part of the one main window; no dialogs are used anywhere.

**Status:** logic and every screen are tested on a PC with a fake GTK and a fake wget (`make test`,
AddressSanitizer on). It has NOT been compiled against the real GTK headers or run on a Kindle.

## 0. Catalog
`catalog/index.txt` (2.5 MB) is not in this repository: copy it from the plugin package
(`arabiclibrary.koplugin/catalog_pack/index.txt`) into `ArabicLib/catalog/` on the Kindle.

## 1. Build (pick one)
**GitHub (easiest):** upload this folder to a repository → Actions → `build-kindle` →
Run workflow → download the artifact `ArabicLib-kindle`. It is already laid out for the Kindle.

**Docker on a PC:** `./build_docker.sh` → `build/arabiclib` (armhf, runs under QEMU).

**On the device or any armhf box with `libgtk2.0-dev`:** `make kindle`.

The build prints the highest `GLIBC_` version it needs. Your Kindle's KinAMP-gst needs 2.34,
so anything up to 2.34 is fine; tell me if it says 2.35 or more.

## 2. Install (USB)
```
kindle/ArabicLib/   ->  /mnt/us/ArabicLib      (+ the built `arabiclib` file and catalog/index.txt)
kindle/documents/ArabicLib.sh -> /mnt/us/documents/ArabicLib.sh   (home-screen icon, like KinAMP)
```
Tap "Arabic Library" in the library (or run `/mnt/us/ArabicLib/startarabiclib.sh` from KUAL/ssh).
Downloads go to `/mnt/us/documents/Downloads/Items01` (change in `config.txt`).

## 3. If it fails, send me
* `/mnt/us/ArabicLib/arabiclib.log`  (loader errors such as "libXYZ not found" appear here)
* the compiler output (first 30 lines)

Debug from ssh: `cd /mnt/us/ArabicLib && ./arabiclib`.

## Files
`src/core.c` catalog, search, scrapers, file helpers (portable) · `src/net.c` wget jobs ·
`src/ui.c` GTK screens + keyboard · `tests/` PC tests · `gtk_stub/` header stubs for `make check`.

Only long-standing GTK 2 calls are used, mostly ones KinAMP itself imports, so the
Kindle's GTK provides them. Font: `Sans 15` at 1072 px width (scaled); change with env `ARABICLIB_FONT`.
