// Plugin settings stored in %APPDATA%\ScreenToPhone\settings.ini
// (simple key=value file, created with defaults on first run).
#pragma once

#include <windows.h>
#include <shlobj.h>

#include <cstdio>
#include <cstdlib>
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
        while (fgets(line, sizeof(line), f)) {
            char key[64] = {};
            int value = 0;
            if (sscanf_s(line, " %63[^= ] = %d", key, static_cast<unsigned>(sizeof(key)), &value) != 2) continue;
            const std::string k = key;
            if (k == "port" && value > 0 && value < 65536) port = value;
            else if (k == "maxWidth" && value >= 320) maxWidth = value;
            else if (k == "quality" && value >= 1 && value <= 100) jpegQuality = value;
            else if (k == "invert") invert = value != 0;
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
