#include "Lexer.h"
#include "Parser.h"
#include "Semantic.h"
#include "SubtitleEditor.h"
#include "SRTReader.h"
#include "SRTWriter.h"
#include "StyleParser.h"
#include "Errors.h"
#include <type_traits>
using namespace srt;
static_assert(std::is_same_v<decltype(&tokenize), std::vector<Token>(*)(const std::string&)>);
static_assert(std::is_same_v<decltype(&parse), std::vector<SubtitleNode>(*)(const std::vector<Token>&)>);
static_assert(std::is_same_v<decltype(&analyze), std::vector<Subt>(*)(const std::vector<SubtitleNode>&)>);
static_assert(std::is_same_v<decltype(&timeToMs), std::int64_t(*)(const Time&)>);
static_assert(std::is_same_v<decltype(&msToTime), Time(*)(std::int64_t)>);
static_assert(std::is_same_v<decltype(&shiftSubtitles), std::vector<Subt>(*)(const std::vector<Subt>&, std::int64_t)>);
static_assert(std::is_same_v<decltype(&readSRT), std::string(*)(const std::filesystem::path&)>);
static_assert(std::is_same_v<decltype(&serializeSRT), std::string(*)(const std::vector<Subt>&)>);
static_assert(std::is_same_v<decltype(&writeSRT), void(*)(const std::vector<Subt>&, const std::filesystem::path&)>);
static_assert(std::is_same_v<decltype(&parseStyles), std::vector<TextSegment>(*)(const std::string&)>);
int main() {
    const Style style;
    const Subt item;
    const LexerError error("example", {2, 3});
    return (style.fontSize == 5 && style.color == "black" && item.sid == 0 &&
            error.location().line == 2 && error.location().column == 3) ? 0 : 1;
}
