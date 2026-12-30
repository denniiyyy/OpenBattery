// OpenBattery — common types + battery store
#pragma once
#include <string>
#include <vector>
#include <mutex>
#include <functional>
#include <optional>

struct DeviceBattery {
    std::wstring name;
    std::wstring source;        // "bluetooth" | "pulse-elite"
    std::optional<int> percent; // nullopt = never seen; stale value persists when asleep
    bool connected = false;
    bool charging = false;
    bool alert_sent = false;    // runtime: low-battery alert fired
    // last time a live reading was taken (FILETIME, 0 = never). Lets the flyout
    // mark a percentage as "last known" while the device sleeps.
    unsigned long long last_seen = 0;
};

// shared store, polled by the worker thread, read by tray + flyout
class BatteryStore {
public:
    void Set(const DeviceBattery& d) {
        std::lock_guard<std::mutex> lk(m_);
        for (auto& e : devs_) {
            if (e.source == d.source && e.name == d.name) { e = d; return; }
        }
        devs_.push_back(d);
    }
    std::vector<DeviceBattery> Snapshot() const {
        std::lock_guard<std::mutex> lk(m_);
        return devs_;
    }
    // lowest non-null level among connected, non-charging devices, nullopt if none
    std::optional<int> Lowest() const {
        std::lock_guard<std::mutex> lk(m_);
        std::optional<int> low;
        for (auto& d : devs_) {
            if (!d.percent || !d.connected || d.charging) continue;
            if (!low || *d.percent < *low) low = *d.percent;
        }
        return low;
    }
    // like Lowest(), but falls back to the last-known level of a sleeping
    // device when nothing is live — lets the tray keep showing a number.
    std::optional<int> LowestOrLast() const {
        std::lock_guard<std::mutex> lk(m_);
        std::optional<int> low;
        for (auto& d : devs_) {
            if (!d.percent) continue;
            if (!low || *d.percent < *low) low = *d.percent;
        }
        return low;
    }
    void ForEachMutable(const std::function<void(DeviceBattery&)>& fn) {
        std::lock_guard<std::mutex> lk(m_);
        for (auto& d : devs_) fn(d);
    }

private:
    mutable std::mutex m_;
    std::vector<DeviceBattery> devs_;
};

BatteryStore& Store();

// settings (settings.ini in %APPDATA%\OpenBattery)
struct Settings {
    int poll_seconds = 0;       // 0 = adaptive (tiers by battery level); >0 = fixed override
    int warn_percent = 20;
    bool dark_mode = true;      // follow system by default: 0=light 1=dark 2=system
    bool alert_sound = false;
    bool debug_log = false;     // off by default to avoid idle disk writes
};
Settings& Cfg();
void LoadSettings();
void SaveSettings();
// last-known mouse level, persisted per source across restarts (see settings.cpp)
void SaveLastLevel(const std::wstring& source, int pct);
int LoadLastLevel(const std::wstring& source);
// Windows login autostart (HKCU\...\Run\OpenBattery)
bool IsAutostartEnabled();
bool SetAutostart(bool enable);
