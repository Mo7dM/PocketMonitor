// Feeds synthetic 1920x1080 frames into StreamCore so the phone viewer can be
// tested without Premiere. Usage: s2p_testsource [port] [seconds]  (0 = run forever)
#include "s2p/StreamCore.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    s2p::StreamConfig cfg;
    if (argc > 1) {
        const int p = std::atoi(argv[1]);
        if (p < 1 || p > 65535) { std::fprintf(stderr, "invalid port %s\n", argv[1]); return 1; }
        cfg.port = static_cast<uint16_t>(p);
    }
    const int seconds = argc > 2 ? std::atoi(argv[2]) : 0;

    s2p::StreamCore core(cfg);
    if (!core.start()) {
        std::fprintf(stderr, "start failed: %s\n", core.lastError().c_str());
        return 1;
    }
    std::printf("Streaming test pattern. Open on your phone:\n");
    const auto urls = core.viewerUrls();
    for (const auto& u : urls) std::printf("  %s\n", u.c_str());
    if (!urls.empty()) {
        const std::string& u = urls.front();
        std::printf("  http://localhost:%u%s (this PC)\n", core.port(), u.substr(u.find('/', 7)).c_str());
    }
    std::fflush(stdout);

    const int W = 1920, H = 1080;
    // Stored bottom-up like Premiere's BGRA frames, to exercise the flip path.
    std::vector<uint8_t> frame(static_cast<size_t>(W) * H * 4);
    const auto t0 = std::chrono::steady_clock::now();
    auto next = t0;
    for (int n = 0;; ++n) {
        const double t = n / 30.0;
        const int barX = static_cast<int>((std::sin(t * 1.5) * 0.5 + 0.5) * (W - 200));
        for (int y = 0; y < H; ++y) {
            const int py = H - 1 - y; // picture row for memory row y
            uint8_t* row = frame.data() + static_cast<size_t>(y) * W * 4;
            for (int x = 0; x < W; ++x) {
                uint8_t* p = row + x * 4;
                const int bar = x * 7 / W; // classic 7 colour bars in the top 2/3
                if (py < H * 2 / 3) {
                    static const uint8_t bars[7][3] = {{192,192,192},{0,192,192},{192,192,0},{0,192,0},{192,0,192},{0,0,192},{192,0,0}};
                    p[0] = bars[bar][0]; p[1] = bars[bar][1]; p[2] = bars[bar][2];
                } else {
                    const uint8_t g = static_cast<uint8_t>(x * 255 / W);
                    p[0] = p[1] = p[2] = g;
                }
                if (x >= barX && x < barX + 200 && py >= H / 3 && py < H / 3 + 200) { p[0] = 255; p[1] = 255; p[2] = 255; }
                if (py < 40) { p[0] = 0; p[1] = 0; p[2] = 255; } // red strip marks the TOP
                p[3] = 255;
            }
        }
        core.submitFrameBGRA(frame.data(), W, H, W * 4, /*flipVertical=*/true);

        if (n % 30 == 0) {
            std::printf("frame %d, clients %d%s%s\n", n, core.clientCount(),
                        core.lastError().empty() ? "" : ", error: ", core.lastError().c_str());
            std::fflush(stdout);
        }
        next += std::chrono::microseconds(33333);
        std::this_thread::sleep_until(next);
        if (seconds > 0 && std::chrono::steady_clock::now() - t0 > std::chrono::seconds(seconds)) break;
    }
    core.stop();
    return 0;
}
