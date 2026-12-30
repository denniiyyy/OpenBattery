// Bluetooth battery provider — reads System.Devices.AepBattery_Level from the
// Windows AEP store (covers BLE Battery Service devices; classic HFP devices
// report there too on Win11). No GATT plumbing needed for v1.
#include "store.h"
#include <algorithm>
#include <vector>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Enumeration.h>

using namespace winrt;
using namespace winrt::Windows::Devices::Enumeration;

void PollBluetoothDevices() {
    try {
        // connected Bluetooth AEPs carrying a battery level
        auto props = single_threaded_vector<hstring>({
            L"System.ItemNameDisplay",
            L"System.Devices.AepBattery_Level",
            L"System.Devices.AepIsConnected",
        });
        const std::wstring query =
            L"System.Devices.Aep.ProtocolId:=\"{e0cbf06c-cd8b-4647-bb8a-263b43f0f974}\" AND "
            L"System.Devices.Aep.IsConnected:=System.StructuredQueryType.Boolean#True";

        auto devs = DeviceInformation::FindAllAsync(query, props).get();
        std::vector<std::wstring> seen;
        for (const auto& di : devs) {
            auto lvl = di.Properties().Lookup(L"System.Devices.AepBattery_Level");
            int v = lvl ? winrt::unbox_value_or<int>(lvl, -1) : -1;
            if (v < 0 || v > 100) continue;
            DeviceBattery d;
            d.name = di.Name().empty() ? L"Bluetooth device" : std::wstring(di.Name());
            d.source = L"bluetooth";
            d.connected = true;
            d.percent = v;
            seen.push_back(d.name);
            Store().Set(d);
        }
        // mark previously-seen Bluetooth devices that are no longer connected
        Store().ForEachMutable([&](DeviceBattery& e) {
            if (e.source == L"bluetooth" &&
                std::find(seen.begin(), seen.end(), e.name) == seen.end()) {
                e.connected = false;
            }
        });
    } catch (...) {
        // radio off / AQS rejected — leave the store untouched
    }
}
