// The Setup dialog on Windows: the phone address as a QR code and as text,
// with a button to copy it. (macOS: SetupDialogMac.mm.)
#pragma once

#include "QrCode.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string>

namespace pmon {

inline bool copyToClipboard(HWND owner, const std::wstring& text) {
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

namespace setupwin {

constexpr int kCopyId = 100;
constexpr int kQuietZone = 4; // light modules around the code, needed by phone cameras

struct View {
    std::wstring text, url;
    qr::Code code;
    HFONT font = nullptr;
    RECT qrRect{}, textRect{};
    int cell = 0; // pixels per module
};

inline LRESULT CALLBACK wndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE)
        SetWindowLongPtrW(w, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* v = reinterpret_cast<View*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        if (v->code.size) {
            FillRect(dc, &v->qrRect, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
            for (int y = 0; y < v->code.size; ++y)
                for (int x = 0; x < v->code.size; ++x)
                    if (v->code.at(x, y)) {
                        const int left = v->qrRect.left + (x + kQuietZone) * v->cell;
                        const int top = v->qrRect.top + (y + kQuietZone) * v->cell;
                        const RECT r{left, top, left + v->cell, top + v->cell};
                        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                    }
        }
        const HGDIOBJ old = SelectObject(dc, v->font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        RECT t = v->textRect;
        DrawTextW(dc, v->text.c_str(), -1, &t, DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        EndPaint(w, &ps);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == kCopyId) {
            if (copyToClipboard(w, v->url)) SetWindowTextW(reinterpret_cast<HWND>(lp), L"Copied");
            return 0;
        }
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) { DestroyWindow(w); return 0; } // Close, Enter, Esc
        break;
    case WM_CLOSE:
        DestroyWindow(w);
        return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

} // namespace setupwin

// Shows text plus, if url is not empty, its QR code and a Copy button.
// Modal to owner; returns when closed.
inline void showSetupWindow(HWND owner, const std::wstring& text, const std::wstring& url) {
    using namespace setupwin;
    HINSTANCE inst = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&wndProc), &inst);
    const wchar_t* cls = L"PocketMonitorSetup";
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = wndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = cls;
    RegisterClassExW(&wc);

    View v;
    v.text = text;
    v.url = url;
    std::string ascii; // addresses are ASCII
    for (wchar_t c : url) ascii.push_back(static_cast<char>(c));
    v.code = qr::encode(ascii);
    NONCLIENTMETRICSW ncm{sizeof(ncm)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    v.font = CreateFontIndirectW(&ncm.lfMessageFont);

    // Layout, in pixels at the screen's DPI: QR on the left, text on the right,
    // buttons below.
    HDC sdc = GetDC(nullptr);
    const int dpi = GetDeviceCaps(sdc, LOGPIXELSY);
    auto px = [dpi](int n) { return MulDiv(n, dpi, 96); };
    const int m = px(16);
    int qrSide = 0;
    if (v.code.size) {
        v.cell = (std::max)(2, px(220) / (v.code.size + 2 * kQuietZone));
        qrSide = v.cell * (v.code.size + 2 * kQuietZone);
        v.qrRect = {m, m, m + qrSide, m + qrSide};
    }
    RECT t{0, 0, px(420), 0};
    const HGDIOBJ oldFont = SelectObject(sdc, v.font);
    DrawTextW(sdc, text.c_str(), -1, &t, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX); // widens for long paths
    SelectObject(sdc, oldFont);
    ReleaseDC(nullptr, sdc);
    const int textLeft = qrSide ? 2 * m + qrSide : m;
    v.textRect = {textLeft, m, textLeft + t.right, m + t.bottom};
    const int btnW = px(110), btnH = px(28);
    const int clientW = textLeft + t.right + m;
    const int clientH = m + (std::max)(qrSide, static_cast<int>(t.bottom)) + m + btnH + m;

    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU, exStyle = WS_EX_DLGMODALFRAME;
    RECT wr{0, 0, clientW, clientH};
    AdjustWindowRectEx(&wr, style, FALSE, exStyle);
    RECT area{};
    if (!owner || !GetWindowRect(owner, &area)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const int w = wr.right - wr.left, h = wr.bottom - wr.top;
    const int x = area.left + (area.right - area.left - w) / 2, y = area.top + (area.bottom - area.top - h) / 2;

    HWND wnd = CreateWindowExW(exStyle, cls, L"PocketMonitor", style, x, y, w, h, owner, nullptr, inst, &v);
    if (!wnd) { // fall back to plain text
        MessageBoxW(owner, text.c_str(), L"PocketMonitor", MB_OK | MB_ICONINFORMATION);
    } else {
        auto button = [&](const wchar_t* label, int id, int right, DWORD extra) {
            HWND b = CreateWindowW(L"BUTTON", label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | extra, right - btnW,
                                   clientH - m - btnH, btnW, btnH, wnd, reinterpret_cast<HMENU>(INT_PTR(id)), inst,
                                   nullptr);
            SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(v.font), TRUE);
            return b;
        };
        HWND close = button(L"Close", IDCANCEL, clientW - m, BS_DEFPUSHBUTTON);
        if (!url.empty()) button(L"Copy address", kCopyId, clientW - 2 * m - btnW, BS_PUSHBUTTON);

        if (owner) EnableWindow(owner, FALSE);
        ShowWindow(wnd, SW_SHOW);
        SetFocus(close);
        MSG msg;
        while (IsWindow(wnd)) {
            const BOOL r = GetMessageW(&msg, nullptr, 0, 0);
            if (r == 0) { PostQuitMessage(static_cast<int>(msg.wParam)); break; } // app is quitting
            if (r < 0) break;
            if (!IsDialogMessageW(wnd, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        if (owner) {
            EnableWindow(owner, TRUE);
            SetActiveWindow(owner);
        }
        if (IsWindow(wnd)) DestroyWindow(wnd);
    }
    DeleteObject(v.font);
    UnregisterClassW(cls, inst); // the plug-in may be unloaded; don't leave a class pointing into it
}

} // namespace pmon
