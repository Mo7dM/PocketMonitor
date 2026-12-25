// Loads PocketMonitor.prm (Windows) or PocketMonitor.bundle (macOS) the way Premiere does and drives it through its
// lifecycle with fake host suites. Run without Premiere:
//   pmon_pluginhosttest <path-to-PocketMonitor.prm>
//   pmon_pluginhosttest <path-to-PocketMonitor.bundle/Contents/MacOS/PocketMonitor>
// Exit code 0 = all checks passed.
#include "PrSDKTransmit.h"
#include "PrSDKPPixSuite.h"
#include "PrSDKImageProcessingSuite.h"
#include "PrSDKPlugSuites.h"
#include "PrSDKPlugUtilities.h"
#include "SPBasic.h"

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <dlfcn.h>
#include <libproc.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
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

// ---- fake frame: 640x360 BGRA, stored bottom-up like Premiere's 4444 formats
constexpr int kW = 640, kH = 360;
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
// Ask the system which TCP ports *this process* is listening on. Instant (no
// connect attempts, which take ~2 s each on a closed local port) and blind to
// other programs such as a running Premiere Pro.
std::vector<int> ourListeningPorts() {
    std::vector<int> ports;
#ifdef _WIN32
    DWORD size = 0;
    GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0);
    std::vector<unsigned char> buf(size + 1024);
    size = static_cast<DWORD>(buf.size());
    if (GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR) return ports;
    const auto* t = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < t->dwNumEntries; ++i)
        if (t->table[i].dwOwningPid == GetCurrentProcessId())
            ports.push_back(ntohs(static_cast<u_short>(t->table[i].dwLocalPort)));
#else
    std::vector<proc_fdinfo> fds(1024);
    const int bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, fds.data(),
                                   static_cast<int>(fds.size() * sizeof(proc_fdinfo)));
    for (int i = 0; i < bytes / static_cast<int>(sizeof(proc_fdinfo)); ++i) {
        socket_fdinfo si{};
        if (fds[i].proc_fdtype != PROX_FDTYPE_SOCKET ||
            proc_pidfdinfo(getpid(), fds[i].proc_fd, PROC_PIDFDSOCKETINFO, &si, sizeof(si)) != sizeof(si))
            continue;
        if (si.psi.soi_kind == SOCKINFO_TCP && si.psi.soi_proto.pri_tcp.tcpsi_state == TSI_S_LISTEN)
            ports.push_back(ntohs(static_cast<uint16_t>(si.psi.soi_proto.pri_tcp.tcpsi_ini.insi_lport)));
    }
#endif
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
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    // Keep the test away from the user's real settings file.
    char home[] = "/tmp/pmon_test_XXXXXX";
    if (!mkdtemp(home)) return 1;
    setenv("HOME", home, 1);
    mkdir((std::string(home) + "/Library").c_str(), 0700);
    mkdir((std::string(home) + "/Library/Application Support").c_str(), 0700);
    const std::string folder = std::string(home) + "/Library/Application Support/PocketMonitor";
    mkdir(folder.c_str(), 0700);
    // Older file without a key; half the frame's width, so scaling is tested too.
    if (FILE* f = std::fopen((folder + "/settings.ini").c_str(), "w")) {
        std::fputs("maxWidth = 320\n", f);
        std::fclose(f);
    }
    // Top half red, bottom half blue (BGRA, and memory row 0 is the bottom).
    for (int i = 0; i < kW * kH; ++i) {
        const bool top = i / kW >= kH / 2;
        gPixels[i * 4] = top ? 0 : static_cast<char>(255);
        gPixels[i * 4 + 1] = 0;
        gPixels[i * 4 + 2] = top ? static_cast<char>(255) : 0;
    }
#endif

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

#ifdef _WIN32
    HMODULE dll = LoadLibraryA(argv[1]);
#else
    void* dll = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
#endif
    CHECK(dll != nullptr, "plug-in loads");
    if (!dll) return 1;
#ifdef _WIN32
    auto entry = reinterpret_cast<tmEntryFunc>(GetProcAddress(dll, tmEntryPointName));
#else
    auto entry = reinterpret_cast<tmEntryFunc>(dlsym(dll, tmEntryPointName));
