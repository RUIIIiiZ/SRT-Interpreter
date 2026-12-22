#include "Models.h"
#include "Errors.h"

#include <limits>

namespace srt {

    std::int64_t timeToMs(const Time& time) {
        if (time.hour < 0) {
            throw SemanticError("Time hour must be non-negative");
        }
        if (time.minute < 0 || time.minute > 59) {
            throw SemanticError("Time minute out of range [0, 59]");
        }
        if (time.second < 0 || time.second > 59) {
            throw SemanticError("Time second out of range [0, 59]");
        }
        if (time.msecond < 0 || time.msecond > 999) {
            throw SemanticError("Time millisecond out of range [0, 999]");
        }

        // 最大合法时间 Time{INT_MAX,59,59,999} 约 7.73e15 ms，
        // 远小于 int64_t 上限，计算过程不会溢出。
        return (((static_cast<std::int64_t>(time.hour) * 60 + time.minute) * 60 +
            time.second) * 1000 + time.msecond);
    }

    Time msToTime(std::int64_t totalMs) {
        if (totalMs < 0) {
            throw SemanticError("Cannot convert negative milliseconds to Time");
        }

        constexpr std::int64_t kMsPerSecond = 1000;
        constexpr std::int64_t kSecondsPerMinute = 60;
        constexpr std::int64_t kMinutesPerHour = 60;
        constexpr std::int64_t kMsPerHour =
            kMinutesPerHour * kSecondsPerMinute * kMsPerSecond;

        const std::int64_t hour = totalMs / kMsPerHour;
        if (hour > static_cast<std::int64_t>(std::numeric_limits<int>::max())) {
            throw SemanticError("Hour overflow when converting milliseconds to Time");
        }

        Time result;
        result.hour = static_cast<int>(hour);

        totalMs %= kMsPerHour;
        result.minute = static_cast<int>(totalMs / (kSecondsPerMinute * kMsPerSecond));
        totalMs %= (kSecondsPerMinute * kMsPerSecond);
        result.second = static_cast<int>(totalMs / kMsPerSecond);
        result.msecond = static_cast<int>(totalMs % kMsPerSecond);

        return result;
    }

} // namespace srt
