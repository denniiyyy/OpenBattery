// settings — tiny ini in %APPDATA%\OpenBattery
#include "store.h"
#include <shlobj.h>
#include <fstream>

static std::wstring IniPath() {
    wchar_t appdata[MAX_PATH];
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appdata);
    std::wstring dir = std::wstring(appdata) + L"\\OpenBattery";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\settings.ini";
}

Settings& Cfg() { static Settings s; return s; }

static bool IsSystemDarkMode() {
    DWORD val = 0;
    DWORD cb = sizeof(val);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &val, &cb) == ERROR_SUCCESS) {
        return val == 0;
    }
    return true;
}

void LoadSettings() {
    auto& c = Cfg();
    wchar_t buf[64];
    auto path = IniPath();
    auto get = [&](const wchar_t* key, const wchar_t* def) {
        GetPrivateProfileStringW(L"settings", key, def, buf, 64, path.c_str());
        return buf;
    };
    c.poll_seconds = _wtoi(get(L"poll_seconds", L"0"));  // 0 = adaptive
    c.warn_percent = _wtoi(get(L"warn_percent", L"20"));
    int dm = _wtoi(get(L"dark_mode", L"2"));             // 0 light, 1 dark, 2 system
    c.dark_mode = (dm == 2) ? IsSystemDarkMode() : (dm != 0);
    c.alert_sound = _wtoi(get(L"alert_sound", L"0")) != 0;
    c.debug_log = _wtoi(get(L"debug_log", L"0")) != 0;
    if (c.poll_seconds > 0 && c.poll_seconds < 5) c.poll_seconds = 5; // clamp manual only
    if (c.warn_percent < 1 || c.warn_percent > 90) c.warn_percent = 20;
}

void SaveSettings() {
    auto& c = Cfg();
    auto path = IniPath();
    auto set = [&](const wchar_t* key, int v) {
        wchar_t b[16]; _itow_s(v, b, 10);
        WritePrivateProfileStringW(L"settings", key, b, path.c_str());
    };
    set(L"poll_seconds", c.poll_seconds);
    set(L"warn_percent", c.warn_percent);
    set(L"dark_mode", c.dark_mode ? 1 : 0);
    set(L"alert_sound", c.alert_sound ? 1 : 0);
    set(L"debug_log", c.debug_log ? 1 : 0);
}

// persist the mouse's last known level per source so it survives an app restart
void SaveLastLevel(const std::wstring& source, int pct) {
    auto path = IniPath();
    std::wstring key = L"last_level_" + source;
    wchar_t b[16]; _itow_s(pct, b, 10);
    WritePrivateProfileStringW(L"battery", key.c_str(), b, path.c_str());
}

int LoadLastLevel(const std::wstring& source) {
    auto path = IniPath();
    std::wstring key = L"last_level_" + source;
    int val = GetPrivateProfileIntW(L"battery", key.c_str(), -1, path.c_str());
    if (val < 0 && source == L"pulse-elite") {
        val = GetPrivateProfileIntW(L"battery", L"last_level", -1, path.c_str());
    }
    return val;
}

static constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr const wchar_t* kRunValue = L"OpenBattery";

bool IsAutostartEnabled() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, cb = 0;
    LSTATUS rc = RegQueryValueExW(k, kRunValue, nullptr, &type, nullptr, &cb);
    RegCloseKey(k);
    return rc == ERROR_SUCCESS && type == REG_SZ && cb > sizeof(wchar_t);
}

bool SetAutostart(bool enable) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;
    LSTATUS rc = ERROR_SUCCESS;
    if (enable) {
        wchar_t exe[MAX_PATH]{};
        DWORD len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            RegCloseKey(k);
            return false;
        }
        std::wstring cmd = L"\"" + std::wstring(exe, len) + L"\"";
        rc = RegSetValueExW(k, kRunValue, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(k, kRunValue);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(k);
    return rc == ERROR_SUCCESS;
}
