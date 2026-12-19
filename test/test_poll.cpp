// console test: run the sinowealth poll once and print the result
#include "sinowealth.h"
#include <cstdio>

int main() {
    sinowealth::Handle h;
    if (!sinowealth::OpenChannel(h)) {
        wprintf(L"channel: FAILED to open\n");
        return 1;
    }
    wprintf(L"channel: open\n");
    for (int i = 0; i < 3; i++) {
        auto pct = sinowealth::ReadBattery(h.dev);
        wprintf(L"read %d: %s\n", i,
                pct ? std::to_wstring(*pct).c_str() : L"null");
        Sleep(1000);
    }
    return 0;
}
