#include "ajazz.h"
#include <cstdio>

static const char* StatusName(ajazz::PollStatus s) {
    switch (s) {
    case ajazz::PollStatus::NotPresent:   return "NotPresent";
    case ajazz::PollStatus::Disconnected: return "Disconnected";
    case ajazz::PollStatus::Ok:           return "Ok";
    }
    return "Unknown";
}

int main() {
    for (int i = 0; i < 3; ++i) {
        auto res = ajazz::PollWithStatus();
        if (res.status == ajazz::PollStatus::Ok) {
            std::printf("Poll %d: %s %d%% charging=%d\n",
                        i + 1, StatusName(res.status),
                        res.reading.percent, res.reading.charging ? 1 : 0);
        } else {
            std::printf("Poll %d: %s\n", i + 1, StatusName(res.status));
        }
        Sleep(200);
    }
    return 0;
}
