// Loads PocketMonitor.prm the way Premiere does and drives it through its
// lifecycle with fake host suites. Run without Premiere:
//   pmon_pluginhosttest <path-to-PocketMonitor.prm>
// Exit code 0 = all checks passed.
#include "PrSDKTransmit.h"
#include "PrSDKPPixSuite.h"
#include "PrSDKImageProcessingSuite.h"
#include "PrSDKPlugSuites.h"
#include "PrSDKPlugUtilities.h"
#include "SPBasic.h"

#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int gFailures = 0;
#define CHECK(cond, what)                                              \
    do {                                                               \
        const bool ok_ = (cond);                                       \
        std::printf("[%s] %s\n", ok_ ? " ok " : "FAIL", what);         \
        if (!ok_) ++gFailures;                                         \
    } while (0)

// ---- fake frame: 64x36 BGRA, stored bottom-up like Premiere's 4444 formats
constexpr int kW = 64, kH = 36;
std::vector<char> gPixels(kW * kH * 4, 0x40);
int gDisposeCount = 0;
PPixHand const kFakeFrame = reinterpret_cast<PPixHand>(0x1234);

prSuiteError FakeDispose(PPixHand h) { if (h == kFakeFrame) ++gDisposeCount; return suiteError_NoError; }
prSuiteError FakeGetPixels(PPixHand, PrPPixBufferAccess, char** out) { *out = gPixels.data(); return suiteError_NoError; }
prSuiteError FakeGetBounds(PPixHand, prRect* r) { r->left = 0; r->top = 0; r->right = kW; r->bottom = kH; return suiteError_NoError; }
prSuiteError FakeGetRowBytes(PPixHand, csSDK_int32* rb) { *rb = kW * 4; return suiteError_NoError; }
prSuiteError FakeGetPixelFormat(PPixHand, PrPixelFormat* f) { *f = PrPixelFormat_BGRA_4444_8u; return suiteError_NoError; }

prSuiteError FakeIsTopLeft(PrPixelFormat, prBool* topLeft) { *topLeft = kPrFalse; return suiteError_NoError; }

PrSDKPPixSuite gPPix{};
PrSDKImageProcessingSuite gImageProc{};

SPAPI SPErr FakeAcquire(const char* name, int, const void** suite) {
    if (std::strcmp(name, kPrSDKPPixSuite) == 0) { *suite = &gPPix; return kSPNoError; }
    if (std::strcmp(name, kPrSDKImageProcessingSuite) == 0) { *suite = &gImageProc; return kSPNoError; }
    *suite = nullptr;
    return kSPSuiteNotFoundError;
}
SPAPI SPErr FakeRelease(const char*, int) { return kSPNoError; }

SPBasicSuite gBasic{};
SPBasicSuite* FakeGetBasic() { return &gBasic; }

// ---- networking helpers
// Ask Windows which TCP ports *this process* is listening on. Instant (no
// connect attempts, which take ~2 s each on a closed local port) and blind to
// other programs such as a running Premiere Pro.
std::vector<int> ourListeningPorts() {
    std::vector<int> ports;
    DWORD size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<unsigned char> buf(size + 1024);
    size = static_cast<DWORD>(buf.size());
    if (GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return ports;
    const auto* t = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < t->dwNumEntries; ++i)
        if (t->table[i].dwOwningPid == GetCurrentProcessId())
            ports.push_back(ntohs(static_cast<u_short>(t->table[i].dwLocalPort)));
    return ports;
}

int newPortListening() {
    const auto p = ourListeningPorts();
    return p.empty() ? 0 : p.front();
}

