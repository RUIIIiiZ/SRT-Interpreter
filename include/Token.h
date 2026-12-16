#pragma once
#include "SourceLocation.h"
#include <string>
namespace srt {
enum class TokenType { Index, Time, Arrow, TextLine, Newline, BlankLine, EndOfFile };
struct Token {
    TokenType type;
    std::string value;
    SourceLocation location;
};
} // namespace srt
