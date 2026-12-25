// macOS version of JpegEncoder: vImage for scaling, ImageIO for JPEG.
#include "JpegEncoder.h"

#include <Accelerate/Accelerate.h>
#include <Foundation/Foundation.h>
#include <ImageIO/ImageIO.h>

#include <algorithm>

namespace pmon::detail {

JpegEncoder::JpegEncoder() = default;
JpegEncoder::~JpegEncoder() = default;

bool JpegEncoder::encode(const uint8_t* src, int width, int height, int srcStride,
                         int maxWidth, int quality, std::vector<uint8_t>& out) {
    if (width <= 0 || height <= 0) return false;

    int dw = width, dh = height;
    if (maxWidth > 0 && width > maxWidth) {
        dw = maxWidth;
        dh = std::max(1, static_cast<int>(static_cast<int64_t>(height) * maxWidth / width));
    }
    dw &= ~1; dh &= ~1; // even dimensions keep chroma subsampling clean
    if (dw <= 0 || dh <= 0) { lastError = "frame too small to encode"; return false; }

    const uint8_t* pixels = src;
    size_t stride = static_cast<size_t>(srcStride);
    if (dw != width || dh != height) {
        stride = static_cast<size_t>(dw) * 4;
        scaled_.resize(stride * static_cast<size_t>(dh));
        const vImage_Buffer from{const_cast<uint8_t*>(src), static_cast<vImagePixelCount>(height),
                                 static_cast<vImagePixelCount>(width), static_cast<size_t>(srcStride)};
        const vImage_Buffer to{scaled_.data(), static_cast<vImagePixelCount>(dh),
                               static_cast<vImagePixelCount>(dw), stride};
        // Channel order doesn't matter to the scaler.
        if (vImageScale_ARGB8888(&from, &to, nullptr, kvImageNoFlags) != kvImageNoError) {
            lastError = "scaling the frame failed";
            return false;
        }
        pixels = scaled_.data();
    }

    // This runs on a plain thread, which has no autorelease pool of its own.
    @autoreleasepool {
        bool okResult = false;
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB(); // no colour conversion
        CGDataProviderRef data = CGDataProviderCreateWithData(nullptr, pixels, stride * static_cast<size_t>(dh), nullptr);
        CGImageRef image = CGImageCreate(static_cast<size_t>(dw), static_cast<size_t>(dh), 8, 32, stride, rgb,
                                         static_cast<CGBitmapInfo>(kCGBitmapByteOrder32Little) |
                                             static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst), // BGRA, alpha ignored
                                         data, nullptr, false, kCGRenderingIntentDefault);
        CFMutableDataRef jpeg = CFDataCreateMutable(nullptr, 0);
        CGImageDestinationRef dest = CGImageDestinationCreateWithData(jpeg, CFSTR("public.jpeg"), 1, nullptr);
        if (image && dest) {
            NSDictionary* options = @{
                (__bridge NSString*)kCGImageDestinationLossyCompressionQuality : @(std::clamp(quality, 1, 100) / 100.0)
            };
            CGImageDestinationAddImage(dest, image, (__bridge CFDictionaryRef)options);
            okResult = CGImageDestinationFinalize(dest);
        }
        if (okResult) {
            const uint8_t* p = CFDataGetBytePtr(jpeg);
            out.assign(p, p + CFDataGetLength(jpeg));
        } else {
            lastError = "JPEG encoding failed";
        }
        if (dest) CFRelease(dest);
        if (jpeg) CFRelease(jpeg);
        CGImageRelease(image);
        CGDataProviderRelease(data);
        CGColorSpaceRelease(rgb);
        return okResult;
    }
}

} // namespace pmon::detail
