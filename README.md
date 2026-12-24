# PS2 Launcher Aero

A bright **Frutiger Aero / 2000s PlayStation** game & homebrew launcher (`PS2L.ELF`) redesigned for real **PlayStation 2** hardware and **4:3 CRT / LCD TVs**.

Based on [PS2-Launcher](https://github.com/Irfanlesnar/PS2-Launcher) and [Open PS2 Loader (OPL)](https://github.com/ps2homebrew/Open-PS2-Loader).

---

## Overview

**PS2 Launcher Aero** lets you browse, manage, and launch PlayStation 2 games, `.ELF` homebrew applications, and files across **USB**, **MX4SIO**, **Internal HDD (APA & exFAT)**, and **SMB network shares** from a crisp, readable 2000s glossy glass interface built specifically for 4:3 televisions.

---

## Features

### 1. Frutiger Aero UI & 4 Live Color Packs
- **4:3 CRT / LCD Optimized Layout:** Large legible fonts, TV overscan-safe margins, translucent frosted glass panels, floating soap bubbles, spinning iridescent PS2 mini-disc, and twinkling Y2K lens sparkles.
- **4 Built-In Color Themes** (*Settings → Color Theme* with instant 60fps live preview and persistent save):
  - **Aqua Sky** — Classic cerulean-turquoise Frutiger Aero
  - **Sakura Pink** — Pastel rose, lilac & pearl white (*Y2K / Fruity Girl Aero*)
  - **Mint Glass** — Fresh emerald-mint & ice glass
  - **Sunset Peach** — Warm apricot-coral 2000s sunset

### 2. Full Portrait PS2 DVD Box Art & Improved Cover Engine
- Displays full, uncropped **portrait PS2 DVD cases** with a crystal jewel-case bezel (square covers are framed 1:1 without stretching inside a classic PlayStation 2 top banner).
- **PNG & JPEG Support:** Decodes `.png`, `.jpg`, and `.jpeg` covers (with embedded `stb_image`) and automatically downscales high-resolution cover art to stay sharp and VRAM-friendly on PS2.
- **SMB ISO Disc ID Resolution:** Automatically reads `SYSTEM.CNF` from SMB ISO files (even when filenames don't start with `SLUS_XXX.XX.`) so covers load and download reliably.
- **Fixed Built-In Cover Downloader (*Settings → Game Covers*):** Downloads missing covers & logos directly on PS2 without resetting active Ethernet/SMB connections.

### 3. CRT-Friendly 2000s Bubble Screensaver
- Configurable timeout (*Settings → Bubble Screensaver*: `Off / 1 Min / 2 Min / 5 Min`) plus instant preview with `×`.
- Dims to a deep nocturnal glass palette to protect CRT phosphors, featuring 14 drifting glossy soap bubbles, twinkling Y2K stars, and a continuously moving PS2 optical mini-disc + live PS2 hardware clock.

### 4. Built-In PS2 Homebrew Store (Direct SMB Install)
- Open from the **Apps** tab with **`△ Homebrew Store`** whenever SMB is connected *(automatically disabled when SMB is offline)*.
- Downloads **16 verified packages** directly from [ps2homebrewstore.com](https://ps2homebrewstore.com/) over plain HTTP with a live progress bar, automatically extracting `.psu` archives straight into `smb0:APPS\`:
  - **Apps:** Apollo Save Tool, wLaunchELF R3Z, GSM HDTV Selector, SMS Media Player, NHDDL, OPL 1.2.0 Beta, Memory Card Annihilator, ESR Launcher, PS2Link
  - **Emulators:** PicoDrive 2.05 (Genesis/MD), DKWDRV (PS1)
  - **Games:** Super Mario 64 PS2, Hermes
  - **System:** OSDMenu, PowerOff, Reboot

### 5. Built-In File Manager (`Files` Tab)
- Browse `mc0:`, `mc1:`, `mass0:`–`mass4:`, `pfs0:`, and `smb0:`.
- **Copy, Cut/Move, Paste (with progress bar), New Folder, Rename, Delete**, and launch `.ELF` executables directly.

### 6. Per-Game Quick Settings (`△ Options`)
Saves directly to each game's native `CFG/<GameID>.cfg` and applies on launch:
- **GSM Video Mode:** `Off / NTSC 480i / PAL 576i / 480p / 576p / 720p / 1080i`
- **Virtual Memory Card (VMC Slot 1):** `Off / Generic (8MB) / Game VMC (8MB)` — automatically creates the 8 MB VMC file if missing
- **Cheats (PS2RD):** `Global / Off / Auto-Enable / Select Cheats`
- **Wireless Pad (PADEMU):** `Global / Off (DS2) / USB (PS3/4/Xbox) / Bluetooth`
- **Compatibility Modes (1–6):** Accurate Reads, Synchronous Mode, Unhook Syscalls, Skip Videos, Emulate DVD-DL, Disable IGR

### 7. Broad Controller & Storage Support
- **Controllers:** PS2 DualShock 2, PS3/PS4/PS5 USB & Bluetooth, and **Xbox One / Xbox 360 / XInput Wireless adapters** (both in menu navigation and in-game PADEMU).
- **Storage:** USB (FAT32 / exFAT), MX4SIO, Internal HDD (APA & exFAT GPT/MBR), SMB Network Shares.

---

## Installation

1. Download **`PS2L.ELF`** from the **[Latest Release](https://github.com/fatihmerta/PS2-Launcher-Aero/releases/latest)**.
2. Copy `PS2L.ELF` to your USB drive or Memory Card (e.g. `mc0:/APPS/PS2L.ELF` or `mc0:/BOOT/`).
3. Launch **`PS2L.ELF`** on your PS2 via **wLaunchELF**, **FreeMcBoot**, **Fortuna**, or **PS2BBL**.
4. *(Optional)* Configure your SMB share in **Settings → SMB Settings**, choose your favorite **Color Theme**, and press `□` to save.

---

## Controls

| Button | Action |
| --- | --- |
| `L1` / `R1` | Switch tabs (**Games \| Apps \| Files \| Settings**) |
| `◀` / `▶` | Browse games / change settings |
| `▲` / `▼` | Alphabet filter / scroll list |
| `×` | Launch game / open app or folder |
| `△` | **Games:** Game Options • **Apps:** Homebrew Store (SMB) • **Files:** File Actions |
| `□` | Refresh list / Save settings |
| `○` | Back / Cancel |
| `START` | Advanced PS2 Loader Settings |

---

## Building from Source

This repository builds `PS2L.ELF` automatically via GitHub Actions (`.github/workflows/build.yml`) using the official `ghcr.io/ps2homebrew/ps2homebrew:main` toolchain container.

---

## Credits

- **[Irfanlesnar / PS2-Launcher](https://github.com/Irfanlesnar/PS2-Launcher)** — Base PS2 Launcher project
- **[ps2homebrew / Open-PS2-Loader](https://github.com/ps2homebrew/Open-PS2-Loader)** — Core PS2 game loader, GSM, VMC, PADEMU, and PS2SDK ecosystem
- **[PS2 Homebrew Store](https://ps2homebrewstore.com/)** — Official `.psu` package mirror powering the built-in store
- **[nothings/stb](https://github.com/nothings/stb)** — Embedded `stb_image.h` JPEG decoder
