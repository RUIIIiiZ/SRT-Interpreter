#pragma once
#include <cstdint>
#include <string>
namespace srt {
struct Time {
    int hour{0};
    int minute{0};
    int second{0};
    int msecond{0};
};
struct Subt {
    int sid{0};
    Time begin;
    Time end;
    std::string content;
};
std::int64_t timeToMs(const Time& time);
Time msToTime(std::int64_t totalMs);
} // namespace srt
