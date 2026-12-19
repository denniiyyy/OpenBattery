// tray icon: NIM message window + per-state icon rendering (GDI) + balloon alerts
#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>

namespace tray {
constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT WM_UPDATEICON = WM_APP + 2;
constexpr UINT IDM_EXIT = 1001;
constexpr UINT IDM_REFRESH = 1002;
constexpr UINT IDM_AUTOSTART = 1003;

inline NOTIFYICONDATAW g_nid{};
inline HICON g_icon = nullptr;   // icon currently referenced by the shell — keep alive
inline int  g_lastShown = -2;    // last rendered pct (-1 = dash, -2 = nothing yet)

inline void ReleaseIcon() {
    if (g_icon) { DestroyIcon(g_icon); g_icon = nullptr; }
}

// percentage rendered as digits — white, transparent background, glyph fills the icon.
// GDI+ path: CreateIconIndirect kept dropping the DIB content, Bitmap::GetHICON
// produces correct ARGB icons every time.
inline ULONG_PTR g_gdipToken = 0;

inline void GdiplusInit() {
    if (g_gdipToken) return;
    Gdiplus::GdiplusStartupInput si;
    Gdiplus::GdiplusStartup(&g_gdipToken, &si, nullptr);
}

inline HICON RenderTextIcon(int pct, int* dbg_white = nullptr, int* dbg_alpha = nullptr) {
    GdiplusInit();
    // Native system small icon size (16 on 100% DPI, 20 on 125%, 24 on 150%, 32 on 200%).
    int S = GetSystemMetrics(SM_CXSMICON);
    if (S <= 0) S = 16;

    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = S;
    bi.bV5Height = -S;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    DWORD* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(scr, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    auto oldBmp = (HBITMAP)SelectObject(mem, bmp);

    RECT rc{0, 0, S, S};
    HBRUSH bg = CreateSolidBrush(0);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    if (pct < 0) {
        // disconnected: anti-aliased GDI+ line, fully opaque. A font glyph at
        // this size fringes/flickers under ClearType; a vector line cannot.
        Gdiplus::Graphics gg(mem);
        gg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Gdiplus::Color(255, 170, 170, 170), S / 8.0f);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        float y = S / 2.0f;
        gg.DrawLine(&pen, S * 0.22f, y, S * 0.78f, y);
        SelectObject(mem, oldBmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, scr);
        Gdiplus::Bitmap gdibmp(S, S, S * 4, PixelFormat32bppARGB, (BYTE*)bits);
        HICON icon = nullptr;
        gdibmp.GetHICON(&icon);
        DeleteObject(bmp);
        return icon;
    }

    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));

    wchar_t txt[8];
    wsprintfW(txt, L"%d", pct);

    // Standard scale: 13px font at S=16 (exactly matches ENG on taskbar)
    int fontHeight = (int)(S * 0.8125f + 0.5f);
    const wchar_t* fontName = L"Segoe UI";
    if (pct >= 100) {
        fontName = L"Bahnschrift Condensed";
        fontHeight = (int)(S * 0.75f + 0.5f);
    }

    HFONT f = CreateFontW(-fontHeight, 0, 0, 0, FW_HEAVY, 0, 0, 0, DEFAULT_CHARSET,
                          0, 0, CLEARTYPE_QUALITY, 0, fontName);
    auto oldFont = (HFONT)SelectObject(mem, f);

    DrawTextW(mem, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(mem, oldFont);
    DeleteObject(f);

    // Generate clean 32-bit ARGB alpha from native font luminance (keeps ClearType subpixel crispness)
    int whiteCount = 0, alphaCount = 0;
    for (int i = 0; i < S * S; ++i) {
        DWORD c = bits[i];
        BYTE r = (BYTE)(c >> 16);
        BYTE g = (BYTE)(c >> 8);
        BYTE b = (BYTE)(c);
        BYTE lum = (BYTE)((r * 299 + g * 587 + b * 114) / 1000);
        if (lum > 0) {
            alphaCount++;
            if (lum > 200) whiteCount++;
            bits[i] = ((DWORD)lum << 24) | 0x00FFFFFF;
        } else {
            bits[i] = 0;
        }
    }

    if (dbg_white) *dbg_white = whiteCount;
    if (dbg_alpha) *dbg_alpha = alphaCount;

    SelectObject(mem, oldBmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, scr);

    Gdiplus::Bitmap gdibmp(S, S, S * 4, PixelFormat32bppARGB, (BYTE*)bits);
    HICON icon = nullptr;
    gdibmp.GetHICON(&icon);
    DeleteObject(bmp);
    return icon;
}

inline void ShowContextMenu(HWND hwnd) {
    POINT p; GetCursorPos(&p);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, IDM_REFRESH, L"Refresh now");
    AppendMenuW(m, MF_STRING | (IsAutostartEnabled() ? MF_CHECKED : MF_UNCHECKED),
                IDM_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, IDM_EXIT, L"Exit");
    SetForegroundWindow(hwnd);  // required for outside-click dismissal
    UINT cmd = TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RETURNCMD,
                              p.x, p.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (cmd) {
        // route through the message window where WM_COMMAND is handled
        PostMessageW(tray::g_nid.hWnd, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
    }
}

inline void UpdateIcon() {
    auto low = Store().LowestOrLast();
    int pct = low ? *low : -1;
    // skip re-render + NIM_MODIFY when nothing changed: no flicker, no churn
    if (pct == g_lastShown && g_icon) return;
    g_lastShown = pct;
    HICON h = RenderTextIcon(pct);
    g_nid.hIcon = h;
    wchar_t tip[64];
    if (pct >= 0) wsprintfW(tip, L"OpenBattery: %d%%", pct);
    else lstrcpyW(tip, L"OpenBattery: disconnected");
    lstrcpynW(g_nid.szTip, tip, 64);
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    // free the PREVIOUS icon only — the shell references the current handle,
    // destroying it right after NIM_MODIFY is what killed click handling
    ReleaseIcon();
    g_icon = h;
}

inline void ShowBalloon(const std::wstring& title, const std::wstring& msg, DWORD flags = NIIF_WARNING) {
    NOTIFYICONDATAW nid = g_nid;
    nid.uFlags = NIF_INFO;
    lstrcpynW(nid.szInfoTitle, title.c_str(), 64);
    lstrcpynW(nid.szInfo, msg.c_str(), 256);
    nid.dwInfoFlags = flags;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}
} // namespace tray
