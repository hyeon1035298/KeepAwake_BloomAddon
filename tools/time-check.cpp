// SPDX-License-Identifier: GPL-3.0-only
// The checks of mod/awake_time.h (tools/time-check.sh). The exit code is the number of failed ones.
#include <cmath>
#include <cstdio>

#include "../mod/awake_time.h"

namespace {

int g_checks, g_failed;

void Same(const char* what, const std::wstring& got, const std::wstring& wanted) {
    g_checks++;
    if (got == wanted) return;
    g_failed++;
    printf("FAIL %s: \"%ls\", not \"%ls\"\n", what, got.c_str(), wanted.c_str());
}

void Same(const char* what, double got, double wanted) {
    g_checks++;
    if (std::abs(got - wanted) < 1e-9) return;
    g_failed++;
    printf("FAIL %s: %g, not %g\n", what, got, wanted);
}

constexpr int64_t kSecond = 1000, kMinute = 60 * kSecond, kHour = 60 * kMinute, kDay = 24 * kHour;
constexpr int64_t kUntilOff = -1;

// 2026-01-04 00:00 UTC, milliseconds since 1970.
constexpr int64_t kMidnight = 1767484800000;

// Nine hours ahead of UTC all year, wherever the check runs.
const TIME_ZONE_INFORMATION kAhead{.Bias = -9 * 60};
// An hour ahead, two from the last Sunday of March at 2:00 to the last of October at 3:00.
const TIME_ZONE_INFORMATION kSummer{.Bias = -60,
                                    .StandardDate = {0, 10, 0, 5, 3, 0, 0, 0},
                                    .DaylightDate = {0, 3, 0, 5, 2, 0, 0, 0},
                                    .DaylightBias = -60};

}  // namespace

int main() {
    using namespace awake;

    Same("a session just started", Countdown(kHour), L"1:00:00");
    Same("a moment later", Countdown(kHour - 1), L"1:00:00");
    Same("a second later", Countdown(kHour - kSecond), L"59:59");
    Same("under an hour", Countdown(48 * kMinute + 40 * kSecond), L"48:40");
    Same("over an hour", Countdown(kHour + 23 * kMinute + 45 * kSecond), L"1:23:45");
    Same("the longest", Countdown(kDay), L"24:00:00");
    Same("the last second", Countdown(1), L"0:01");
    Same("the end", Countdown(0), L"0:00");

    Same("share at the start", ShareLeft(kHour, 60), 1);
    Same("share of an hour", ShareLeft(45 * kMinute, 60), 0.75);
    Same("share of a day", ShareLeft(6 * kHour, 24 * 60), 0.25);
    Same("share at the end", ShareLeft(0, 60), 0);
    Same("share until turned off", ShareLeft(kUntilOff, 0), 0);
    Same("share of more than was picked", ShareLeft(2 * kHour, 60), 1);
    Same("share of an unknown length", ShareLeft(kHour, 0), 1);

    // 12:11:20 with 48:40 to go
    int64_t noon = kMidnight - 9 * kHour + 12 * kHour + 11 * kMinute + 20 * kSecond;
    Same("end the same day", TimeOfDay(noon + 48 * kMinute + 40 * kSecond, &kAhead), L"13:00");
    Same("end a hair before the minute", TimeOfDay(noon + 48 * kMinute + 40 * kSecond - 500, &kAhead), L"13:00");
    Same("end within the minute", TimeOfDay(noon + 48 * kMinute + 39 * kSecond, &kAhead), L"12:59");
    // 23:50 for half an hour, an hour and a day
    int64_t late = kMidnight - 9 * kHour + 23 * kHour + 50 * kMinute;
    Same("end past midnight", TimeOfDay(late + 30 * kMinute, &kAhead), L"00:20");
    Same("end at midnight", TimeOfDay(late + 10 * kMinute, &kAhead), L"00:00");
    Same("end a day on", TimeOfDay(late + kDay, &kAhead), L"23:50");
    // the share does not know of midnight: half an hour of an hour from 23:50 on
    Same("share past midnight", ShareLeft(30 * kMinute, 60), 0.5);
    // 2026-03-29 01:30 for an hour: the clocks go from 2:00 to 3:00 meanwhile
    int64_t spring = kMidnight + 84 * kDay + 30 * kMinute;
    Same("before the clocks change", TimeOfDay(spring, &kSummer), L"01:30");
    Same("end after the clocks changed", TimeOfDay(spring + kHour, &kSummer), L"03:30");

    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed;
}
