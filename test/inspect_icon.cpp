// inspect: GetIconInfo on the rendered icon, dump hbmColor pixel stats
#include <windows.h>
#include <utility>
#include <string>
#include "store.h"
#include "../src/tray.h"
#include <cstdio>

BatteryStore& Store() { static BatteryStore s; return s; }
Settings& Cfg() { static Settings c; return c; }

int main() {
    int w = 0, al = 0;
    HICON icon = tray::RenderTextIcon(77, &w, &al);
    printf("in-DIB: white=%d alpha>0=%d\n", w, al);
    if (!icon) { printf("icon null\n"); return 1; }
    ICONINFO ii{};
    if (!GetIconInfo(icon, &ii)) { printf("GetIconInfo failed\n"); return 1; }

    BITMAP bm{};
    GetObject(ii.hbmColor, sizeof(bm), &bm);
    printf("color bitmap: %dx%d %dbpp\n", bm.bmWidth, bm.bmHeight, bm.bmBitsPixel);

    if (bm.bmBitsPixel == 32) {
        std::vector<BYTE> buf(bm.bmWidth * bm.bmHeight * 4);
        GetBitmapBits(ii.hbmColor, (LONG)buf.size(), buf.data());
        int white = 0, transparent = 0, other = 0;
        for (size_t i = 0; i + 3 < buf.size(); i += 4) {
            BYTE b = buf[i], g = buf[i+1], r = buf[i+2], a = buf[i+3];
            if (a == 0) transparent++;
            else if (r > 200 && g > 200 && b > 200) white++;
            else other++;
        }
        printf("alpha=0: %d  white: %d  other: %d\n", transparent, white, other);
    }
    GetObject(ii.hbmMask, sizeof(bm), &bm);
    printf("mask: %dx%d %dbpp\n", bm.bmWidth, bm.bmHeight, bm.bmBitsPixel);
    return 0;
}
