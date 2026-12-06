# Changelog

## 1.1.0 — 2026-12-06

- The Fjordpulse app is now a proper desktop app (Electron), like Runfjord and Nightdock.
- Linux version: the same app drives MangoHud (global and per-game config). Arch/CachyOS pacman package with a one-command install, and an AppImage.
- Customisable keyboard shortcuts. Ctrl+Shift+F10 turns the overlay on and off by default; you get a warning if another program already uses a shortcut.
- One-click updates, checked against GitHub's SHA-256 checksum.

## 1.0.0 — 2026-12-06

First release.

- In-game overlay for Windows: FPS, frame time, 1% low, frame-time graph, graphics API, GPU temperature/hotspot/load/power/clock, VRAM, CPU load/clock, RAM and clock.
- Frame timing through Event Tracing for Windows (no injection into games).
- AMD sensors through ADL, NVIDIA through NVML, any GPU through Windows performance counters.
- Fjordpulse app: presets, game rules, 9-point positioning with pixel offsets and multi-monitor support, 13 overlay themes, 18 app themes, English and Norwegian.
- Benchmarks with average, 1% and 0.1% lows, saved as CSV.
- Customisable keyboard shortcuts (Ctrl+Shift+F10 turns the overlay on/off by default), with a warning when another program already uses one.
- Linux: the same app drives MangoHud (global and per-game config); AppImage and Arch/CachyOS pacman package.
- One-click updates checked against GitHub's SHA-256 checksum.
- Windows installer with Start menu/desktop shortcuts, optional start with Windows, and uninstaller.
