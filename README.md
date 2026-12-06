<p align="center">
  <img src="docs/icon.png" width="112" alt="Fjordpulse icon">
</p>

<h1 align="center">Fjordpulse</h1>

<p align="center">
  <b>Your game's pulse, right on screen.</b><br>
  FPS, frame times and hardware stats over your games, without hooking into them. Part of the Fjord family.
</p>

<p align="center">
  <img alt="Platforms" src="https://img.shields.io/badge/platforms-Windows%20%7C%20Linux-5b4be6">
  <img alt="Languages" src="https://img.shields.io/badge/languages-English%20%7C%20Norsk-3b8cf5">
  <img alt="License" src="https://img.shields.io/badge/license-MIT-46e3c4">
</p>

<p align="center">
  <img src="docs/screenshots/overlay-settings.png" alt="The Fjordpulse app editing a preset" width="880">
</p>

## Features

- **FPS counter that doesn't touch your game.** Frame timing comes from Windows' own event tracing, the same method Intel's PresentMon uses, so nothing is injected into the game. It works with DirectX 9–12, Vulkan and OpenGL and is much less likely to upset anti-cheat than hook-based overlays.
- **More than an FPS number.** Frame time, live 1% low FPS and a frame-time graph that shows stutters as red spikes, even when the average looks fine.
- **Hardware stats.** GPU temperature, hotspot, load, power and clock (AMD cards through AMD's driver library, NVIDIA through NVML, any GPU through Windows counters), VRAM, CPU load and clock, RAM and the time.
- **Shows the graphics API** each game uses: D3D9, D3D11, D3D12, Vulkan or OpenGL.
- **Presets.** Build as many looks as you like ("Full stats", "Minimal FPS", "Benchmark"…) and switch from the app or the tray menu.
- **Game rules.** Give specific games their own preset; the overlay switches automatically when that game is in front.
- **Put it anywhere.** Pick a monitor, snap to any of 9 spots, fine-tune with pixel offsets, drag a preview, or press *Move on screen* and drag the real overlay over your game.
- **13 overlay colour themes**, including the classic RivaTuner look and Fjord family colours (Nordlys, Fjord Night, Deep Sea, Synthwave…), adjustable size and background.
- **Benchmarks.** Press <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F12</kbd> to record, and again to stop. You get average, 1% low and 0.1% low FPS, and every frame time saved as a CSV in *Documents\Fjordpulse\Benchmarks*.
- **The app can be closed.** The overlay is a tiny background program; the Fjordpulse app is only for settings. Close it and the overlay keeps running with your settings. The tray icon is optional.
- **Starts with Windows** (optional), with the admin rights it needs and no prompt every time.
- **Your own shortcuts.** <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F10</kbd> turns the overlay on and off by default. It isn't used by Windows, AMD Adrenalin, NVIDIA, Steam, Discord or the Xbox Game Bar. Change any shortcut in *Settings*, and Fjordpulse warns you if another program has already taken it.
- **Linux too.** On Linux, Fjordpulse turns your presets into [MangoHud](https://github.com/flightlessmango/MangoHud) config (global and per game), so the same presets work in Vulkan/OpenGL games, Steam and Proton included.
- **18 app themes** from the Fjord family, English and Norwegian, and one-click updates checked against GitHub's checksum (once a day, can be turned off).
- **Private.** No account, no telemetry. The only network access is the update check on GitHub.

<p align="center">
  <img src="docs/screenshots/presets.png" alt="Presets" width="49%">
  <img src="docs/screenshots/settings.png" alt="Settings and app themes" width="49%">
</p>

## Download

### Windows

Get **Fjordpulse-Windows-Setup.exe** from the [latest release](https://github.com/LastJaegerVA/fjordpulse/releases/latest) and run it. The installer:

- installs to *Program Files* (the overlay runs with admin rights, so it lives where normal programs can't change it)
- adds a Start menu shortcut, and a desktop shortcut if you want one
- can set the overlay to start with Windows
- shows up in *Settings → Apps* with an uninstaller (your settings and benchmarks are kept)

Windows SmartScreen may warn about a new, unsigned app: click *More info → Run anyway*.

### Arch / CachyOS / Manjaro — one command

```bash
curl -fLo /tmp/fjordpulse.pkg.tar.xz https://github.com/LastJaegerVA/fjordpulse/releases/latest/download/Fjordpulse-Linux-Arch-x86_64.pkg.tar.xz && sudo pacman -U /tmp/fjordpulse.pkg.tar.xz
```

Downloads the newest package and installs it with pacman, MangoHud included, so Fjordpulse shows up in your app menu. (It downloads first because pacman refuses unsigned packages given as a web link.) To update later, press **Update** in the app when it tells you about a new version, or run the same command again. Remove it with `sudo pacman -R fjordpulse`.

Then open Fjordpulse, press **Turn on for all games**, and log out and back in once.

### Other Linux

Download the **AppImage** from the [latest release](https://github.com/LastJaegerVA/fjordpulse/releases/latest), make it executable and run it. Install MangoHud from your distribution as well (`sudo apt install mangohud`, `sudo dnf install mangohud`, …).

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F10</kbd> | Turn the overlay on or off |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F11</kbd> | Move the overlay (drag it, press again when done; Windows) |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F12</kbd> | Start or stop a benchmark |

All three can be changed in *Settings → Keyboard shortcuts*.

## Good to know

- **Why admin rights?** Windows only lets administrator programs read the frame-timing events. You approve it once; with *Start with Windows* on, it starts without asking.
- **Exclusive fullscreen:** like every non-injecting overlay, Fjordpulse can't draw over old games running in true exclusive fullscreen. Modern games use borderless/optimised fullscreen, where it works. If a game hides it, switch that game to borderless.
- **CPU temperature** isn't shown: Windows doesn't expose it without installing a kernel driver, which Fjordpulse avoids.
- **Where things are kept:** settings in `%APPDATA%\Fjordpulse\settings.json`, benchmarks in `Documents\Fjordpulse\Benchmarks`.

## How it works

| | |
| --- | --- |
| `Fjordpulse` (Electron) | The app: presets, position, game rules, benchmarks, settings and updates. Close it any time. |
| `Fjordpulse Overlay.exe` (Windows) | Small native background program. Reads frame times through Event Tracing for Windows (DXGI, D3D9 and DxgKrnl present events) and sensors, and draws a click-through, always-on-top layered window with Direct2D. Watches `settings.json` for changes. |
| `fjordpulse-ctl.exe` (Windows) | Tiny helper the app uses to start, stop and move the overlay. |
| MangoHud (Linux) | Draws the overlay inside games from the config Fjordpulse writes to `~/.config/MangoHud/`. "Turn on for all games" adds `MANGOHUD=1` to `~/.config/environment.d/`. |

## Build from source

```bash
npm install
./build.sh          # everything (Windows parts need mingw-w64 and nsis)
./build.sh linux    # AppImage + pacman package only
./build.sh win      # Windows installer only
npm start           # run the app from source
```

Everything ends up in `dist/`.

## The Fjord family

[Runfjord](https://github.com/LastJaegerVA/runfjord) · [Nightdock](https://github.com/LastJaegerVA/nightdock) · Fjordlock · Fjordwatch · **Fjordpulse**

## License

[MIT](LICENSE) © 2026 Jonas Olsen-Sund (LastJaegerVA). Third-party notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
