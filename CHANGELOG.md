# Changelog

## Unreleased

- Windows: the Setup dialog shows the phone address as a QR code to scan with the phone's camera, with a Copy address button.

## 0.2.0 (2026-12-25)

- macOS version: the same plugin as a universal `PocketMonitor.bundle` (Apple silicon and Intel, macOS 12+), with an installer package.

## 0.1.1 (2026-12-14)

- Renamed from ScreenToPhone to PocketMonitor.
- The installer removes the old ScreenToPhone.prm, so the two can't fight over the port.
- Settings from the old name (including the phone password) are moved over the first time, so bookmarked addresses keep working.

## 0.1.0 (2026-12-14)

First public version.

- Premiere Pro Transmit plugin that streams the Program Monitor to a phone browser over Wi‑Fi (JPEG over WebSocket).
- The server starts only when the device is enabled in Playback preferences. It falls back to the next free port if the default one is busy.
- The phone address carries a short password (6 characters, easy to type). It is created once and saved in `settings.ini`, so the address can be bookmarked. You can set your own (6–64 characters).
- 10 wrong passwords within a minute block that device for the rest of the minute (HTTP 429). Cross-site and DNS-rebinding requests are refused.
- Frames are scaled to 1920 px wide (1080p) by default.
- The phone page reconnects by itself, works on older iOS, and says clearly when a link is out of date.
- Double-click installer and uninstaller, plus a Release-only `dist` package.
- Automated plugin host test that runs without Premiere.
