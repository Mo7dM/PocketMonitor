// ScreenToPhone - Premiere Pro Transmit plugin.
//
// Premiere pushes every Program Monitor frame (playback and scrubbing) to
// PushVideo(). We hand the pixels to StreamCore, which encodes and streams
// them to phones on the local network. Select it in
// Preferences > Playback > Video Device.
//
// Written against the Transmit API as documented in the Premiere Pro C++ SDK
// (PrSDKTransmit.h). Anything marked "SDK-CHECK" should be compared with the
// SDK's own Transmitter sample the first time this is compiled.

#include "PrSDKTransmit.h"
#include "PrSDKPPixSuite.h"
#include "SPBasic.h"

#include "Settings.h"
#include "s2p/StreamCore.h"

#include <windows.h>

#include <cstring>
#include <memory>
#include <string>

namespace {

// Fixed identity so Premiere remembers the user's selection across launches.
// {6C1E2A57-3B0D-4F7E-9A51-53325050484E}
const unsigned char kPluginGuid[16] = {0x6C, 0x1E, 0x2A, 0x57, 0x3B, 0x0D, 0x4F, 0x7E,
                                       0x9A, 0x51, 0x53, 0x32, 0x50, 0x50, 0x48, 0x4E};
const char16_t kDisplayName[] = u"ScreenToPhone (Wi-Fi monitor)";

struct PluginState {
    s2p::PluginSettings settings;
    std::unique_ptr<s2p::StreamCore> core;
    SPBasicSuite* basic = nullptr;
    PrSDKPPixSuite* ppix = nullptr;
    bool videoActive = false;
};

PluginState* stateOf(const tmStdParms* p) { return static_cast<PluginState*>(p->ioPrivatePluginData); }

// --------------------------------------------------------------- lifecycle

tmResult Startup(tmStdParms* ioStdParms, tmPluginInfo* outInfo) {
    auto* st = new PluginState();
    st->settings.load();

    // SDK-CHECK: SPBasic is reached through utilFuncs in every SDK sample.
    st->basic = ioStdParms->piSuites->utilFuncs->getSPBasicSuite();
    if (st->basic) {
        st->basic->AcquireSuite(kPrSDKPPixSuite, kPrSDKPPixSuiteVersion,
                                reinterpret_cast<const void**>(&st->ppix));
    }

    s2p::StreamConfig cfg;
    cfg.port = static_cast<uint16_t>(st->settings.port);
    cfg.maxWidth = st->settings.maxWidth;
    cfg.jpegQuality = st->settings.jpegQuality;
    st->core = std::make_unique<s2p::StreamCore>(cfg);
    // Server runs for the plugin's lifetime so the phone stays connected while
    // Premiere toggles activation (e.g. when switching apps). If the port is
    // taken (After Effects / Media Encoder also load transmitters) we just
    // report it in the setup dialog.
    st->core->start();

    ioStdParms->ioPrivatePluginData = st;

    static_assert(sizeof(outInfo->outIdentifier) == sizeof(kPluginGuid), "prPluginID is expected to be a 16-byte GUID");
    std::memcpy(&outInfo->outIdentifier, kPluginGuid, sizeof(kPluginGuid));
    outInfo->outPriority = 0;
    outInfo->outAudioAvailable = kPrFalse;
    outInfo->outAudioDefaultEnabled = kPrFalse;
    outInfo->outClockAvailable = kPrFalse; // Premiere keeps its own clock
    outInfo->outVideoAvailable = kPrTrue;
    outInfo->outVideoDefaultEnabled = kPrFalse;
    outInfo->outHideInUI = kPrFalse;
    outInfo->outHasSetup = kPrTrue;
    outInfo->outInterfaceVersion = tmInterfaceVersion;
    size_t i = 0;
    for (; kDisplayName[i] && i < 255; ++i) outInfo->outDisplayName[i] = static_cast<prUTF16Char>(kDisplayName[i]);
    outInfo->outDisplayName[i] = 0;
    return tmResult_Success;
}

tmResult Shutdown(tmStdParms* ioStdParms) {
    if (auto* st = stateOf(ioStdParms)) {
        if (st->core) st->core->stop();
        if (st->basic && st->ppix) st->basic->ReleaseSuite(kPrSDKPPixSuite, kPrSDKPPixSuiteVersion);
        delete st;
        ioStdParms->ioPrivatePluginData = nullptr;
    }
    return tmResult_Success;
}

tmResult SetupDialog(tmStdParms* ioStdParms, prParentWnd inParent) {
    auto* st = stateOf(ioStdParms);
    std::wstring msg;
    if (st && st->core && st->core->running()) {
        msg = L"Open this on your phone (same Wi-Fi network):\n\n";
        const auto urls = st->core->viewerUrls();
        for (const auto& u : urls) msg += L"    " + std::wstring(u.begin(), u.end()) + L"\n";
        if (!urls.empty()) {
            // Put the best URL on the clipboard for convenience.
            const std::wstring best(urls[0].begin(), urls[0].end());
            if (OpenClipboard(static_cast<HWND>(inParent))) {
                EmptyClipboard();
                const size_t bytes = (best.size() + 1) * sizeof(wchar_t);
                if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                    std::memcpy(GlobalLock(h), best.c_str(), bytes);
                    GlobalUnlock(h);
                    if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
                }
                CloseClipboard();
                msg += L"\n(The first address was copied to the clipboard.)\n";
            }
        }
        msg += L"\nPhones connected: " + std::to_wstring(st->core->clientCount());
    } else {
        const std::string err = st && st->core ? st->core->lastError() : "not started";
        msg = L"The streaming server is not running:\n" + std::wstring(err.begin(), err.end()) +
              L"\n\nAnother Adobe app may be using the port. Change it in the settings file.";
    }
    msg += L"\n\nSettings file:\n" + s2p::PluginSettings::path();
    MessageBoxW(static_cast<HWND>(inParent), msg.c_str(), L"ScreenToPhone", MB_OK | MB_ICONINFORMATION);
    return tmResult_Success;
}

