# Changelog

## 0.1.0 (unreleased)

First public version.

- Premiere Pro Transmit plugin that streams the Program Monitor to a phone browser over Wi‑Fi (JPEG over WebSocket).
- The server starts only when the device is enabled in Playback preferences. It falls back to the next free port if the default one is busy.
- Each session's address carries a random secret key. Cross-site and DNS-rebinding requests are refused.
- The phone page reconnects by itself, works on older iOS, and says clearly when a link is out of date.
- Double-click installer and uninstaller, plus a Release-only `dist` package.
- Automated plugin host test that runs without Premiere.
