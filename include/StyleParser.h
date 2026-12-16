#pragma once
#include <string>
#include <vector>
namespace srt {
struct Style {
    int fontSize{5};
    std::string color{"black"};
};
struct TextSegment {
    std::string content;
    Style style;
};
std::vector<TextSegment> parseStyles(const std::string& content);
} // namespace srt
