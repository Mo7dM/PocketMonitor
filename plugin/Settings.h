// Plugin settings stored in %APPDATA%\PocketMonitor\settings.ini (Windows) or
// ~/Library/Application Support/PocketMonitor/settings.ini (macOS)
// (simple key=value file, created with defaults on first run).
#pragma once

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#include <bcrypt.h>
#else
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace pmon {

struct PluginSettings {
    int port = 8765;
    int maxWidth = 1920;
    int jpegQuality = 75;
    // Orientation is detected automatically. Set invert=1 only if the
    // picture on the phone is upside down anyway.
    bool invert = false;
    // Secret part of the phone address (?k=...). Generated once and saved, so
    // the address stays the same across Premiere restarts and can be
    // bookmarked. May be replaced by your own password (letters, digits, - _ .).
    std::string key;

    static bool keyIsValid(const std::string& k) {
        if (k.size() < 6 || k.size() > 64) return false;
        for (char c : k)
            if (!(isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.')) return false;
        return true;
    }

    static std::string newRandomKey() {
        // 6 characters, easy to read and type (no 0/o, 1/l/i). Guessing is
        // throttled by the server (10 wrong keys per minute per device).
        static const char alphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";
        constexpr unsigned n = sizeof(alphabet) - 1; // 31
        std::string out;
        while (out.size() < 6) {
            unsigned char b;
#ifdef _WIN32
            if (BCryptGenRandom(nullptr, &b, 1, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return {};
#else
            arc4random_buf(&b, 1);
#endif
            if (b >= 256 - 256 % n) continue; // reject to avoid modulo bias
            out.push_back(alphabet[b % n]);
        }
        return out;
    }

#ifdef _WIN32
    static std::wstring folder() {
        wchar_t* appdata = nullptr;
        std::wstring dir;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) {
            dir = std::wstring(appdata) + L"\\PocketMonitor";
            CoTaskMemFree(appdata);
        }
        return dir;
    }
    static std::wstring path() { return folder() + L"\\settings.ini"; }

    // This plug-in was first released as ScreenToPhone. Keep that version's
    // settings (and so its phone address) by moving its folder over once.
    static void moveOldSettings() {
        if (folder().empty() || GetFileAttributesW(folder().c_str()) != INVALID_FILE_ATTRIBUTES) return;
        wchar_t* appdata = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) return;
        const std::wstring old = std::wstring(appdata) + L"\\ScreenToPhone";
        CoTaskMemFree(appdata);
        MoveFileW(old.c_str(), folder().c_str()); // fails harmlessly if there is no old folder
    }

    static FILE* open(bool write) {
        FILE* f = nullptr;
        return _wfopen_s(&f, path().c_str(), write ? L"w" : L"r") == 0 ? f : nullptr;
    }
    static void createFolder() { CreateDirectoryW(folder().c_str(), nullptr); }
#else
    static std::string folder() {
        const char* home = getenv("HOME");
        if (!home || !*home) {
            const passwd* pw = getpwuid(getuid());
            home = pw ? pw->pw_dir : "";
        }
        return std::string(home) + "/Library/Application Support/PocketMonitor";
    }
    static std::string path() { return folder() + "/settings.ini"; }

    static void moveOldSettings() {} // ScreenToPhone never existed for Mac

    static FILE* open(bool write) {
        FILE* f = fopen(path().c_str(), write ? "w" : "r");
        if (f) fchmod(fileno(f), 0600); // it holds the password
        return f;
    }
    static void createFolder() { mkdir(folder().c_str(), 0700); }
#endif

    void load() {
        moveOldSettings();
        FILE* f = open(false);
        if (!f) { key = newRandomKey(); save(); return; }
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
            std::string name(p, eq);
            while (!name.empty() && (name.back() == ' ' || name.back() == '\t')) name.pop_back();
            if (name == "key") {
                std::string val(eq + 1);
                while (!val.empty() && strchr(" \t\r\n", val.back())) val.pop_back();
                size_t b = val.find_first_not_of(" \t");
                val = b == std::string::npos ? std::string() : val.substr(b);
                if (keyIsValid(val)) key = val;
                continue;
            }
            char* end = nullptr;
            const long v = strtol(eq + 1, &end, 10); // saturates instead of overflowing
            if (end == eq + 1) continue;
            auto clampInt = [](long x, long lo, long hi) { return static_cast<int>(x < lo ? lo : x > hi ? hi : x); };
            if (name == "port") port = clampInt(v, 1024, 65535);
            else if (name == "maxWidth") maxWidth = clampInt(v, 320, 3840);
            else if (name == "quality") jpegQuality = clampInt(v, 10, 100);
            else if (name == "invert") invert = v != 0;
        }
        fclose(f);
        if (key.empty()) { key = newRandomKey(); save(); } // older file without a key
    }

    void save() const {
        createFolder();
        FILE* f = open(true);
        if (!f) return;
        fprintf(f, "; PocketMonitor settings - restart Premiere Pro after editing\n");
        fprintf(f, "port = %d\nmaxWidth = %d\nquality = %d\ninvert = %d\n", port, maxWidth, jpegQuality, invert ? 1 : 0);
        fprintf(f, "; Password in the phone address. Change it to your own (6-64 letters,\n"
                   "; digits, - _ .) or delete the line to get a new random one.\n");
        fprintf(f, "key = %s\n", key.c_str());
        fclose(f);
    }
};

} // namespace pmon
