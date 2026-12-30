// Win11-style flyout: Mica backdrop, rounded corners, dark mode, battery list with bars.
// DPI-aware: all metrics go through D() and render in physical pixels — the OS never
// stretches the bitmap, which is what made edges look ragged/mismatched before.
#pragma once
#include <dwmapi.h>
#include <uxtheme.h>
#include <algorithm>
using std::min; using std::max;
#include "store.h"

namespace flyout {

constexpr int ROW_H = 52;   // design units @96dpi
constexpr int WIDTH = 320;

inline HWND g_hwnd = nullptr;
inline float g_dpiScale = 1.0f;
inline int g_rowH = ROW_H;      // scaled row height
inline int g_width = WIDTH;     // scaled width

inline int D(int v) { return (int)(v * g_dpiScale + 0.5f); }
inline int CalcHeight(int rows) { return D(44) + max(1, rows) * g_rowH + D(12); }

inline bool IsDark() { return Cfg().dark_mode; }

inline COLORREF Bg()      { return IsDark() ? RGB(32, 32, 32) : RGB(249, 249, 249); }
inline COLORREF Fg()      { return IsDark() ? RGB(240, 240, 240) : RGB(20, 20, 20); }
inline COLORREF SubFg()   { return IsDark() ? RGB(160, 160, 160) : RGB(96, 96, 96); }
inline COLORREF Track()   { return IsDark() ? RGB(60, 60, 60) : RGB(225, 225, 225); }
inline COLORREF FillFor(int pct) {
    return pct > 30 ? RGB(90, 210, 120) : pct > 15 ? RGB(240, 190, 60) : RGB(235, 80, 60);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l);

inline void Rescale(HWND h) {
    UINT dpi = GetDpiForWindow(h);
    g_dpiScale = dpi / 96.0f;
    g_rowH = D(ROW_H);
    g_width = D(WIDTH);
}

inline void Create(HINSTANCE hi) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OpenBatteryFlyout";
    RegisterClassW(&wc);

