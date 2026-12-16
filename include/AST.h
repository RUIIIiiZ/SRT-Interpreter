#pragma once
#include "SourceLocation.h"
#include <string>
namespace srt {
struct SubtitleNode {
    std::string sid;
    std::string beginTime;
    std::string endTime;
    std::string content;
    SourceLocation indexLocation;
    SourceLocation beginLocation;
    SourceLocation endLocation;
};
} // namespace srt
