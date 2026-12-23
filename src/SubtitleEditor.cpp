#include "SubtitleEditor.h"
#include "Errors.h"

#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace srt {
namespace {

std::string subtitleError(int sid, const std::string& reason) {
    return "Subtitle " + std::to_string(sid) + ": " + reason;
}

// Both time and maxMs are non-negative, valid millisecond values.
// Bound delta before adding it, including INT64_MIN and INT64_MAX.
std::int64_t checkedShift(std::int64_t time, std::int64_t deltaMs,
                          std::int64_t maxMs, int sid) {
    if (deltaMs < -time || deltaMs > maxMs - time) {
        throw EditError(subtitleError(sid, "time shift out of range"));
    }
    return time + deltaMs;
}

} // namespace

std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs) {
    if (items.empty()) {
        return {};
    }

    const std::int64_t maxMs =
        timeToMs(Time{std::numeric_limits<int>::max(), 59, 59, 999});

    // Validate every cue before producing the changed models.
    std::vector<std::pair<std::int64_t, std::int64_t>> shifted;
    shifted.reserve(items.size());
    for (const auto& sub : items) {
        try {
            const std::int64_t beginMs = timeToMs(sub.begin);
            const std::int64_t endMs = timeToMs(sub.end);
            if (beginMs >= endMs) {
                throw EditError(subtitleError(sub.sid, "begin time must precede end time"));
            }
            const auto begin = checkedShift(beginMs, deltaMs, maxMs, sub.sid);
            const auto end = checkedShift(endMs, deltaMs, maxMs, sub.sid);
            shifted.emplace_back(begin, end);
        } catch (const SemanticError& error) {
            throw EditError(subtitleError(sub.sid, error.what()));
        }
    }

    auto result = items;
    for (std::size_t i = 0; i < result.size(); ++i) {
        try {
            result[i].begin = msToTime(shifted[i].first);
            result[i].end = msToTime(shifted[i].second);
        } catch (const SemanticError& error) {
            throw EditError(subtitleError(result[i].sid, error.what()));
        }
    }
    return result;
}

} // namespace srt
