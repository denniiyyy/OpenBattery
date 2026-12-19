// console test: render RenderTextIcon through the real code path, composite onto a
// dark taskbar-like background, save BMP for visual inspection
#include <windows.h>
#include <string>
#include "store.h"
#include "../src/tray.h"
#include <cstdio>
#include <vector>

BatteryStore& Store() { static BatteryStore s; return s; }
Settings& Cfg() { static Settings c; return c; }

static void SaveComposite(const char* path, HICON icon, int scale) {
    const int W = 200, H = 48;
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi); bi.bV5Width = W; bi.bV5Height = -H;
    bi.bV5Planes = 1; bi.bV5BitCount = 32; bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0xFF0000; bi.bV5GreenMask = 0xFF00; bi.bV5BlueMask = 0xFF; bi.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(scr, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = (HBITMAP)SelectObject(mem, bmp);
    // dark taskbar background
    HBRUSH bg = CreateSolidBrush(RGB(32, 32, 32));
    RECT rc{0, 0, W, H};
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    // draw the icon scaled
    SetStretchBltMode(mem, HALFTONE);
    DrawIconEx(mem, 10, 8, icon, scale, scale, 0, nullptr, DI_NORMAL);
    DrawIconEx(mem, 60, 8, icon, 16, 16, 0, nullptr, DI_NORMAL);
    DrawIconEx(mem, 90, 8, icon, 24, 24, 0, nullptr, DI_NORMAL);

    // write 24bpp BMP (flatten alpha over the bg we drew — just dump raw BGRA as BMP32)
    BITMAPFILEHEADER fh{0x4D42, 0, 0, 0, 54 + W * H * 4};
    BITMAPINFOHEADER ih{sizeof(ih), W, H, 1, 32, 0, W * H * 4, 0, 0, 0, 0};
    FILE* fp; fopen_s(&fp, path, "wb");
    fwrite(&fh, 1, sizeof(fh), fp);
    fwrite(&ih, 1, sizeof(ih), fp);
    fwrite(bits, 1, W * H * 4, fp);
    fclose(fp);

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, scr);
}

int main() {
    for (int pct : {77, 100, 5}) {
        HICON icon = tray::RenderTextIcon(pct);
        if (!icon) { printf("icon %d: FAILED\n", pct); continue; }
        char p[128];
        sprintf_s(p, "icon_%d.bmp", pct);
        SaveComposite(p, icon, 32);
        printf("saved %s\n", p);
        DestroyIcon(icon);
    }
    return 0;
}