bool portStillOpen(int port) {
    for (int p : ourListeningPorts()) if (p == port) return true;
    return false;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s PocketMonitor.prm\n", argv[0]); return 2; }
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);

    gPPix.Dispose = FakeDispose;
    gPPix.GetPixels = FakeGetPixels;
    gPPix.GetBounds = FakeGetBounds;
    gPPix.GetRowBytes = FakeGetRowBytes;
    gPPix.GetPixelFormat = FakeGetPixelFormat;
    gImageProc.FormatIsOriginTopLeft = FakeIsTopLeft;
    gBasic.AcquireSuite = FakeAcquire;
    gBasic.ReleaseSuite = FakeRelease;
    PlugUtilFuncs util{};
    util.getSPBasicSuite = FakeGetBasic;
    piSuites suites{};
    suites.piInterfaceVer = PR_PISUITES_VERSION;
    suites.utilFuncs = &util;

    setvbuf(stdout, nullptr, _IONBF, 0); // show progress even if killed

    HMODULE dll = LoadLibraryA(argv[1]);
    CHECK(dll != nullptr, "plug-in loads");
    if (!dll) return 1;
    auto entry = reinterpret_cast<tmEntryFunc>(GetProcAddress(dll, tmEntryPointName));
    CHECK(entry != nullptr, "exports " tmEntryPointName);
    if (!entry) return 1;

    // An older host (interface 3) must not get version-4 slots written.
    {
        tmModule old{};
        entry(tmInterfaceVersion3, kPrTrue, &suites, &old);
        CHECK(old.PushVideo && old.QueryAudioMode && old.StartPlaybackClock, "v3 host: base functions filled");
        CHECK(!old.StartPushAudio && !old.IsStreamingActive, "v3 host: v4 slots left untouched");
    }

    tmModule m{};
    CHECK(entry(tmInterfaceVersion, kPrTrue, &suites, &m) == tmResult_Success, "entry point succeeds");
    const void* slots[] = {m.Startup, m.Shutdown, m.SetupDialog, m.NeedsReset, m.CreateInstance, m.DisposeInstance,
                           m.QueryAudioMode, m.QueryVideoMode, m.ActivateDeactivate, m.StartPlaybackClock,
                           m.StopPlaybackClock, m.PushVideo, m.StartPushAudio, m.PushAudio, m.StopPushAudio,
                           m.SetStreamingStateChangedCallback, m.EnableStreaming, m.IsStreamingEnabled,
                           m.IsStreamingActive};
    bool allFilled = true;
    for (const void* p : slots) allFilled = allFilled && p != nullptr;
    CHECK(allFilled, "v4 host: no null function pointers");

    tmStdParms sp{};
    sp.piSuites = &suites;
    tmPluginInfo info{};
    std::memset(&info, 0xCD, sizeof(info)); // garbage, like an unzeroed host struct
    CHECK(m.Startup(&sp, &info) == tmResult_Success, "Startup succeeds");
    CHECK(info.outVideoAvailable == kPrTrue && info.outAudioAvailable == kPrFalse, "offers video only");
    CHECK(info.outPushAudioAvailable == kPrFalse && info.outHasStreaming == kPrFalse, "v4 info fields set explicitly");
    CHECK(std::u16string(reinterpret_cast<const char16_t*>(info.outDisplayName)).rfind(u"PocketMonitor", 0) == 0, "display name set");
    CHECK(std::strlen(info.outIdentifier.mGUID) == 36, "plug-in GUID set");

    CHECK(newPortListening() == 0, "no port opened by Startup alone");

    tmInstance inst{};
    CHECK(m.CreateInstance(&sp, &inst) == tmResult_Success, "CreateInstance");
    tmVideoMode vm{};
    CHECK(m.QueryVideoMode(&sp, &inst, 0, &vm) == tmResult_Success && vm.outPixelFormat == PrPixelFormat_BGRA_4444_8u,
          "QueryVideoMode asks for BGRA 8-bit");

    CHECK(m.ActivateDeactivate(&sp, &inst, PrActivationEvent_PlayerActivated, kPrFalse, kPrTrue) == tmResult_Success,
          "ActivateDeactivate(video on)");
    const int port = newPortListening();
    CHECK(port != 0, "server listening after the device is enabled");

    tmLabeledFrame lf{};
    lf.inFrame = kFakeFrame;
    tmPushVideo pv{};
    pv.inFrames = &lf;
    pv.inFrameCount = 1;
    CHECK(m.PushVideo(&sp, &inst, &pv) == tmResult_Success && gDisposeCount == 1, "PushVideo disposes the frame");

    m.ActivateDeactivate(&sp, &inst, PrActivationEvent_ApplicationLostFocus, kPrFalse, kPrFalse);
    CHECK(m.PushVideo(&sp, &inst, &pv) == tmResult_Success && gDisposeCount == 2, "inactive PushVideo still disposes");
    CHECK(port != 0 && portStillOpen(port), "server survives losing focus");

    m.DisposeInstance(&sp, &inst);
    const DWORD t0 = GetTickCount();
    CHECK(m.Shutdown(&sp) == tmResult_Success, "Shutdown");
    CHECK(GetTickCount() - t0 < 3000, "Shutdown is quick (no hang)");
    CHECK(port != 0 && !portStillOpen(port), "port closed after Shutdown");

    entry(tmInterfaceVersion, kPrFalse, &suites, &m);
    FreeLibrary(dll);
    std::printf("\n%s (%d failure%s)\n", gFailures ? "FAILED" : "ALL PASSED", gFailures, gFailures == 1 ? "" : "s");
    return gFailures ? 1 : 0;
}
