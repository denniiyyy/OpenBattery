// Ajazz AJ139 V2 MC battery provider (USB wired A8A4:2255 & 2.4G dongle A8A5:2255)
// protocol (verified on hardware): usage page 0xFF01, usage 0x0010,
//   65-byte input/output reports (report ID 0x00 + 64-byte payload)
//   out: [00 55 30 A5 2E 2E 00 ...] -> in: [00 AA 30 A5 ... <pct@9> <chg@10> ...]
#pragma once
#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cwctype>
#include <optional>
#include <string>
#include <vector>

namespace ajazz {

struct Reading {
    int percent = 0;
    bool charging = false;
};

enum class PollStatus {
    NotPresent,
    Disconnected,
    Ok,
};

struct PollResult {
    PollStatus status = PollStatus::NotPresent;
    Reading reading{};
};

struct Handle {
    HANDLE dev = nullptr;

    ~Handle() { Close(); }
    void Close() {
        if (dev) {
            CloseHandle(dev);
            dev = nullptr;
        }
    }
};

inline std::vector<std::wstring> EnumerateCandidatePaths() {
    std::vector<std::wstring> wired;
    std::vector<std::wstring> wireless;

    const GUID hidGuid = {0x4d1e55b2, 0xf16f, 0x11cf, {0x88,0xcb,0x00,0x11,0x11,0x00,0x00,0x30}};
    HDEVINFO set = SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return wired;

    for (DWORD i = 0; ; ++i) {
        SP_DEVICE_INTERFACE_DATA did{};
        did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, &did))
            break;

        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &did, nullptr, 0, &need, nullptr);
        if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;

        std::vector<BYTE> buf(need);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &did, detail, need, nullptr, nullptr))
            continue;

        std::wstring path = detail->DevicePath;
        std::wstring low = path;
        for (auto& c : low) c = static_cast<wchar_t>(std::towlower(c));

        if (low.find(L"vid_a8a4&pid_2255") != std::wstring::npos) {
            wired.push_back(std::move(path));
        } else if (low.find(L"vid_a8a5&pid_2255") != std::wstring::npos) {
            wireless.push_back(std::move(path));
        }
    }
    SetupDiDestroyDeviceInfoList(set);

    // Prefer USB wired interface when both cable and 2.4G dongle are attached.
    wired.insert(wired.end(), wireless.begin(), wireless.end());
    return wired;
}

inline HANDLE OpenIfVendorCollection(const std::wstring& path) {
    HANDLE dev = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (dev == INVALID_HANDLE_VALUE) return nullptr;

    PHIDP_PREPARSED_DATA prep = nullptr;
    if (!HidD_GetPreparsedData(dev, &prep)) {
        CloseHandle(dev);
        return nullptr;
    }
    HIDP_CAPS caps{};
    NTSTATUS status = HidP_GetCaps(prep, &caps);
    HidD_FreePreparsedData(prep);

    if (status == HIDP_STATUS_SUCCESS &&
        caps.UsagePage == 0xFF01 &&
        caps.Usage == 0x0010 &&
        caps.InputReportByteLength == 65 &&
        caps.OutputReportByteLength == 65) {
        return dev;
    }
    CloseHandle(dev);
    return nullptr;
}

inline bool IsPresent() {
    for (const auto& path : EnumerateCandidatePaths()) {
        HANDLE dev = OpenIfVendorCollection(path);
        if (dev) {
            CloseHandle(dev);
            return true;
        }
    }
    return false;
}

inline bool OverlappedWrite(HANDLE dev, const BYTE* data, DWORD len, DWORD timeoutMs) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev) return false;

    OVERLAPPED ov{};
    ov.hEvent = ev;
    DWORD written = 0;
    BOOL ok = WriteFile(dev, data, len, &written, &ov);
    if (!ok) {
        if (GetLastError() != ERROR_IO_PENDING) {
            CloseHandle(ev);
            return false;
        }
        DWORD wait = WaitForSingleObject(ev, timeoutMs);
        if (wait != WAIT_OBJECT_0) {
            CancelIoEx(dev, &ov);
            GetOverlappedResult(dev, &ov, &written, TRUE);
            CloseHandle(ev);
            return false;
        }
        ok = GetOverlappedResult(dev, &ov, &written, FALSE);
    }
    CloseHandle(ev);
    return ok && written == len;
}

inline std::optional<Reading> ReadBattery(HANDLE dev) {
    HidD_FlushQueue(dev);

    BYTE req[65]{};
    req[0] = 0x00; // Windows report ID
    req[1] = 0x55;
    req[2] = 0x30; // CMD: battery
    req[3] = 0xA5; // HEAD: read
    req[5] = 0x2E; // LEN
    unsigned sum = 0;
    for (size_t i = 5; i < sizeof(req); ++i) sum += req[i];
    req[4] = static_cast<BYTE>(sum & 0xFF);

    if (!OverlappedWrite(dev, req, sizeof(req), 500))
        return std::nullopt;

    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev) return std::nullopt;

    std::optional<Reading> result;
    const ULONGLONG deadline = GetTickCount64() + 600;
    while (true) {
        ULONGLONG now = GetTickCount64();
        if (now >= deadline) break;
        DWORD remaining = static_cast<DWORD>(deadline - now);

        ResetEvent(ev);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        BYTE resp[65]{};
        DWORD read = 0;
        BOOL ok = ReadFile(dev, resp, sizeof(resp), &read, &ov);
        if (!ok) {
            if (GetLastError() != ERROR_IO_PENDING) break;
            DWORD wait = WaitForSingleObject(ev, remaining);
            if (wait != WAIT_OBJECT_0) {
                CancelIoEx(dev, &ov);
                GetOverlappedResult(dev, &ov, &read, TRUE);
                break;
            }
            if (!GetOverlappedResult(dev, &ov, &read, FALSE)) break;
        }

        // Ignore unsolicited reports (e.g. AA FA ...) and match CMD 0x30.
        if (read >= 11 && resp[1] == 0xAA && resp[2] == 0x30) {
            int pct = static_cast<int>(resp[9]);
            if (pct > 0 && pct <= 100) {
                result = Reading{pct, resp[10] != 0};
            }
            break;
        }
    }

    CloseHandle(ev);
    return result;
}

inline PollResult PollWithStatus() {
    static Handle cached;
    if (cached.dev) {
        if (auto r = ReadBattery(cached.dev))
            return {PollStatus::Ok, *r};
        cached.Close();
    }

    bool foundAny = false;
    for (const auto& path : EnumerateCandidatePaths()) {
        HANDLE dev = OpenIfVendorCollection(path);
        if (!dev) continue;
        foundAny = true;
        if (auto r = ReadBattery(dev)) {
            cached.dev = dev;
            return {PollStatus::Ok, *r};
        }
        CloseHandle(dev);
    }
    return {foundAny ? PollStatus::Disconnected : PollStatus::NotPresent, {}};
}

inline std::optional<Reading> Poll() {
    auto res = PollWithStatus();
    if (res.status == PollStatus::Ok) return res.reading;
    return std::nullopt;
}

} // namespace ajazz
