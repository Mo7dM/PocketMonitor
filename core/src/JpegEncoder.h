// BGRA -> (downscaled) BGR24 -> JPEG using Windows Imaging Component.
// Not thread-safe: create and use one instance per thread (it owns COM state).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct IWICImagingFactory;

namespace pmon::detail {

class JpegEncoder {
public:
    JpegEncoder();
    ~JpegEncoder();

    bool ok() const { return factory_ != nullptr; }

    // src: top-down BGRA rows, srcStride bytes apart (positive).
    // Output is scaled so width <= maxWidth, keeping aspect ratio.
    bool encode(const uint8_t* src, int width, int height, int srcStride,
                int maxWidth, int quality, std::vector<uint8_t>& out);

    std::string lastError;

private:
    IWICImagingFactory* factory_ = nullptr;
    bool comInit_ = false;
    std::vector<uint8_t> scaled_;
};

} // namespace pmon::detail
