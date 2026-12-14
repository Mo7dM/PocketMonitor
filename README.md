# ScreenToPhone

Watch the Premiere Pro Program Monitor live on your phone over Wi‑Fi. No phone app is needed: the phone just opens a web page.

```
Premiere (Transmit plugin) -> downscale + JPEG (WIC) -> WebSocket -> phone browser
```

## Layout

| Path | What |
|---|---|
| `core/` | Streaming engine: frame intake, JPEG encoding, HTTP + WebSocket server. Doesn't depend on Adobe. |
| `web/index.html` | Phone viewer page, embedded into the binary at build time. |
| `test/TestSource.cpp` | Streams a moving test pattern, so you can test without Premiere. |
| `plugin/` | Premiere Pro Transmit plugin (`ScreenToPhone.prm`). |
| `scripts/` | Double-click installer (`Install.cmd`, `Uninstall.cmd`). Every build packs it with the `.prm` into `dist/`. |

## Build

Requirements: Visual Studio 2022 (C++ workload) and CMake 3.20+.

1. Download the **Premiere Pro C++ SDK** from the Adobe Developer site (sign-in required). Extract it so that `sdk/Examples/Headers/PrSDKTransmit.h` exists. `sdk/` is git-ignored because the SDK has its own license.
2. Build:
   ```powershell
   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
   cmake --build build --config Release
   ```
   Without the SDK, only the core and the test app are built.

## Try it without Premiere

```powershell
.\build\Release\s2p_testsource.exe
```
Open the printed `http://192.168.x.x:8765/` address on your phone. The phone must be on the same network. The first time, allow the app through Windows Firewall on **private** networks.

## Install into Premiere

1. Double-click `dist\ScreenToPhone\Install.cmd` and click **Yes** when Windows asks for admin permission. It waits for Premiere to close if it is open. `dist\ScreenToPhone.zip` is the same folder, ready to copy to another PC. `Uninstall.cmd` removes it.
2. In Premiere: **Preferences → Playback → Video Device**, tick **ScreenToPhone (Wi‑Fi monitor)**. The **Setup** button shows the phone URL and copies it to the clipboard.
3. Open the URL on your phone, then play or scrub the timeline.

Settings are in `%APPDATA%\ScreenToPhone\settings.ini`: `port`, `maxWidth`, `quality`, and `invert` (orientation is detected automatically; set `invert = 1` only if the picture is still upside down). Restart Premiere after editing them.

## Endpoints

- `/`: viewer page
- `/ws`: WebSocket; each binary message is one JPEG frame
- `/snapshot.jpg`: latest frame
- `/status`: `{"frames":N,"clients":N}`

## Roadmap

- [x] JPEG over WebSocket (first version)
- [x] Verify the plugin against the SDK 27.0 headers and Transmitter sample
- [ ] First run inside Premiere
- [ ] QR code in the setup dialog
- [ ] Audio
- [ ] Hardware H.264 over WebRTC for lower bandwidth and latency
