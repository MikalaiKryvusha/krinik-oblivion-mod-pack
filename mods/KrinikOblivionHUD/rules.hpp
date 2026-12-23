// What the clock above the compass shows. No game and no SDK here, tools/pack050/test_hud_clock.py runs it alone.
#pragma once
#include <cmath>

namespace krinik {
constexpr int UNKNOWN = -1;

// The game keeps the hour of the day as a number from 0 to 24. The minute of the day, or UNKNOWN for anything else.
// The seconds are cut off, as on any clock: 14:59:59 is still 14:59.
inline int minuteOfDay(float hour) {
    if (!(hour >= 0.f && hour <= 24.f)) return UNKNOWN;   // also a value that is no number
    // 7.1 is stored as 7.0999999: without the hair 07:06 would show as 07:05 when the hour is set to the minute.
    const int minute = static_cast<int>(static_cast<double>(hour) * 60. + 1e-3);
    return minute >= 24 * 60 ? 0 : minute;
}

// «07:05», five characters and the zero behind them.
inline void clockText(int minute, char (&out)[6]) {
    const int h = minute / 60, m = minute % 60;
    out[0] = static_cast<char>('0' + h / 10);
    out[1] = static_cast<char>('0' + h % 10);
    out[2] = ':';
    out[3] = static_cast<char>('0' + m / 10);
    out[4] = static_cast<char>('0' + m % 10);
    out[5] = 0;
}
}  // namespace krinik
