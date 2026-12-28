// SPDX-License-Identifier: GPL-3.0-only
// A session's time as the window and the tray show it. No windows and no state of its own, so tools/time-check.cpp
// tries it out without Explorer. Times left are in milliseconds, below 0 for a session that runs until it is turned
// off.
#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>

namespace awake {

// The time left to the second, "48:40" or from an hour on "1:23:45", counted up to the whole second so that it starts
// at what was picked and reads 0:00 only at the end.
inline std::wstring Countdown(int64_t left) {
    int64_t s = std::max<int64_t>(left + 999, 0) / 1000;
    wchar_t text[32];
    if (s >= 3600)
        swprintf_s(text, L"%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
    else
        swprintf_s(text, L"%lld:%02lld", s / 60, s % 60);
    return text;
}

// An indefinite session has no time to count down. A timed one of unknown length still shows as full.
inline double ShareLeft(int64_t left, int minutes) {
    if (left < 0) return 0;
    if (minutes <= 0) return 1;
    return std::min(double(left) / (int64_t(minutes) * 60000), 1.0);
}

// The time of day at `unixMs` (milliseconds since 1970, UTC) as "13:00", in `zone` or, without one, in this PC's. The
// second is rounded: a session of whole minutes ends a few milliseconds beside one.
inline std::wstring TimeOfDay(int64_t unixMs, const TIME_ZONE_INFORMATION* zone = nullptr) {
    ULARGE_INTEGER ticks;
    ticks.QuadPart = uint64_t((unixMs + 500) * 10000 + 116444736000000000);
    FILETIME file{ticks.LowPart, ticks.HighPart};
    SYSTEMTIME utc{}, local{};
    FileTimeToSystemTime(&file, &utc);
    SystemTimeToTzSpecificLocalTime(zone, &utc, &local);
    wchar_t text[8];
    swprintf_s(text, L"%02u:%02u", unsigned(local.wHour), unsigned(local.wMinute));
    return text;
}

}  // namespace awake
