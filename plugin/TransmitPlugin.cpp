// PocketMonitor - Premiere Pro Transmit plugin.
//
// Premiere pushes every Program Monitor frame (playback and scrubbing) to
// PushVideo(). We hand the pixels to StreamCore, which encodes and streams
// them to phones on the local network. Select it in
// Preferences > Playback > Video Device.
//
// Structure follows the Transmitter sample in the Premiere Pro C++ SDK 27.0.
// The network server only starts once the user actually enables this device
// (first video activation), so merely having the plug-in installed - or
// After Effects / Media Encoder loading it in the background - opens no port.

#include "PrSDKTransmit.h"
#include "PrSDKPPixSuite.h"
#include "PrSDKImageProcessingSuite.h"
#include "SPBasic.h"

#include "Settings.h"
#include "pmon/StreamCore.h"

#ifdef _WIN32
#include <windows.h>
#else
#include "SetupDialogMac.h"
#endif

#include <cstring>
#include <memory>
#include <string>

namespace {

// Fixed identity so Premiere remembers the user's selection across launches.
// prPluginID holds the GUID as text (char mGUID[37]).
const char kPluginGuid[] = "6C1E2A57-3B0D-4F7E-9A51-53325050484E";
const char16_t kDisplayName[] = u"PocketMonitor (phone over Wi-Fi)";

// Interface version of the host, from the entry point. Fields and functions
// added in version 4 are only touched when the host knows about them.
csSDK_int32 gHostInterfaceVersion = 0;

struct PluginState {
    pmon::PluginSettings settings;
    std::unique_ptr<pmon::StreamCore> core;
    SPBasicSuite* basic = nullptr;
    PrSDKPPixSuite* ppix = nullptr;
    bool videoActive = false;
    // True when BGRA_4444_8u frames are stored bottom row first. The SDK says
    // this is the case today but may change, so we ask the host at startup.
    bool bottomUp = true;
};

PluginState* stateOf(const tmStdParms* p) { return static_cast<PluginState*>(p->ioPrivatePluginData); }

#ifdef _WIN32
std::wstring widen(const std::string& s) { return std::wstring(s.begin(), s.end()); } // ASCII only
#endif

// Starts the server the first time it is needed. Safe to call repeatedly.
void ensureServer(PluginState* st) {
    if (!st || st->core->running()) return;
    st->core->start(); // on failure lastError() is shown in the Setup dialog
}

// --------------------------------------------------------------- lifecycle

tmResult Startup(tmStdParms* ioStdParms, tmPluginInfo* outInfo) {
    auto* st = new PluginState();
    st->settings.load();

    // Same suite acquisition as the SDK Transmitter sample.
    st->basic = ioStdParms->piSuites->utilFuncs->getSPBasicSuite();
    if (st->basic) {
        if (st->basic->AcquireSuite(kPrSDKPPixSuite, kPrSDKPPixSuiteVersion,
                                    const_cast<const void**>(reinterpret_cast<void**>(&st->ppix))) != kSPNoError)
            st->ppix = nullptr;

        PrSDKImageProcessingSuite* ips = nullptr;
        if (st->basic->AcquireSuite(kPrSDKImageProcessingSuite, kPrSDKImageProcessingSuiteVersion,
                                    const_cast<const void**>(reinterpret_cast<void**>(&ips))) == kSPNoError &&
            ips) {
            prBool topLeft = kPrFalse;
            if (ips->FormatIsOriginTopLeft(PrPixelFormat_BGRA_4444_8u, &topLeft) == suiteError_NoError)
                st->bottomUp = topLeft == kPrFalse;
            st->basic->ReleaseSuite(kPrSDKImageProcessingSuite, kPrSDKImageProcessingSuiteVersion);
        }
    }

    pmon::StreamConfig cfg;
    cfg.port = static_cast<uint16_t>(st->settings.port);
    cfg.maxWidth = st->settings.maxWidth;
    cfg.jpegQuality = st->settings.jpegQuality;
    cfg.fixedKey = st->settings.key;
    st->core = std::make_unique<pmon::StreamCore>(cfg); // not started yet: see ensureServer()

    ioStdParms->ioPrivatePluginData = st;

    std::memcpy(outInfo->outIdentifier.mGUID, kPluginGuid, sizeof(kPluginGuid));
    static_assert(sizeof(outInfo->outIdentifier.mGUID) >= sizeof(kPluginGuid), "GUID text does not fit prPluginID");
    outInfo->outPriority = 0;
    outInfo->outAudioAvailable = kPrFalse;
    outInfo->outAudioDefaultEnabled = kPrFalse;
    outInfo->outClockAvailable = kPrFalse; // Premiere keeps its own clock
    // Without the PPix suite we couldn't read frames, so don't offer video at all.
    outInfo->outVideoAvailable = st->ppix ? kPrTrue : kPrFalse;
    outInfo->outVideoDefaultEnabled = kPrFalse;
    outInfo->outHideInUI = kPrFalse;
    outInfo->outHasSetup = kPrTrue;
    outInfo->outInterfaceVersion = tmInterfaceVersion;
    if (gHostInterfaceVersion >= tmInterfaceVersion4) {
        outInfo->outPushAudioAvailable = kPrFalse;
        outInfo->outHasStreaming = kPrFalse; // "streaming" here means the host's own streaming feature
    }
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

#ifdef _WIN32
bool copyToClipboard(HWND owner, const std::wstring& text) {
    if (!OpenClipboard(owner)) return false;
    bool ok = false;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* p = GlobalLock(h)) {
            std::memcpy(p, text.c_str(), bytes);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}

tmResult SetupDialog(tmStdParms* ioStdParms, prParentWnd inParent) {
    auto* st = stateOf(ioStdParms);
    const HWND owner = static_cast<HWND>(inParent);
    if (!st) return tmResult_Success;

    // Opening Setup means the user wants to connect now.
    ensureServer(st);

    if (!st->core->running()) {
        const std::wstring msg = L"The streaming server could not start:\n" + widen(st->core->lastError()) +
                                 L"\n\nYou can change the port in the settings file:\n" + pmon::PluginSettings::path();
        MessageBoxW(owner, msg.c_str(), L"PocketMonitor", MB_OK | MB_ICONWARNING);
        return tmResult_Success;
    }

    const auto urls = st->core->viewerUrls();
    std::wstring msg = L"Open this address on your phone (same Wi-Fi as this PC):\n\n";
    if (urls.empty()) {
        msg += L"    (no network connection found)\n";
    } else {
        msg += L"    " + widen(urls[0]) + L"\n";
        if (urls.size() > 1) {
            msg += L"\nIf that doesn't load, try:\n";
            for (size_t i = 1; i < urls.size() && i < 4; ++i) msg += L"    " + widen(urls[i]) + L"\n";
        }
    }
    msg += L"\nThe address stays the same, so you can bookmark it. Its password (key=) is in the settings file.";
    msg += L"\nPhones connected: " + std::to_wstring(st->core->clientCount());
    msg += L"\nSettings file: " + pmon::PluginSettings::path();
    if (!urls.empty()) {
        msg += L"\n\nCopy the first address to the clipboard?";
        if (MessageBoxW(owner, msg.c_str(), L"PocketMonitor", MB_YESNO | MB_ICONINFORMATION) == IDYES)
            copyToClipboard(owner, widen(urls[0]));
    } else {
        MessageBoxW(owner, msg.c_str(), L"PocketMonitor", MB_OK | MB_ICONINFORMATION);
    }
    return tmResult_Success;
}
#else
tmResult SetupDialog(tmStdParms* ioStdParms, prParentWnd) {
    auto* st = stateOf(ioStdParms);
    if (!st) return tmResult_Success;

    // Opening Setup means the user wants to connect now.
    ensureServer(st);
    pmon::showSetupDialog(*st->core, pmon::PluginSettings::path());
    return tmResult_Success;
}
#endif

tmResult NeedsReset(const tmStdParms*, prBool* outResetModule) {
    *outResetModule = kPrFalse;
    return tmResult_Success;
}

// --------------------------------------------------------------- instances

tmResult CreateInstance(const tmStdParms*, tmInstance* ioInstance) {
    ioInstance->ioPrivateInstanceData = nullptr; // all state is per plug-in
    return tmResult_Success;
}

tmResult DisposeInstance(const tmStdParms*, tmInstance* ioInstance) {
    ioInstance->ioPrivateInstanceData = nullptr;
    return tmResult_Success;
}

// One mode only: returning tmResult_Success (not ContinueIterate) ends the query.
tmResult QueryVideoMode(const tmStdParms*, const tmInstance*, csSDK_int32, tmVideoMode* outMode) {
    outMode->outWidth = 0;   // any size: we downscale ourselves
    outMode->outHeight = 0;
    outMode->outPARNum = 0;
    outMode->outPARDen = 0;
    outMode->outFieldType = prFieldsAny;
    outMode->outPixelFormat = PrPixelFormat_BGRA_4444_8u;
    outMode->outStreamLabel = PrSDKString{}; // {0} = normal stream
    outMode->outLatency = 0;                 // no clock, no preroll: show frames as they come
    return tmResult_Success;
}

tmResult ActivateDeactivate(const tmStdParms* inStdParms, const tmInstance*, PrActivationEvent,
                            prBool, prBool inVideoActive) {
    auto* st = stateOf(inStdParms);
    if (!st) return tmResult_Success;
    st->videoActive = inVideoActive != kPrFalse;
    // Deactivation also happens when Premiere loses focus, so the server keeps
    // running (phones stay connected) until the plug-in shuts down.
    if (st->videoActive) ensureServer(st);
    return tmResult_Success;
}

tmResult PushVideo(const tmStdParms* inStdParms, const tmInstance*, const tmPushVideo* inPush) {
    auto* st = stateOf(inStdParms);
    for (csSDK_size_t i = 0; i < inPush->inFrameCount; ++i) {
        PPixHand frame = inPush->inFrames[i].inFrame;
        if (!frame) continue;
        if (st && st->ppix && st->videoActive && st->core->running()) {
            PrPixelFormat fmt = PrPixelFormat_Invalid;
            char* pixels = nullptr;
            prRect bounds{};
            csSDK_int32 rowBytes = 0;
            st->ppix->GetPixelFormat(frame, &fmt);
            if (fmt == PrPixelFormat_BGRA_4444_8u &&
                st->ppix->GetPixels(frame, PrPPixBufferAccess_ReadOnly, &pixels) == suiteError_NoError &&
                st->ppix->GetBounds(frame, &bounds) == suiteError_NoError &&
                st->ppix->GetRowBytes(frame, &rowBytes) == suiteError_NoError && pixels) {
                // StreamCore validates width/height/rowBytes before reading anything.
                st->core->submitFrameBGRA(reinterpret_cast<const uint8_t*>(pixels),
                                          bounds.right - bounds.left, bounds.bottom - bounds.top, rowBytes,
                                          st->bottomUp != st->settings.invert);
            }
        }
        // "The transmitter is responsible for disposing of all passed in PPixes."
        if (st && st->ppix) st->ppix->Dispose(frame);
    }
    return tmResult_Success;
}

// ------------------------------------------------- unsupported calls (stubs)
// The SDK allows null for unsupported calls, but the sample fills every slot;
// harmless stubs guarantee the host never jumps through a null pointer.

tmResult QueryAudioMode(const tmStdParms*, const tmInstance*, csSDK_int32, tmAudioMode*) {
    return tmResult_ErrorUnsupported;
}
tmResult StartPlaybackClock(const tmStdParms*, const tmInstance*, const tmPlaybackClock*) {
    return tmResult_ErrorUnsupported;
}
tmResult StopPlaybackClock(const tmStdParms*, const tmInstance*) { return tmResult_Success; }
tmResult StartPushAudio(const tmStdParms*, const tmInstance*, PrTime, float, PrTime, PrTime, prBool, prBool,
                        csSDK_uint32* outSamplesPerFrame) {
    if (outSamplesPerFrame) *outSamplesPerFrame = 0;
    return tmResult_ErrorUnsupported;
}
tmResult PushAudio(const tmStdParms*, const tmInstance*, const tmPushAudio*) { return tmResult_ErrorUnsupported; }
tmResult StopPushAudio(const tmStdParms*, const tmInstance*) { return tmResult_Success; }
tmResult SetStreamingStateChangedCallback(const tmStdParms*, void*, tmStreamingStateChangedCallback) {
    return tmResult_Success;
}
tmResult EnableStreaming(const tmStdParms*, prBool) { return tmResult_Success; }
tmResult IsStreamingEnabled(const tmStdParms*, prBool* outEnabled) {
    if (outEnabled) *outEnabled = kPrFalse;
    return tmResult_Success;
}
tmResult IsStreamingActive(const tmStdParms*, prBool* outActive) {
    if (outActive) *outActive = kPrFalse;
    return tmResult_Success;
}

} // namespace

// Premiere looks this export up by name (tmEntryPointName in PrSDKTransmit.h).
extern "C" DllExport PREMPLUGENTRY xTransmitEntry(csSDK_int32 inInterfaceVersion, prBool inLoadModule, piSuitesPtr,
                                                   tmModule* outModule) {
    if (!inLoadModule) return tmResult_Success; // unload: nothing global to free
    gHostInterfaceVersion = inInterfaceVersion;

    // Base (version 1-3) functions: present in every host.
    outModule->Startup = Startup;
    outModule->Shutdown = Shutdown;
    outModule->SetupDialog = SetupDialog;
    outModule->NeedsReset = NeedsReset;
    outModule->CreateInstance = CreateInstance;
    outModule->DisposeInstance = DisposeInstance;
    outModule->QueryAudioMode = QueryAudioMode;
    outModule->QueryVideoMode = QueryVideoMode;
    outModule->ActivateDeactivate = ActivateDeactivate;
    outModule->StartPlaybackClock = StartPlaybackClock;
    outModule->StopPlaybackClock = StopPlaybackClock;
    outModule->PushVideo = PushVideo;

    // Version 4 functions: an older host's tmModule ends before these.
    if (inInterfaceVersion >= tmInterfaceVersion4) {
        outModule->StartPushAudio = StartPushAudio;
        outModule->PushAudio = PushAudio;
        outModule->StopPushAudio = StopPushAudio;
        outModule->SetStreamingStateChangedCallback = SetStreamingStateChangedCallback;
        outModule->EnableStreaming = EnableStreaming;
        outModule->IsStreamingEnabled = IsStreamingEnabled;
        outModule->IsStreamingActive = IsStreamingActive;
    }
    return tmResult_Success;
}
