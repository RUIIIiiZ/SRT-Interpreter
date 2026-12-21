#include "SubtitleEditor.h"
#include "Errors.h"
#include "Semantic.h"

namespace srt {

std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs)
{
    std::vector<Subt> result = items;

    for (auto& sub : result)
    {
        try
        {
            sub.begin = addTime(sub.begin, deltaMs);
            sub.end   = addTime(sub.end, deltaMs);
        }
        catch (const SemanticError& e)
        {
            throw EditError("字幕 " + std::to_string(sub.sid) + " 平移越界");
        }
    }
    return result;
}

}
