# PocketMonitor

A free plugin for **Adobe Premiere Pro** (Windows) that lets you watch the Program Monitor live on your phone over Wi‑Fi. Nothing to install on the phone: it just opens a web page.

```
Premiere (Transmit plugin) -> downscale + JPEG (WIC) -> WebSocket -> phone browser
```

> **Status: early / experimental (v0.1.1).** The plugin is tested against the Premiere Pro SDK with an automated host simulation, but has seen little real-world use yet. Bug reports are welcome.

> Not affiliated with, endorsed or sponsored by Adobe. Adobe and Premiere Pro are trademarks of Adobe Inc.

## Install (users)

1. Download `PocketMonitor-<version>.zip` from the **Releases** page of this repository.
2. Right-click the zip, choose **Extract All…**, then open the extracted folder.
3. Double-click **`Install.cmd`** and click **Yes** when Windows asks for administrator permission. It waits for Premiere Pro to close if it is open.
4. In Premiere Pro: **Edit → Preferences → Playback**. Under **Video Device**, tick **PocketMonitor (phone over Wi‑Fi)** and click **Setup**.
5. Open the address shown on your phone. The phone must be on the same Wi‑Fi as the PC. Then play or scrub the timeline.

To remove it, double-click **`Uninstall.cmd`**.

Notes:
- **Requirements:** Windows 10/11 x64 and a Premiere Pro version supporting Transmit interface v4. The plugin is built with SDK 27.0 (Premiere Pro 2027).
- **Unsigned files:** the files are not code-signed, so Windows SmartScreen may warn. Choose **More info → Run anyway**.
- **Firewall:** when Windows Firewall asks about Premiere Pro, allow **Private networks** only.

## Security and privacy

- The server only starts after you enable the device in Premiere's Playback preferences.
- Every address contains a short password (`?k=…`, 6 easy-to-type characters). It is created once and saved in the settings file, so the address stays the same and you can bookmark it on your phone. Requests without it are refused.
- After 10 wrong passwords within a minute, that device is blocked for the rest of the minute. This makes guessing impractical even though the password is short.
- To change the password, edit `key` in the settings file, or delete that line to get a new random one. Phones then need the new address.
- Requests are also refused when they come through another website: the Host must be an IP address, and the WebSocket Origin must match.
- The stream is plain HTTP on your local network, not encrypted. Anyone who has the full address and is on the same network can watch. Don't share the address, and use it on networks you trust.
- Nothing is sent to the internet.

## Settings

Settings are in `%APPDATA%\PocketMonitor\settings.ini`. Restart Premiere Pro after editing it.

| Key | Default | Meaning |
|---|---|---|
| `port` | 8765 | First port to try (1024–65535). If it's busy, the next 9 are tried. |
| `maxWidth` | 1920 | Frames are scaled down to this width (320–3840). |
| `quality` | 75 | JPEG quality (10–100). |
| `invert` | 0 | Orientation is detected automatically. Set 1 only if the picture is upside down. |
| `key` | random | Password in the phone address: 6–64 letters, digits, `-`, `_` or `.`. Delete the line to get a new random one. |

## Build from source (developers)

Requirements: Visual Studio 2022 (C++ workload), CMake 3.20+ and the Adobe Premiere Pro C++ SDK.

1. Sign in at [developer.adobe.com/console](https://developer.adobe.com/console) → **Downloads** → **Premiere Pro** and download the Windows **Premiere Plugin SDK**. The SDK is not included in this repository and is licensed separately by Adobe.
2. Extract it into `sdk/` so that `sdk/Examples/Headers/PrSDKTransmit.h` exists. `sdk/` is git-ignored.
3. Build, test and package:
   ```powershell
   cmake -S . -B build -G "Visual Studio 17 2022" -A x64
   cmake --build build --config Release
   ctest --test-dir build -C Release --output-on-failure
   cmake --build build --config Release --target dist
   ```
   The last step creates `build\dist\PocketMonitor\` (run `Install.cmd` from there) and `build\dist\PocketMonitor-<version>.zip`.

Without the SDK, only the streaming core and the test app are built.

### Try it without Premiere

```powershell
.\build\Release\pmon_testsource.exe
```
This streams a moving test pattern. Open one of the printed addresses on your phone. The test app makes a new random key every time it starts.

Note: `ctest` loads the plugin like Premiere does, so it creates `%APPDATA%\PocketMonitor\settings.ini` if it doesn't exist yet.

### Layout

| Path | What |
|---|---|
| `core/` | Streaming engine: frame intake, JPEG encoding, HTTP + WebSocket server. Doesn't depend on Adobe. |
| `web/index.html` | Phone viewer page, embedded into the binary at build time. |
| `plugin/` | Premiere Pro Transmit plugin (`PocketMonitor.prm`). |
| `test/TestSource.cpp` | Test-pattern streamer, no Premiere needed. |
| `test/PluginHostTest.cpp` | Loads the `.prm` with fake host suites and checks its whole lifecycle. |
| `scripts/` | Double-click installer (`Install.cmd`, `Uninstall.cmd`, `installer.ps1`). |

### Endpoints

All of these require `?k=<key>`. After 10 wrong keys in a minute, a device gets `429 Too Many Requests` until the minute is over.

- `/`: viewer page
- `/ws`: WebSocket; each binary message is one JPEG frame
- `/snapshot.jpg`: latest frame
- `/status`: `{"frames":N,"clients":N}`

## Roadmap

- [x] JPEG over WebSocket
- [x] Verified against the SDK 27.0 headers and Transmitter sample, plus automated host test
- [ ] Confirm in real Premiere Pro sessions (HDR / 10-bit sequences, multiple monitors)
- [ ] QR code in the Setup dialog
- [ ] Audio
- [ ] Hardware H.264 over WebRTC for lower bandwidth and latency

## License

[MIT](LICENSE). This covers only the code in this repository. The Adobe Premiere Pro SDK is not included and is licensed separately by Adobe.
