#include <windows.h>
#include <gdiplus.h>
#include <cstdio>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    auto* pImageCodecInfo = (Gdiplus::ImageCodecInfo*)(malloc(size));
    if (!pImageCodecInfo) return -1;
    Gdiplus::GetImageEncoders(num, size, pImageCodecInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pImageCodecInfo[j].MimeType, format) == 0) {
            *pClsid = pImageCodecInfo[j].Clsid;
            free(pImageCodecInfo);
            return j;
        }
    }
    free(pImageCodecInfo);
    return -1;
}

HICON RenderTextIconWeight(int pct, int weight, int fontHeight = 13) {
    int S = 16;
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);

    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi); bi.bV5Width = S; bi.bV5Height = -S;
    bi.bV5Planes = 1; bi.bV5BitCount = 32; bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0xFF0000; bi.bV5GreenMask = 0xFF00; bi.bV5BlueMask = 0xFF; bi.bV5AlphaMask = 0xFF000000;

    DWORD* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(scr, (BITMAPINFO*)&bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    auto oldBmp = (HBITMAP)SelectObject(mem, bmp);

    RECT rc{0, 0, S, S};
    HBRUSH bg = CreateSolidBrush(0);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);

    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));

    wchar_t txt[8];
    if (pct >= 0) wsprintfW(txt, L"%d", pct);
    else lstrcpyW(txt, L"?");

    const wchar_t* fontName = (pct >= 100) ? L"Bahnschrift Condensed" : L"Segoe UI";
    HFONT f = CreateFontW(-fontHeight, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET,
                          0, 0, CLEARTYPE_QUALITY, 0, fontName);
    auto oldFont = (HFONT)SelectObject(mem, f);

    DrawTextW(mem, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(mem, oldFont);
    DeleteObject(f);

    for (int i = 0; i < S * S; ++i) {
        DWORD c = bits[i];
        BYTE r = (BYTE)(c >> 16);
        BYTE g = (BYTE)(c >> 8);
        BYTE b = (BYTE)(c);
        BYTE lum = (BYTE)((r * 299 + g * 587 + b * 114) / 1000);
        if (lum > 0) {
            bits[i] = ((DWORD)lum << 24) | 0x00FFFFFF;
        } else {
            bits[i] = 0;
        }
    }

    SelectObject(mem, oldBmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, scr);

    Gdiplus::Bitmap gdibmp(S, S, S * 4, PixelFormat32bppARGB, (BYTE*)bits);
    HICON h = nullptr;
    gdibmp.GetHICON(&h);
    DeleteObject(bmp);
    return h;
}

int main() {
    ULONG_PTR token;
    Gdiplus::GdiplusStartupInput si;
    Gdiplus::GdiplusStartup(&token, &si, nullptr);

    Gdiplus::Bitmap userImg(L"taskbar_ref.png");

    const int W = 350, H = 200;
    Gdiplus::Bitmap comp(W, H, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&comp);
    g.Clear(Gdiplus::Color(255, 15, 15, 15));

    // Draw user taskbar on left
    g.DrawImage(&userImg, Gdiplus::Rect(10, 10, userImg.GetWidth(), userImg.GetHeight()));

    Gdiplus::Font font(L"Segoe UI", 9.0f);
    Gdiplus::SolidBrush textBrush(Gdiplus::Color(255, 180, 180, 180));
    Gdiplus::SolidBrush bgBrush(Gdiplus::Color(255, 5, 5, 5));

    struct TestConfig { const wchar_t* label; int weight; int h; };
    TestConfig configs[] = {
        { L"SemiBold 13px", FW_SEMIBOLD, 13 },
        { L"Bold 13px", FW_BOLD, 13 },
        { L"Bold 12px", FW_BOLD, 12 },
    };

    for (int i = 0; i < 3; ++i) {
        int x = 80 + i * 85;
        g.DrawString(configs[i].label, -1, &font, Gdiplus::PointF((float)x, 15.0f), &textBrush);

        g.DrawImage(&userImg, Gdiplus::Rect(x + 10, 40, userImg.GetWidth(), userImg.GetHeight()));
        g.FillRectangle(&bgBrush, x + 15, 40 + 45, 30, 22);

        HICON icon = RenderTextIconWeight(73, configs[i].weight, configs[i].h);
        HDC hdc = g.GetHDC();
        DrawIconEx(hdc, x + 24, 40 + 48, icon, 16, 16, 0, nullptr, DI_NORMAL);
        g.ReleaseHDC(hdc);
        DestroyIcon(icon);
    }

    CLSID pngClsid;
    GetEncoderClsid(L"image/png", &pngClsid);
    comp.Save(L"D:\\Downloads\\tecware pulse elite\\recreate\\OpenBattery\\test\\bold_compare.png", &pngClsid, nullptr);

    Gdiplus::GdiplusShutdown(token);
    return 0;
}
