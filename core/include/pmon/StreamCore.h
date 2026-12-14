// PocketMonitor streaming core.
// Accepts raw BGRA frames from any source (Premiere Transmit plugin, test app),
// downsizes + JPEG-encodes them on a worker thread and broadcasts them to phone
// browsers over WebSocket. Slow clients drop frames instead of queueing.
//
// Access control: every URL carries a secret key (?k=...), either
// StreamConfig::fixedKey or a random one generated on each start(). Requests
// without it are refused, and a device that sends 10 wrong keys within a
// minute is locked out for the rest of that minute. Also refused: a Host that
// is not an IP address/localhost (DNS rebinding) and WebSocket upgrades whose
// Origin is a different site (cross-site WebSocket hijacking).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pmon {

struct StreamConfig {
    uint16_t port = 8765;      // first port to try
    int portAttempts = 10;     // try port, port+1, ... if busy
    int maxWidth = 1920;       // frames wider than this are downscaled
    int jpegQuality = 75;      // 1..100
    int maxConnections = 8;    // simultaneous HTTP + WebSocket connections
    bool requireKey = true;    // refuse requests without the secret key
    std::string fixedKey;      // 6-64 chars of A-Z a-z 0-9 - _ . ; empty = new random key on every start()
};

class StreamCore {
public:
    explicit StreamCore(const StreamConfig& cfg);
    ~StreamCore();

    StreamCore(const StreamCore&) = delete;
    StreamCore& operator=(const StreamCore&) = delete;

    // Start/stop the network server and encoder thread. Start returns false on
    // failure (no free port, encoder unavailable); see lastError().
    // start() and stop() must not be called concurrently with each other.
    bool start();
    void stop();
    bool running() const;

    // Submit a BGRA 8-bit frame. Copies the pixels and returns immediately.
    // Row y starts at pixels + y * rowBytes (rowBytes may be negative).
    // flipVertical=true means row 0 is the BOTTOM of the picture.
    // Frames are only encoded while a phone is connected; the newest frame is
    // kept so a phone that connects while playback is paused still sees it.
    // Returns false if the frame was rejected (bad size / row stride).
    bool submitFrameBGRA(const uint8_t* pixels, int width, int height,
                         int rowBytes, bool flipVertical);

    // Full URLs (including the secret key) a phone on the same network can
    // open, best guess first, e.g. http://192.168.1.20:8765/?k=1f3a...
    std::vector<std::string> viewerUrls() const;

    uint16_t port() const;     // port actually in use (0 when stopped)
    int clientCount() const;   // connected phones
    std::string lastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pmon
