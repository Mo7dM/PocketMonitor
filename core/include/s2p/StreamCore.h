// ScreenToPhone streaming core.
// Accepts raw BGRA frames from any source (Premiere Transmit plugin, test app),
// downsizes + JPEG-encodes them on a worker thread and broadcasts them to phone
// browsers over WebSocket. Slow clients drop frames instead of queueing.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace s2p {

struct StreamConfig {
    uint16_t port = 8765;      // HTTP + WebSocket port
    int maxWidth = 1280;       // frames wider than this are downscaled
    int jpegQuality = 75;      // 1..100
};

class StreamCore {
public:
    explicit StreamCore(const StreamConfig& cfg);
    ~StreamCore();

    StreamCore(const StreamCore&) = delete;
    StreamCore& operator=(const StreamCore&) = delete;

    // Start/stop the network server and encoder thread. Start returns false on
    // failure (e.g. port in use); see lastError().
    bool start();
    void stop();
    bool running() const;

    // Submit a BGRA 8-bit frame. Copies the pixels and returns immediately.
    // Row y starts at pixels + y * rowBytes (rowBytes may be negative).
    // flipVertical=true means row 0 is the BOTTOM of the picture.
    // If the encoder is busy, the previously pending frame is replaced.
    void submitFrameBGRA(const uint8_t* pixels, int width, int height,
                         int rowBytes, bool flipVertical);

    // URLs a phone on the same network can open, e.g. http://192.168.1.20:8765/
    std::vector<std::string> viewerUrls() const;

    int clientCount() const;
    std::string lastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace s2p
