// OpenBattery — entry point: message window, poll worker, tray, flyout, alerts
// C++20 / Win32 / C++/WinRT. No frameworks. Build: see CMakeLists.txt
#include <windows.h>
#include <shellapi.h>
#include <atomic>
#include <thread>
#include <chrono>
#include "store.h"
#include "sinowealth.h"
#include "ajazz.h"
#include "tray.h"
#include "flyout.h"
#include <cstdio>

void PollBluetoothDevices();

BatteryStore& Store() { static BatteryStore s; return s; }

// debug log — %APPDATA%\OpenBattery\debug.log (opt-in via debug_log=1 in settings.ini)
static void DebugLog(const char* fmt, ...) {
    if (!Cfg().debug_log) return;
    static std::mutex mu;
    static HANDLE f = nullptr;
    std::lock_guard<std::mutex> lk(mu);
    if (!f) {
        wchar_t p[MAX_PATH];
        if (GetEnvironmentVariableW(L"APPDATA", p, MAX_PATH)) {
            std::wstring dir = std::wstring(p) + L"\\OpenBattery";
            CreateDirectoryW(dir.c_str(), nullptr);
            f = CreateFileW((dir + L"\\debug.log").c_str(), FILE_APPEND_DATA | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (f && f != INVALID_HANDLE_VALUE) {
                LARGE_INTEGER sz{};
                if (GetFileSizeEx(f, &sz) && sz.QuadPart > 64 * 1024) {
                    SetFilePointer(f, 0, nullptr, FILE_BEGIN);
                    SetEndOfFile(f);
                } else {
                    SetFilePointer(f, 0, nullptr, FILE_END);
                }
            }
        }
    }
    if (f && f != INVALID_HANDLE_VALUE) {
        char line[512];
        SYSTEMTIME st; GetLocalTime(&st);
        int n = _snprintf_s(line, sizeof(line) - 2, _TRUNCATE,
                            "[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);
        if (n < 0) n = 0;
        va_list ap; va_start(ap, fmt);
        _vsnprintf_s(line + n, sizeof(line) - n - 2, _TRUNCATE, fmt, ap);
        va_end(ap);
        size_t len = strlen(line);
        line[len] = '\r'; line[len + 1] = '\n';
        DWORD wr = 0;
        WriteFile(f, line, (DWORD)(len + 2), &wr, nullptr);
    }
}

static HWND g_msgWnd = nullptr;
static HWND g_taskbarTray = nullptr; // tray area window for flyout anchoring
static HANDLE g_wakeEvent = nullptr; // wakes PollWorker for manual refresh / clean exit
static std::atomic<bool> g_stop{false};
static std::atomic<int> g_lastSavedPulse{-1};
static std::atomic<int> g_lastSavedAjazz{-1};

// ---- poll worker ----
// Adaptive interval (polling costs nothing on the mouse side — the dongle
// answers from cache without waking it):
//   connected, > 20%  -> 90 s
//   connected, <= 20% -> 30 s (tight cadence for low-battery warnings)
//   unknown           -> 30 s for the first 5 polls (quick pickup window), then a
//                        5-min slow probe until the mouse answers again
static int AdaptiveInterval(std::optional<int> pct, int lastTier, unsigned unknownStreak) {
    if (!pct || *pct <= 0) {
        // disconnected: fast for the pickup window, then back off
        return unknownStreak < 5 ? 30 : 300;
    }
    (void)lastTier;
    return *pct <= 20 ? 30 : 90;
}

static void PollWorker() {
    using namespace std::chrono;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool alerted = false;
    bool firstPoll = true;
    int tier = 2;          // start fast until first reading lands
    unsigned unknownStreak = 0;
    bool pulseWasDisconnected = false;
    unsigned pulseOkStreak = 0;
    bool seenPulse = false;
    bool seenAjazz = false;
    Store().ForEachMutable([&](DeviceBattery& e) {
        if (e.source == L"pulse-elite") seenPulse = true;
        if (e.source == L"aj139-v2-mc") seenAjazz = true;
    });
    while (!g_stop.load()) {
        std::optional<int> bestMousePct;

        // Tecware Pulse Elite (SINOWEALTH receiver)
        auto pulse = sinowealth::PollWithStatus();
        if (firstPoll && pulse.status == sinowealth::PollStatus::Disconnected && !g_stop.load()) {
            // brief retry on cold launch in case the receiver cache is still settling
            WaitForSingleObject(g_wakeEvent, 500);
            if (g_stop.load()) break;
            pulse = sinowealth::PollWithStatus();
        }
        if (pulse.status != sinowealth::PollStatus::NotPresent || seenPulse) {
            std::optional<int> pct = (pulse.status == sinowealth::PollStatus::Ok)
                ? std::optional<int>(pulse.percent)
                : std::nullopt;
            DebugLog("pulse-elite poll: %s", pct ? std::to_string(*pct).c_str() : "null");
            // the receiver's presence flag lags the real power state by 1-2 minutes
            // and re-asserts "present + cached level" after power-off (observed:
            // null then 72% one cycle later while the mouse was still off). After a
            // disconnect, require successful reads on TWO CONSECUTIVE poll cycles
            // before trusting the link again — a sub-second recheck cannot defeat
            // a minutes-long lag window.
            if (!pct) {
                pulseWasDisconnected = true;
                pulseOkStreak = 0;
            } else if (pulseWasDisconnected) {
                if (++pulseOkStreak < 2) {
                    DebugLog("pulse-elite reconnect candidate (%u/2) — staying disconnected", pulseOkStreak);
                    pct = std::nullopt;
                } else {
                    DebugLog("pulse-elite reconnect confirmed (%u consecutive cycles)", pulseOkStreak);
                    pulseWasDisconnected = false;
                    pulseOkStreak = 0;
                }
            }
            if (pct) {
                seenPulse = true;
                DeviceBattery d;
                d.name = L"Pulse Elite";
                d.source = L"pulse-elite";
                d.percent = pct;
                d.connected = true;
                FILETIME ft; GetSystemTimeAsFileTime(&ft);
                d.last_seen = ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
                Store().Set(d);
                // only write settings.ini when the percentage actually changes
                if (*pct != g_lastSavedPulse.load()) {
                    g_lastSavedPulse.store(*pct);
                    SaveLastLevel(L"pulse-elite", *pct);
                }
                if (!bestMousePct || *pct < *bestMousePct) bestMousePct = *pct;
            } else {
                // keep the last-known level; the flyout shows it as "last known"
                // while the mouse sleeps. Only mark the link down.
                DeviceBattery d;
                d.name = L"Pulse Elite";
                d.source = L"pulse-elite";
                d.connected = false;
                Store().ForEachMutable([&](DeviceBattery& e) {
                    if (e.source == d.source) { d.percent = e.percent; d.last_seen = e.last_seen; }
                });
                Store().Set(d);
            }
        }

        // Ajazz AJ139 V2 MC (USB wired or 2.4G dongle)
        auto aj = ajazz::PollWithStatus();
        if (firstPoll && aj.status == ajazz::PollStatus::Disconnected && !g_stop.load()) {
            WaitForSingleObject(g_wakeEvent, 500);
            if (g_stop.load()) break;
            aj = ajazz::PollWithStatus();
        }
        if (aj.status != ajazz::PollStatus::NotPresent || seenAjazz) {
            if (aj.status == ajazz::PollStatus::Ok) {
                const auto& reading = aj.reading;
                DebugLog("aj139-v2-mc poll: %d%% (charging=%d)",
                         reading.percent, reading.charging ? 1 : 0);
                seenAjazz = true;
                DeviceBattery d;
                d.name = L"AJ139 V2 MC";
                d.source = L"aj139-v2-mc";
                d.percent = reading.percent;
                d.charging = reading.charging;
                d.connected = true;
                FILETIME ft; GetSystemTimeAsFileTime(&ft);
                d.last_seen = ((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
                Store().Set(d);
                if (reading.percent != g_lastSavedAjazz.load()) {
                    g_lastSavedAjazz.store(reading.percent);
                    SaveLastLevel(L"aj139-v2-mc", reading.percent);
                }
                if (!bestMousePct || reading.percent < *bestMousePct)
                    bestMousePct = reading.percent;
            } else {
                DebugLog("aj139-v2-mc poll: null");
                DeviceBattery d;
                d.name = L"AJ139 V2 MC";
                d.source = L"aj139-v2-mc";
                d.connected = false;
                d.charging = false;
                Store().ForEachMutable([&](DeviceBattery& e) {
                    if (e.source == d.source) { d.percent = e.percent; d.last_seen = e.last_seen; }
                });
                Store().Set(d);
            }
        }

        // bluetooth devices
        try { PollBluetoothDevices(); } catch (...) {}

        if (firstPoll && !bestMousePct) {
            DebugLog("startup: no supported wireless mouse detected / disconnected");
            tray::ShowBalloon(L"Mouse not detected",
                              L"No supported wireless mouse detected or mouse is disconnected.",
                              NIIF_INFO);
        }

        // low-battery alert (hysteresis: reset when recharged above threshold+5)
        auto low = Store().Lowest();
        if (low && *low <= Cfg().warn_percent && !alerted) {
            alerted = true;
            Store().ForEachMutable([](DeviceBattery& d) {
                if (d.percent && d.connected && !d.charging && *d.percent <= Cfg().warn_percent)
                    d.alert_sent = true;
            });
            wchar_t msg[256];
            wsprintfW(msg, L"Battery is at %d%% — time to charge.", *low);
            tray::ShowBalloon(L"Low battery", msg);
            if (Cfg().alert_sound) MessageBeep(MB_ICONWARNING);
        } else if (low && *low > Cfg().warn_percent + 5) {
            alerted = false;
            Store().ForEachMutable([](DeviceBattery& d) { d.alert_sent = false; });
        }

        PostMessageW(g_msgWnd, tray::WM_UPDATEICON, 0, 0);
        if (firstPoll) {
            firstPoll = false;
            // trim startup pages once after initial poll completes
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
        }
        if (bestMousePct) unknownStreak = 0;
        else              ++unknownStreak;
        int interval = Cfg().poll_seconds > 0
            ? Cfg().poll_seconds
            : AdaptiveInterval(bestMousePct, tier, unknownStreak);
        tier = interval >= 300 ? 0 : interval >= 90 ? 1 : 2;
        DebugLog("next poll in %ds (tier=%d%s)", interval, tier,
                 unknownStreak ? ", disconnected" : "");
        WaitForSingleObject(g_wakeEvent, (DWORD)(interval * 1000));
    }
    CoUninitialize();
}

static void ForceRefresh() {
    // wake the single PollWorker thread — no extra threads, no HID handle races
    if (g_wakeEvent) SetEvent(g_wakeEvent);
}

// ---- message window ----
static LRESULT CALLBACK MsgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case tray::WM_UPDATEICON:
        tray::UpdateIcon();
        flyout::ResizeIfVisible();
        return 0;
    case WM_COMMAND:
        if (w == tray::IDM_EXIT) {
            Shell_NotifyIconW(NIM_DELETE, &tray::g_nid);
            tray::ReleaseIcon();
            PostQuitMessage(0);
            return 0;
        }
        if (w == tray::IDM_REFRESH) { ForceRefresh(); return 0; }
        if (w == tray::IDM_AUTOSTART) {
            bool next = !IsAutostartEnabled();
            SetAutostart(next);
            DebugLog("autostart %s", next ? "enabled" : "disabled");
            return 0;
        }
        break;
    case tray::WM_TRAYICON: {
        switch (LOWORD(l)) {
        case WM_LBUTTONUP:
        case NIN_SELECT:
            // fresh data at open time: the receiver can lag ~1-2 min behind the
            // real power state, so re-poll as the popup opens (it repaints when
            // the async refresh lands via WM_UPDATEICON)
            ForceRefresh();
            flyout::ShowNearTray(g_taskbarTray);
            break;
        case WM_CONTEXTMENU:
        case WM_RBUTTONUP:
            // menu owner must be a foreground-capable window — message-only
            // windows silently fail in TrackPopupMenu
            tray::ShowContextMenu(flyout::g_hwnd ? flyout::g_hwnd : h);
            break;
        }
        return 0;
    }
    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &tray::g_nid);
        tray::ReleaseIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, LPWSTR, int) {
    // single instance: a second launch silently exits. The mutex lives until
    // process death, so no manual cleanup is needed.
    HANDLE inst = CreateMutexW(nullptr, TRUE, L"OpenBatterySingleInstance");
    if (!inst || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (inst) CloseHandle(inst);
        return 0;
    }
    // Windows 11 Efficiency Mode (EcoQoS) + below-normal priority: stay on E-cores
    // and never contend with foreground apps or games
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    PROCESS_POWER_THROTTLING_STATE pts{};
    pts.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pts.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pts.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pts, sizeof(pts));

    // per-monitor DPI aware: render in physical pixels, no DWM bitmap stretching
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    LoadSettings();
    // seed the store with persisted last-known levels for connected receivers so
    // the flyout has something to show before the first poll lands (mouse asleep at launch)
    auto seedLast = [](const wchar_t* name, const wchar_t* source, std::atomic<int>& cache) {
        if (int last = LoadLastLevel(source); last > 0) {
            cache.store(last);
            DeviceBattery d;
            d.name = name;
            d.source = source;
            d.percent = last;
            d.connected = false;
            Store().Set(d);
        }
    };
    if (sinowealth::IsPresent()) seedLast(L"Pulse Elite", L"pulse-elite", g_lastSavedPulse);
    if (ajazz::IsPresent())      seedLast(L"AJ139 V2 MC", L"aj139-v2-mc", g_lastSavedAjazz);
    DebugLog("OpenBattery started, poll=%s warn=%d%%",
             Cfg().poll_seconds > 0 ? std::to_string(Cfg().poll_seconds).c_str() : "adaptive",
             Cfg().warn_percent);

    WNDCLASSW wc{};
    wc.lpfnWndProc = MsgProc;
    wc.hInstance = hi;
    wc.lpszClassName = L"OpenBatteryMsg";
    RegisterClassW(&wc);
    g_msgWnd = CreateWindowExW(0, wc.lpszClassName, L"OpenBattery", 0,
                               0, 0, 0, 0, HWND_MESSAGE, nullptr, hi, nullptr);

    // tray icon
    tray::g_nid.cbSize = sizeof(tray::g_nid);
    tray::g_nid.hWnd = g_msgWnd;
    tray::g_nid.uID = 1;
    tray::g_nid.uCallbackMessage = tray::WM_TRAYICON;
    tray::g_nid.uFlags = NIF_MESSAGE;
    Shell_NotifyIconW(NIM_ADD, &tray::g_nid);
    // modern tray behavior: right-click arrives as WM_CONTEXTMENU (legacy otherwise
    // sends WM_RBUTTONUP, which the handler doesn't watch — that's why Exit seemed dead)
    NOTIFYICONDATA nidv = tray::g_nid;
    nidv.uVersion = 4;
    Shell_NotifyIconW(NIM_SETVERSION, &nidv);

    // anchor: taskbar's tray notify area
    HWND shell = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (shell) {
        // TrayNotifyWnd hosts the icons; fall back to taskbar if not found
        g_taskbarTray = FindWindowExW(shell, nullptr, L"TrayNotifyWnd", nullptr);
        if (!g_taskbarTray) g_taskbarTray = shell;
    }

    flyout::Create(hi);
    tray::UpdateIcon();

    g_wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::thread worker(PollWorker);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_stop.store(true);
    if (g_wakeEvent) SetEvent(g_wakeEvent);
    if (worker.joinable()) worker.join();
    if (g_wakeEvent) CloseHandle(g_wakeEvent);
    if (tray::g_gdipToken) Gdiplus::GdiplusShutdown(tray::g_gdipToken);
    CoUninitialize();
    CloseHandle(inst);
    return 0;
}
