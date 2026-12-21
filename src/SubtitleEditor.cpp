#include "SubtitleEditor.h"
#include "Errors.h"
#include "Semantic.h"
#include <cstdint>

namespace srt {

std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs)
{
    std::vector<Subt> result = items;
    for (auto& sub : result)
    {
        try
        {
            std::int64_t beginMs = srt::timeToMs(sub.begin);
            std::int64_t endMs = srt::timeToMs(sub.end);

            if ((deltaMs > 0 && (beginMs > INT64_MAX - deltaMs)) ||
                (deltaMs < 0 && (beginMs < INT64_MIN - deltaMs)))
            {
                throw SemanticError("时间平移溢出");
            }
            if ((deltaMs > 0 && (endMs > INT64_MAX - deltaMs)) ||
                (deltaMs < 0 && (endMs < INT64_MIN - deltaMs)))
            {
                throw SemanticError("时间平移溢出");
            }

            sub.begin = srt::msToTime(beginMs + deltaMs);
            sub.end   = srt::msToTime(endMs + deltaMs);
        }
        catch (const SemanticError& e)
        {
            std::string msg = "字幕平移越界";
            throw EditError(msg);
        }
    }
    return result;
}

}