#endif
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
    const bool allFilled = m.Startup && m.Shutdown && m.SetupDialog && m.NeedsReset && m.CreateInstance &&
                           m.DisposeInstance && m.QueryAudioMode && m.QueryVideoMode && m.ActivateDeactivate &&
                           m.StartPlaybackClock && m.StopPlaybackClock && m.PushVideo && m.StartPushAudio &&
                           m.PushAudio && m.StopPushAudio && m.SetStreamingStateChangedCallback &&
                           m.EnableStreaming && m.IsStreamingEnabled && m.IsStreamingActive;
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
#ifdef __APPLE__
    {
        // The settings file holds the password; the pushed frame must come out as a JPEG.
        const std::string ini = folder + "/settings.ini";
        struct stat info2{};
        CHECK(stat(ini.c_str(), &info2) == 0 && (info2.st_mode & 0777) == 0600, "settings file completed, private to the user");
        std::string key;
        char line[256];
        if (FILE* f = std::fopen(ini.c_str(), "r")) {
            while (std::fgets(line, sizeof(line), f))
                if (std::strncmp(line, "key = ", 6) == 0) key.assign(line + 6, std::strcspn(line + 6, "\r\n"));
            std::fclose(f);
        }
        const std::string bmp = std::string(home) + "/frame.bmp";
        const std::string get = "curl -s -o " + bmp + ".jpg -w '%{http_code} %{content_type}' 'http://127.0.0.1:" +
                                std::to_string(port) + "/snapshot.jpg?k=" + key + "'";
        std::string reply;
        if (FILE* c = popen(get.c_str(), "r")) {
            if (std::fgets(line, sizeof(line), c)) reply = line;
            pclose(c);
        }
        CHECK(key.size() == 6 && reply == "200 image/jpeg", "pushed frame is served to a phone that has the key");

        std::system(("sips -s format bmp " + bmp + ".jpg --out " + bmp + " >/dev/null").c_str());
        std::vector<unsigned char> b(1 << 20);
        if (FILE* f = std::fopen(bmp.c_str(), "rb")) { b.resize(std::fread(b.data(), 1, b.size(), f)); std::fclose(f); }
        bool good = b.size() > 54;
        if (good) {
            int offset, w, h;
            std::memcpy(&offset, &b[10], 4); std::memcpy(&w, &b[18], 4); std::memcpy(&h, &b[22], 4);
            const int bpp = b[28] / 8, stride = (w * bpp + 3) & ~3, rows = h < 0 ? -h : h;
            good = w == 320 && rows == 180 && b.size() >= static_cast<size_t>(offset + stride * rows);
            if (good) {
                const auto* first = &b[offset + stride * 20 + 100 * bpp];
                const auto* last = &b[offset + stride * 160 + 100 * bpp];
                const auto* top = h < 0 ? first : last; // positive height = bottom row first
                const auto* bottom = h < 0 ? last : first;
                good = top[2] > 240 && top[0] < 15 && bottom[0] > 240 && bottom[2] < 15;
            }
        }
        CHECK(good, "picture is scaled, the right way up and has the right colours");
    }
#endif

    m.ActivateDeactivate(&sp, &inst, PrActivationEvent_ApplicationLostFocus, kPrFalse, kPrFalse);
    CHECK(m.PushVideo(&sp, &inst, &pv) == tmResult_Success && gDisposeCount == 2, "inactive PushVideo still disposes");
    CHECK(port != 0 && portStillOpen(port), "server survives losing focus");

    m.DisposeInstance(&sp, &inst);
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(m.Shutdown(&sp) == tmResult_Success, "Shutdown");
    CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(3), "Shutdown is quick (no hang)");
    CHECK(port != 0 && !portStillOpen(port), "port closed after Shutdown");

    entry(tmInterfaceVersion, kPrFalse, &suites, &m);
#ifdef _WIN32
    FreeLibrary(dll);
#else
    dlclose(dll);
#endif
#ifdef __APPLE__
    std::filesystem::remove_all(home);
#endif
    std::printf("\n%s (%d failure%s)\n", gFailures ? "FAILED" : "ALL PASSED", gFailures, gFailures == 1 ? "" : "s");
    return gFailures ? 1 : 0;
}
