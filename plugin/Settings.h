// Plugin settings stored in %APPDATA%\ScreenToPhone\settings.ini
// (simple key=value file, created with defaults on first run).
#pragma once

#include <windows.h>
#include <shlobj.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace s2p {

struct PluginSettings {
    int port = 8765;
    int maxWidth = 1280;
    int jpegQuality = 75;
    // Orientation is detected automatically. Set invert=1 only if the
    // picture on the phone is upside down anyway.
    bool invert = false;

    static std::wstring folder() {
        wchar_t* appdata = nullptr;
        std::wstring dir;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) {
            dir = std::wstring(appdata) + L"\\ScreenToPhone";
            CoTaskMemFree(appdata);
        }
        return dir;
    }
    static std::wstring path() { return folder() + L"\\settings.ini"; }

    void load() {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path().c_str(), L"r") != 0 || !f) { save(); return; }
        char line[256];
        bool first = true;
        while (fgets(line, sizeof(line), f)) {
            char* p = line;
            if (first && static_cast<unsigned char>(p[0]) == 0xEF && static_cast<unsigned char>(p[1]) == 0xBB &&
                static_cast<unsigned char>(p[2]) == 0xBF)
                p += 3; // UTF-8 BOM (Notepad / PowerShell)
            first = false;
            while (*p == ' ' || *p == '\t') ++p;
            if (*p == ';' || *p == '#') continue;
            char* eq = strchr(p, '=');
            if (!eq) continue;
            std::string key(p, eq);
            while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.pop_back();
            char* end = nullptr;
            const long v = strtol(eq + 1, &end, 10); // saturates instead of overflowing
            if (end == eq + 1) continue;
            auto clampInt = [](long x, long lo, long hi) { return static_cast<int>(x < lo ? lo : x > hi ? hi : x); };
            if (key == "port") port = clampInt(v, 1024, 65535);
            else if (key == "maxWidth") maxWidth = clampInt(v, 320, 3840);
            else if (key == "quality") jpegQuality = clampInt(v, 10, 100);
            else if (key == "invert") invert = v != 0;
        }
        fclose(f);
    }

    void save() const {
        CreateDirectoryW(folder().c_str(), nullptr);
        FILE* f = nullptr;
        if (_wfopen_s(&f, path().c_str(), L"w") != 0 || !f) return;
        fprintf(f, "; ScreenToPhone settings - restart Premiere Pro after editing\n");
        fprintf(f, "port = %d\nmaxWidth = %d\nquality = %d\ninvert = %d\n", port, maxWidth, jpegQuality, invert ? 1 : 0);
        fclose(f);
    }
};

} // namespace s2p
