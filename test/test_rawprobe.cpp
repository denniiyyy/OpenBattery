// language: C++20, file: test_rawprobe.cpp, target: Windows, MSVC
// raw probe: open the 0xFF00/8-byte-feature channel and dump GetFeature bytes
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cstdio>
#include <vector>
#include <string>

int main() {
    const GUID hidGuid = {0x4d1e55b2,0xf16f,0x11cf,{0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};
    HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) { printf("no devinfo\n"); return 1; }
    struct SP_DID { DWORD cbSize; GUID ifc; DWORD flags; ULONG_PTR res; };
    struct SPIDD { DWORD cbSize; wchar_t path[260]; };
    for (DWORD i = 0;; ++i) {
        SP_DID did{}; did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, (SP_DEVICE_INTERFACE_DATA*)&did)) break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, (SP_DEVICE_INTERFACE_DATA*)&did, nullptr, 0, &need, nullptr);
        if (need < 8) continue;
        std::vector<BYTE> buf(need);
        auto* d = (SPIDD*)buf.data(); d->cbSize = 8;
        if (!SetupDiGetDeviceInterfaceDetailW(set, (SP_DEVICE_INTERFACE_DATA*)&did,
            (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)d, need, nullptr, nullptr)) continue;
        std::wstring low = d->path;
        for (auto& c : low) c = (wchar_t)tolower(c);
        if (low.find(L"vid_258a&pid_002f") == std::wstring::npos) continue;
        HANDLE dev = CreateFileW(d->path, GENERIC_READ|GENERIC_WRITE, 3, nullptr, OPEN_EXISTING, 0, nullptr);
        if (dev == INVALID_HANDLE_VALUE) { printf("open failed gle=%lu\n", GetLastError()); continue; }
        PHIDP_PREPARSED_DATA prep = nullptr;
        if (!HidD_GetPreparsedData(dev, &prep)) { CloseHandle(dev); continue; }
        HIDP_CAPS caps{}; HidP_GetCaps(prep, &caps); HidD_FreePreparsedData(prep);
        if (caps.UsagePage != 0xFF00 || caps.FeatureReportByteLength != 8) { CloseHandle(dev); continue; }
        printf("channel open. 3 reads, 2s apart:\n");
        for (int k = 0; k < 3; ++k) {
            BYTE req[8] = {0x05,0x90,0,0,0,0,0,0};
            BYTE res[8] = {0x05};
            BOOL okS = HidD_SetFeature(dev, req, 8);
            BOOL okG = HidD_GetFeature(dev, res, 8);
            printf("  t+%d: Set=%d Get=%d bytes=", k, okS, okG);
            for (int b = 0; b < 8; ++b) printf("%02X ", res[b]);
            printf("\n");
            BYTE req80[8] = {0x05,0x80,0,0,0,0,0,0};
            BYTE res80[8] = {0x05};
            HidD_SetFeature(dev, req80, 8);
            if (HidD_GetFeature(dev, res80, 8)) {
                printf("        state(05 80): ");
                for (int b = 0; b < 8; ++b) printf("%02X ", res80[b]);
                printf("\n");
            }
            if (k < 2) Sleep(2000);
        }
        CloseHandle(dev);
        break;
    }
    SetupDiDestroyDeviceInfoList(set);
    return 0;
}


