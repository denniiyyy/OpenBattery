// language: C++20, file: test_dashdump.cpp, target: Windows, MSVC
// renders the exact tray icon for pct=-1 (dash) and dumps per-row alpha stats
#include <windows.h>
#include <gdiplus.h>
#include <cstdio>
#include <string>
#pragma comment(lib, "gdiplus.lib")

// --- minimal copy of the icon renderer from tray.h (kept in sync) ---
static ULONG_PTR g_tok = 0;
struct GdipInit { GdipInit() { Gdiplus::GdiplusStartupInput si; Gdiplus::GdiplusStartup(&g_tok, &si, nullptr); } } g_init;

static HICON RenderTextIcon(int pct) {
    int S = GetSystemMetrics(SM_CXSMICON); if (S <= 0) S = 16;
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);
    BITMAPV5HEADER bi{}; bi.bV5Size = sizeof(bi);
    bi.bV5Width = S; bi.bV5Height = -S; bi.bV5Planes = 1; bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000; bi.bV5GreenMask = 0x0000FF00; bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;
    DWORD* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(scr, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    auto oldBmp = (HBITMAP)SelectObject(mem, bmp);
    RECT rc{0, 0, S, S};
    HBRUSH bg = CreateSolidBrush(0); FillRect(mem, &rc, bg); DeleteObject(bg);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, pct >= 0 ? RGB(255,255,255) : RGB(150,150,150));
    wchar_t txt[8];
    if (pct >= 0) wsprintfW(txt, L"%d", pct); else lstrcpyW(txt, L"—");
    int fontHeight = (int)(S * 0.8125f + 0.5f);
    const wchar_t* fontName = L"Segoe UI";
    if (pct < 0) fontHeight = (int)(S * 0.55f + 0.5f);
    HFONT f = CreateFontW(-fontHeight, 0, 0, 0, FW_HEAVY, 0, 0, 0, DEFAULT_CHARSET,
                          0, 0, CLEARTYPE_QUALITY, 0, fontName);
    auto oldF = (HFONT)SelectObject(mem, f);
    DrawTextW(mem, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(mem, oldF); DeleteObject(f);
    // alpha fold exactly as tray.h does
    for (int i = 0; i < S * S; ++i) {
        DWORD c = bits[i];
        BYTE r = (BYTE)(c >> 16), g = (BYTE)(c >> 8), b = (BYTE)c;
        BYTE lum = (BYTE)((r * 299 + g * 587 + b * 114) / 1000);
        bits[i] = lum > 0 ? (((DWORD)lum << 24) | 0x00FFFFFF) : 0;
    }
    SelectObject(mem, oldBmp); DeleteDC(mem); ReleaseDC(nullptr, scr);
    Gdiplus::Bitmap gb(S, S, S * 4, PixelFormat32bppARGB, (BYTE*)bits);
    HICON icon = nullptr; gb.GetHICON(&icon);
    DeleteObject(bmp);
    return icon;
}

int main() {
    HICON h = RenderTextIcon(-1);
    if (!h) { printf("icon null\n"); return 1; }
    ICONINFO ii{}; GetIconInfo(h, &ii);
    BITMAP bm{}; GetObject(ii.hbmColor, sizeof(bm), &bm);
    int S = bm.bmWidth;
    printf("icon size: %dx%d\n", S, bm.bmHeight);
    // read color bitmap bits
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);
    auto old = (HBITMAP)SelectObject(mem, ii.hbmColor);
    DWORD px[64*64]; GetDIBits(mem, ii.hbmColor, 0, S, px, nullptr, DIB_RGB_COLORS);
    SelectObject(mem, old); DeleteDC(mem); ReleaseDC(nullptr, scr);
    printf("alpha map per row (rows with any alpha>0; alpha shown as 2-digit hex, . = 0):\n");
    for (int y = 0; y < S; ++y) {
        bool any = false;
        char line[80]; int o = 0;
        for (int x = 0; x < S; ++x) {
            BYTE a = (BYTE)(px[y*S+x] >> 24);
            if (a > 0) any = true;
            line[o++] = a > 0 ? "0123456789ABCDEF"[a >> 4] : '.';
        }
        line[o] = 0;
        if (any) printf("  %2d %s\n", y, line);
    }
    return 0;
}