tmResult NeedsReset(const tmStdParms*, prBool* outResetModule) {
    *outResetModule = kPrFalse;
    return tmResult_Success;
}

// --------------------------------------------------------------- instances

tmResult CreateInstance(const tmStdParms*, tmInstance* ioInstance) {
    ioInstance->ioPrivateInstanceData = nullptr;
    return tmResult_Success;
}

tmResult DisposeInstance(const tmStdParms*, tmInstance* ioInstance) {
    ioInstance->ioPrivateInstanceData = nullptr;
    return tmResult_Success;
}

tmResult QueryVideoMode(const tmStdParms*, const tmInstance*, csSDK_int32 inQueryIterationIndex,
                        tmVideoMode* outMode) {
    if (inQueryIterationIndex != 0) return tmResult_ErrorUnknown; // SDK-CHECK: end-of-iteration result
    outMode->outWidth = 0;   // any size: we downscale ourselves
    outMode->outHeight = 0;
    outMode->outPARNum = 0;
    outMode->outPARDen = 0;
    outMode->outFieldType = prFieldsAny;
    outMode->outPixelFormat = PrPixelFormat_BGRA_4444_8u;
    outMode->outStreamLabel = 0;
    outMode->outLatency = 0;
    return tmResult_Success;
}

tmResult ActivateDeactivate(const tmStdParms* inStdParms, const tmInstance*, PrActivationEvent,
                            prBool, prBool inVideoActive) {
    if (auto* st = stateOf(inStdParms)) st->videoActive = inVideoActive != kPrFalse;
    return tmResult_Success;
}

tmResult PushVideo(const tmStdParms* inStdParms, const tmInstance*, const tmPushVideo* inPush) {
    auto* st = stateOf(inStdParms);
    for (csSDK_size_t i = 0; i < inPush->inFrameCount; ++i) {
        PPixHand frame = inPush->inFrames[i].inFrame;
        if (!frame) continue;
        if (st && st->ppix && st->core && st->core->running() && st->core->clientCount() > 0) {
            PrPixelFormat fmt = PrPixelFormat_Invalid;
            char* pixels = nullptr;
            prRect bounds{};
            csSDK_int32 rowBytes = 0;
            st->ppix->GetPixelFormat(frame, &fmt);
            if (fmt == PrPixelFormat_BGRA_4444_8u &&
                st->ppix->GetPixels(frame, PrPPixBufferAccess_ReadOnly, &pixels) == suiteError_NoError &&
                st->ppix->GetBounds(frame, &bounds) == suiteError_NoError &&
                st->ppix->GetRowBytes(frame, &rowBytes) == suiteError_NoError && pixels) {
                const int w = bounds.right - bounds.left;
                const int h = bounds.bottom - bounds.top;
                st->core->submitFrameBGRA(reinterpret_cast<const uint8_t*>(pixels), w, h, rowBytes,
                                          st->settings.flip);
            }
        }
        // "The transmitter is responsible for disposing of all passed in PPixes."
        if (st && st->ppix) st->ppix->Dispose(frame);
    }
    return tmResult_Success;
}

} // namespace

// SDK-CHECK: exported entry point name/signature (tmEntryFunc in PrSDKTransmit.h).
extern "C" __declspec(dllexport) tmResult xTransmitPluginEntry(csSDK_int32 inInterfaceVersion, prBool inLoadModule,
                                                               piSuitesPtr, tmModule* outModule) {
    (void)inInterfaceVersion;
    if (!inLoadModule) return tmResult_Success; // unload: nothing global to free
    std::memset(outModule, 0, sizeof(*outModule)); // unsupported calls must be 0
    outModule->Startup = Startup;
    outModule->Shutdown = Shutdown;
    outModule->SetupDialog = SetupDialog;
    outModule->NeedsReset = NeedsReset;
    outModule->CreateInstance = CreateInstance;
    outModule->DisposeInstance = DisposeInstance;
    outModule->QueryVideoMode = QueryVideoMode;
    outModule->ActivateDeactivate = ActivateDeactivate;
    outModule->PushVideo = PushVideo;
    return tmResult_Success;
}
