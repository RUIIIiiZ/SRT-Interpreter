#include "Errors.h"
#include "Models.h"
#include "SubtitleEditor.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using srt::Subt;
using srt::Time;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool sameTime(const Time& lhs, const Time& rhs) {
    return lhs.hour == rhs.hour && lhs.minute == rhs.minute &&
           lhs.second == rhs.second && lhs.msecond == rhs.msecond;
}

bool sameSub(const Subt& lhs, const Subt& rhs) {
    return lhs.sid == rhs.sid && sameTime(lhs.begin, rhs.begin) &&
           sameTime(lhs.end, rhs.end) && lhs.content == rhs.content;
}

void checkShift(const std::vector<Subt>& input, std::int64_t deltaMs) {
    const auto before = input;
    const auto result = srt::shiftSubtitles(input, deltaMs);
    check(result.size() == before.size(), "Cue count changed");
    for (std::size_t i = 0; i < before.size(); ++i) {
        const auto& old = before[i];
        const auto& now = result[i];
        check(sameSub(input[i], old), "Input changed");
        check(now.sid == old.sid && now.content == old.content, "SID, order or text changed");
        check(srt::timeToMs(now.begin) - srt::timeToMs(old.begin) == deltaMs, "Begin shift incorrect");
        check(srt::timeToMs(now.end) - srt::timeToMs(old.end) == deltaMs, "End shift incorrect");
        check(srt::timeToMs(now.end) - srt::timeToMs(now.begin) ==
              srt::timeToMs(old.end) - srt::timeToMs(old.begin), "Duration changed");
    }
}

void expectEditError(const std::vector<Subt>& input, std::int64_t deltaMs, int badSid) {
    const auto before = input;
    try {
        (void)srt::shiftSubtitles(input, deltaMs);
    } catch (const srt::EditError& error) {
        check(std::string(error.what()).find("Subtitle " + std::to_string(badSid) + ":")
              != std::string::npos, "Missing failing subtitle ID");
        for (std::size_t i = 0; i < before.size(); ++i) {
            check(sameSub(input[i], before[i]), "Input changed after error");
        }
        return;
    }
    throw std::runtime_error("Expected EditError");
}

std::vector<Subt> sample() {
    return {
        {7, {0, 0, 1, 0}, {0, 0, 2, 500}, "  Hello\nWorld: -->  "},
        {3, {0, 59, 59, 500}, {1, 0, 0, 500}, u8"字幕\n<i>Text</i>"}
    };
}

void testPositive() {
    checkShift(sample(), 2000);
}

void testNegative() {
    checkShift(sample(), -1000);
    const auto result = srt::shiftSubtitles(sample(), -1000);
    check(sameTime(result.front().begin, {0, 0, 0, 0}), "Exact zero not accepted");
}

void testZero() {
    const auto input = sample();
    const auto result = srt::shiftSubtitles(input, 0);
    check(result.size() == input.size(), "Unexpected cue count");
    for (std::size_t i = 0; i < input.size(); ++i) {
        check(sameSub(result[i], input[i]), "Zero shift changed model");
    }
}

void testCarryAndBorrow() {
    const std::vector<Subt> input{
        {8, {0, 0, 59, 500}, {0, 59, 59, 500}, "carry"}
    };
    auto result = srt::shiftSubtitles(input, 1000);
    check(sameTime(result[0].begin, {0, 1, 0, 500}), "Minute carry failed");
    check(sameTime(result[0].end, {1, 0, 0, 500}), "Hour carry failed");
    checkShift(input, 1000);
    checkShift(result, -1000);
    result = srt::shiftSubtitles(result, -1000);
    check(sameSub(result[0], input[0]), "Minute/hour borrow failed");
}

void testEmpty() {
    const std::vector<Subt> input;
    check(srt::shiftSubtitles(input, 0).empty(), "Empty document changed");
    check(srt::shiftSubtitles(input, std::numeric_limits<std::int64_t>::min()).empty(),
          "Empty document should accept any shift");
    check(srt::shiftSubtitles(input, std::numeric_limits<std::int64_t>::max()).empty(),
          "Empty document should accept any shift");
}

void testNegativeRejected() {
    expectEditError(sample(), -1001, 7);
}

void testUpperBound() {
    const int hour = std::numeric_limits<int>::max();
    const std::vector<Subt> input{
        {17, {hour, 59, 59, 997}, {hour, 59, 59, 998}, "upper"}
    };
    const auto result = srt::shiftSubtitles(input, 1);
    check(sameTime(result[0].end, {hour, 59, 59, 999}), "Exact upper bound rejected");
    expectEditError(input, 2, 17);
}

void testExtremeDelta() {
    expectEditError(sample(), std::numeric_limits<std::int64_t>::min(), 7);
    expectEditError(sample(), std::numeric_limits<std::int64_t>::max(), 7);
}

void testAtomicFailure() {
    const int hour = std::numeric_limits<int>::max();
    auto input = sample();
    input.push_back({901, {hour, 59, 59, 998}, {hour, 59, 59, 999}, "last"});
    expectEditError(input, 1, 901); // Earlier cues are valid but input must remain unchanged.
}

void testInvalidTimeField() {
    expectEditError({{89, {0, 60, 0, 0}, {2, 0, 0, 0}, "invalid"}}, 0, 89);
    expectEditError({{90, {0, 0, 1, 0}, {0, 0, 2, 1000}, "invalid"}}, 0, 90);
}

void testInvalidOrder() {
    expectEditError({{91, {0, 0, 2, 0}, {0, 0, 1, 0}, "reverse"}}, 0, 91);
    expectEditError({{92, {0, 0, 1, 0}, {0, 0, 1, 0}, "equal"}}, 0, 92);
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests{
        {"positive shift and exact content", testPositive},
        {"negative shift and exact zero", testNegative},
        {"zero shift", testZero},
        {"minute/hour carry and borrow", testCarryAndBorrow},
        {"empty document", testEmpty},
        {"negative time rejected", testNegativeRejected},
        {"maximum representable time", testUpperBound},
        {"INT64_MIN/MAX shift", testExtremeDelta},
        {"whole-document failure leaves input unchanged", testAtomicFailure},
        {"invalid time fields", testInvalidTimeField},
        {"invalid time order", testInvalidOrder}
    };
    std::size_t failed = 0;
    for (const auto& test : tests) {
        try {
            test.second();
            std::cout << "PASS: " << test.first << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "FAIL: " << test.first << ": " << error.what() << '\n';
        }
    }
    std::cout << tests.size() - failed << '/' << tests.size() << " editor test groups passed\n";
    return failed == 0 ? 0 : 1;
}