    g_hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        wc.lpszClassName, L"OpenBattery", WS_POPUP,
        0, 0, WIDTH, 100, nullptr, nullptr, hi, nullptr);
    Rescale(g_hwnd);

    BOOL dark = IsDark();
    DwmSetWindowAttribute(g_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DWM_WINDOW_CORNER_PREFERENCE pref = DWMWCP_ROUND;
    DwmSetWindowAttribute(g_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(pref));
    // Mica backdrop (Win11 22H2+); silently ignored on older builds
    int backdrop = 2; // DWMSBT_TRANSIENTWINDOW
    DwmSetWindowAttribute(g_hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
}

inline void ShowNearTray(HWND trayWnd) {
    auto devs = Store().Snapshot();
    int height = CalcHeight((int)devs.size());
    int width = g_width;

    RECT tr{};
    if (trayWnd) GetWindowRect(trayWnd, &tr);
    else {
        POINT p; GetCursorPos(&p);
        tr.left = p.x; tr.bottom = p.y;
    }
    HMONITOR mon = MonitorFromPoint({tr.left, tr.bottom}, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(mon, &mi);

    LONG fx = tr.left - width / 2;
    LONG fy = tr.bottom - height - D(12);
    LONG x = max<LONG>(mi.rcWork.left + 8, min<LONG>(fx, mi.rcWork.right - width - 8));
    LONG y = max<LONG>(mi.rcWork.top + 8, fy);

    SetWindowPos(g_hwnd, HWND_TOPMOST, (int)x, (int)y, width, height,
                 SWP_SHOWWINDOW);
    // take focus so a click outside arrives as WM_ACTIVATE(deactivate) -> auto-hide
    SetForegroundWindow(g_hwnd);
}

inline void ResizeIfVisible() {
    if (!g_hwnd || !IsWindowVisible(g_hwnd)) return;
    RECT wr{};
    GetWindowRect(g_hwnd, &wr);
    int newH = CalcHeight((int)Store().Snapshot().size());
    if (wr.bottom - wr.top != newH) {
        HMONITOR mon = MonitorFromRect(&wr, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        int newY = max<int>(mi.rcWork.top + 8, wr.bottom - newH);
        SetWindowPos(g_hwnd, HWND_TOPMOST, wr.left, newY, g_width, newH, SWP_NOACTIVATE);
    }
    InvalidateRect(g_hwnd, nullptr, TRUE);
}

inline void Hide() {
    if (g_hwnd && IsWindowVisible(g_hwnd)) {
        ShowWindow(g_hwnd, SW_HIDE);
        SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
    }
}

inline void Paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc; GetClientRect(h, &rc);
    const int W = rc.right;

    // double buffer
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, rc.bottom);
    auto oldBmp = (HBITMAP)SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(Bg());
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    SetBkMode(mem, TRANSPARENT);
    HFONT title = CreateFontW(-D(16), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                              0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Display");
    HFONT body = CreateFontW(-D(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Variable Text");
    auto oldF = (HFONT)SelectObject(mem, title);
    SetTextColor(mem, Fg());
    RECT head{D(16), D(10), W - D(16), D(34)};
    DrawTextW(mem, L"Battery", -1, &head, DT_LEFT | DT_SINGLELINE);
    SelectObject(mem, body);

    auto devs = Store().Snapshot();
    int y = D(44);   // header occupies 10–36; gap before the first device row
    // divider under the header
    RECT div{D(16), D(38), W - D(16), D(38) + max(1, D(1))};
    HBRUSH db = CreateSolidBrush(Track());
    FillRect(mem, &div, db);
    DeleteObject(db);
    if (devs.empty()) {
        SetTextColor(mem, SubFg());
        RECT e{D(16), y + D(8), W - D(16), y + g_rowH};
        DrawTextW(mem, L"Waiting for devices…", -1, &e,
                  DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        y += g_rowH;
    }
    for (auto& d : devs) {
        // name
        RECT rname{D(16), y + D(6), W - D(114), y + D(26)};
        SetTextColor(mem, Fg());
        DrawTextW(mem, d.name.c_str(), -1, &rname,
                  DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        // percent text — or "Disconnected" when the device is offline
        RECT rpct{W - D(108), y + D(6), W - D(16), y + D(26)};
        if (!d.connected) {
            if (d.percent) {
                // sleeping: show the last known level, marked with a small
                // apostrophe so it can't be mistaken for a live reading
                wchar_t pct[24];
                wsprintfW(pct, L"%d%%'", *d.percent);
                SetTextColor(mem, SubFg());
                DrawTextW(mem, pct, -1, &rpct, DT_RIGHT | DT_SINGLELINE);
            } else {
                SetTextColor(mem, SubFg());
                DrawTextW(mem, L"Disconnected", -1, &rpct, DT_RIGHT | DT_SINGLELINE);
            }
        } else {
            wchar_t pct[32];
            if (d.percent) wsprintfW(pct, d.charging ? L"%d%% ⚡" : L"%d%%", *d.percent);
            else lstrcpyW(pct, L"—");
            SetTextColor(mem, d.percent ? Fg() : SubFg());
            DrawTextW(mem, pct, -1, &rpct, DT_RIGHT | DT_SINGLELINE);
        }

        // bar track + fill — the standard construction: full gray pill underneath,
        // green pill over it. DPI awareness handles the AA edge; no seam tricks.
        int barTop = y + D(30), barH = D(8);
        Gdiplus::Graphics gg(mem);
        gg.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gg.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        auto Pill = [&](float left, float right, Gdiplus::Color c) {
            float d = (float)barH;
            float r = d / 2.0f;
            if (right - left < d) right = left + d;

            Gdiplus::GraphicsPath p;
            p.AddArc(left, (float)barTop, d, d, 90.0f, 180.0f);
            p.AddLine(left + r, (float)barTop, right - r, (float)barTop);
            p.AddArc(right - d, (float)barTop, d, d, 270.0f, 180.0f);
            p.AddLine(right - r, (float)(barTop + barH), left + r, (float)(barTop + barH));
            p.CloseFigure();
            Gdiplus::SolidBrush br(c);
            gg.FillPath(&br, &p);
        };
        COLORREF tc = Track();
        Pill((float)D(16), (float)(W - D(16)),
             Gdiplus::Color(255, GetRValue(tc), GetGValue(tc), GetBValue(tc)));
        if (d.percent && *d.percent > 0) {
            float w = ((W - D(32)) * *d.percent) / 100.0f;
            if (w < barH) w = (float)barH;   // keep the pill's rounded caps visible
            COLORREF fc = FillFor(*d.percent);
            Pill((float)D(16), (float)D(16) + w,
                 Gdiplus::Color(255, GetRValue(fc), GetGValue(fc), GetBValue(fc)));
        }

        y += g_rowH;
    }

    SelectObject(mem, oldF);
    DeleteObject(title);
    DeleteObject(body);
    BitBlt(dc, 0, 0, W, rc.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: Paint(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_DPICHANGED: {
        auto* sugg = (RECT*)l;
        Rescale(h);
        SetWindowPos(h, nullptr, sugg->left, sugg->top,
                     g_width, CalcHeight((int)Store().Snapshot().size()),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(h, nullptr, TRUE);
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) Hide();
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) Hide();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace flyout
