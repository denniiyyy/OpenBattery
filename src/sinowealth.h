// SINOWEALTH receiver battery provider (Tecware Pulse Elite 2.4G dongle)
// protocol (verified on hardware): usage page 0xFF00 collection, 8-byte feature reports,
//   set [05 90 00 00 00 00 00 00] -> get [05 90 11 <pct> 00 00 00 00]
// full notes: ../PROTOCOL.md
#pragma once
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <string>
#include <vector>
#include <optional>

namespace sinowealth {

struct Handle {
    HANDLE dev = nullptr;

    ~Handle() { Close(); }
    void Close() {
        if (dev) { CloseHandle(dev); dev = nullptr; }
    }
};

// implementations first, then the cached poll entry point
inline std::optional<int> Poll();

// ---- implementation ----

inline bool OpenChannel(Handle& h) {
    const GUID hidGuid = {0x4d1e55b2, 0xf16f, 0x11cf, {0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};
    HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return false;

    struct SP_DID { DWORD cbSize; GUID ifc; DWORD flags; ULONG_PTR res; };
    struct SPIDD { DWORD cbSize; wchar_t path[260]; };

    bool found = false;
    for (DWORD i = 0; !found; ++i) {
        SP_DID did{};
        did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i,
                                         reinterpret_cast<SP_DEVICE_INTERFACE_DATA*>(&did)))
            break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set,
            reinterpret_cast<SP_DEVICE_INTERFACE_DATA*>(&did), nullptr, 0, &need, nullptr);
        if (need < 8) continue;
        std::vector<BYTE> buf(need);
        auto* d = reinterpret_cast<SPIDD*>(buf.data());
        d->cbSize = 8;   // required: DWORD + one wchar of the path buffer
        if (!SetupDiGetDeviceInterfaceDetailW(set,
                reinterpret_cast<SP_DEVICE_INTERFACE_DATA*>(&did),
                reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(d), need, nullptr, nullptr))
            continue;

        std::wstring low = d->path;
        for (auto& c : low) c = (wchar_t)tolower(c);
        if (low.find(L"vid_258a&pid_002f") == std::wstring::npos) continue;

        HANDLE dev = CreateFileW(d->path, GENERIC_READ | GENERIC_WRITE, 3,
                                 nullptr, OPEN_EXISTING, 0, nullptr);
        if (dev == INVALID_HANDLE_VALUE) continue;

        // confirm this is the 0xFF00 / 8-byte-feature command collection
        PHIDP_PREPARSED_DATA prep = nullptr;
        if (!HidD_GetPreparsedData(dev, &prep)) { CloseHandle(dev); continue; }
        HIDP_CAPS caps{};
        HidP_GetCaps(prep, &caps);
        HidD_FreePreparsedData(prep);
        if (caps.UsagePage == 0xFF00 && caps.FeatureReportByteLength == 8) {
            h.dev = dev;
            found = true;
        } else {
            CloseHandle(dev);
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

inline std::optional<int> ReadBattery(HANDLE dev) {
    // presence check first: the receiver answers the battery command with a
    // CACHED level even when the mouse is off (verified: 05 90 11 46 with mouse
    // powered down). 05 80 returns 05 80 00 01 when no mouse, 05 80 01 01 when
    // present (PROTOCOL.md observed the 01 variant from the vendor app).
    BYTE sreq[8] = {0x05, 0x80, 0, 0, 0, 0, 0, 0};
    BYTE sres[8] = {0x05};
    if (!HidD_SetFeature(dev, sreq, sizeof(sreq))) return std::nullopt;
    if (!HidD_GetFeature(dev, sres, sizeof(sres))) return std::nullopt;
    if (sres[0] != 0x05 || sres[1] != 0x80) return std::nullopt;
    if (sres[2] != 0x01) return std::nullopt;   // mouse not present

    BYTE req[8] = {0x05, 0x90, 0, 0, 0, 0, 0, 0};
    if (!HidD_SetFeature(dev, req, sizeof(req))) return std::nullopt;
    BYTE res[8] = {0x05, 0, 0, 0, 0, 0, 0, 0};
    if (!HidD_GetFeature(dev, res, sizeof(res))) return std::nullopt;
    if (res[0] != 0x05 || res[1] != 0x90) return std::nullopt;
    int pct = (int)res[3];
    // 0 = receiver cache not yet populated at boot / mouse asleep; treat as undetected
    if (pct <= 0 || pct > 100) return std::nullopt;
    return pct;
}

inline std::optional<int> Poll() {
    static Handle cached;
    if (!cached.dev) {
        if (!OpenChannel(cached)) return std::nullopt;
    }
    auto pct = ReadBattery(cached.dev);
    if (!pct) cached.Close();   // device may have moved ports — reopen next cycle
    return pct;
}

} // namespace sinowealth
