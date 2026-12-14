#include "JpegEncoder.h"

#include <windows.h>
#include <objidl.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pmon::detail {

namespace {
template <typename T> void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

std::string hrText(const char* what, HRESULT hr) {
    char buf[96];
    snprintf(buf, sizeof(buf), "%s failed (hr=0x%08lX)", what, static_cast<unsigned long>(hr));
    return buf;
}

// Box-filter downscale BGRA -> BGR24 (also used at 1:1 to just drop alpha).
void scaleToBgr24(const uint8_t* src, int sw, int sh, int sstride,
                  uint8_t* dst, int dw, int dh) {
    const int dstride = dw * 3;
    if (sw == dw && sh == dh) {
        for (int y = 0; y < sh; ++y) {
            const uint8_t* s = src + static_cast<size_t>(y) * sstride;
            uint8_t* d = dst + static_cast<size_t>(y) * dstride;
            for (int x = 0; x < sw; ++x, s += 4, d += 3) { d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; }
        }
        return;
    }
    std::vector<int> x0(dw), x1(dw);
    for (int x = 0; x < dw; ++x) {
        x0[x] = static_cast<int>(static_cast<int64_t>(x) * sw / dw);
        x1[x] = std::max(x0[x] + 1, static_cast<int>(static_cast<int64_t>(x + 1) * sw / dw));
    }
    std::vector<uint32_t> acc(static_cast<size_t>(dw) * 3);
    for (int y = 0; y < dh; ++y) {
        const int y0 = static_cast<int>(static_cast<int64_t>(y) * sh / dh);
        const int y1 = std::max(y0 + 1, static_cast<int>(static_cast<int64_t>(y + 1) * sh / dh));
        std::fill(acc.begin(), acc.end(), 0u);
        for (int sy = y0; sy < y1; ++sy) {
            const uint8_t* row = src + static_cast<size_t>(sy) * sstride;
            for (int x = 0; x < dw; ++x) {
                uint32_t b = 0, g = 0, r = 0;
                for (int sx = x0[x]; sx < x1[x]; ++sx) {
                    const uint8_t* p = row + sx * 4;
                    b += p[0]; g += p[1]; r += p[2];
                }
                acc[x * 3] += b; acc[x * 3 + 1] += g; acc[x * 3 + 2] += r;
            }
        }
        uint8_t* d = dst + static_cast<size_t>(y) * dstride;
        const int rows = y1 - y0;
        for (int x = 0; x < dw; ++x) {
            const uint32_t n = static_cast<uint32_t>(rows * (x1[x] - x0[x]));
            d[x * 3]     = static_cast<uint8_t>(acc[x * 3] / n);
            d[x * 3 + 1] = static_cast<uint8_t>(acc[x * 3 + 1] / n);
            d[x * 3 + 2] = static_cast<uint8_t>(acc[x * 3 + 2] / n);
        }
    }
}
} // namespace

JpegEncoder::JpegEncoder() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    comInit_ = SUCCEEDED(hr); // S_FALSE also counts; RPC_E_CHANGED_MODE means already STA, still usable
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(&factory_));
    if (FAILED(hr)) { factory_ = nullptr; lastError = hrText("CoCreateInstance(WIC)", hr); }
}

JpegEncoder::~JpegEncoder() {
    safeRelease(factory_);
    if (comInit_) CoUninitialize();
}

bool JpegEncoder::encode(const uint8_t* src, int width, int height, int srcStride,
                         int maxWidth, int quality, std::vector<uint8_t>& out) {
    if (!factory_ || width <= 0 || height <= 0) return false;

    int dw = width, dh = height;
    if (maxWidth > 0 && width > maxWidth) {
        dw = maxWidth;
        dh = std::max(1, static_cast<int>(static_cast<int64_t>(height) * maxWidth / width));
    }
    dw &= ~1; dh &= ~1; // even dimensions keep chroma subsampling clean
    if (dw <= 0 || dh <= 0) { lastError = "frame too small to encode"; return false; }

    scaled_.resize(static_cast<size_t>(dw) * dh * 3);
    scaleToBgr24(src, width, height, srcStride, scaled_.data(), dw, dh);

    IStream* mem = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* props = nullptr;
    bool okResult = false;

    HRESULT hr = CreateStreamOnHGlobal(nullptr, TRUE, &mem);
    if (FAILED(hr)) { lastError = hrText("CreateStreamOnHGlobal", hr); goto done; }
    hr = factory_->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &enc);
    if (FAILED(hr)) { lastError = hrText("CreateEncoder", hr); goto done; }
    hr = enc->Initialize(mem, WICBitmapEncoderNoCache);
    if (FAILED(hr)) { lastError = hrText("Encoder Initialize", hr); goto done; }
    hr = enc->CreateNewFrame(&frame, &props);
    if (FAILED(hr)) { lastError = hrText("CreateNewFrame", hr); goto done; }
    {
        PROPBAG2 opt{};
        opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_R4;
        v.fltVal = std::clamp(quality, 1, 100) / 100.0f;
        props->Write(1, &opt, &v);
    }
    hr = frame->Initialize(props);
    if (FAILED(hr)) { lastError = hrText("Frame Initialize", hr); goto done; }
    hr = frame->SetSize(static_cast<UINT>(dw), static_cast<UINT>(dh));
    if (FAILED(hr)) { lastError = hrText("SetSize", hr); goto done; }
    {
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        hr = frame->SetPixelFormat(&fmt);
        if (FAILED(hr) || fmt != GUID_WICPixelFormat24bppBGR) {
            lastError = "JPEG encoder rejected 24bpp BGR";
            goto done;
        }
    }
    hr = frame->WritePixels(static_cast<UINT>(dh), static_cast<UINT>(dw * 3),
                            static_cast<UINT>(scaled_.size()), scaled_.data());
    if (FAILED(hr)) { lastError = hrText("WritePixels", hr); goto done; }
    hr = frame->Commit();
    if (FAILED(hr)) { lastError = hrText("Frame Commit", hr); goto done; }
    hr = enc->Commit();
    if (FAILED(hr)) { lastError = hrText("Encoder Commit", hr); goto done; }
    {
        HGLOBAL hg = nullptr;
        STATSTG st{};
        if (FAILED(GetHGlobalFromStream(mem, &hg)) || FAILED(mem->Stat(&st, STATFLAG_NONAME))) {
            lastError = "reading JPEG stream failed";
            goto done;
        }
        const size_t size = static_cast<size_t>(st.cbSize.QuadPart);
        const void* p = GlobalLock(hg);
        if (!p) { lastError = "GlobalLock failed"; goto done; }
        out.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + size);
        GlobalUnlock(hg);
        okResult = true;
    }

done:
    safeRelease(props);
    safeRelease(frame);
    safeRelease(enc);
    safeRelease(mem);
    return okResult;
}

} // namespace pmon::detail
