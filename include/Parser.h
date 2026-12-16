#pragma once
#include "AST.h"
#include "Token.h"
#include <vector>
namespace srt {
std::vector<SubtitleNode> parse(const std::vector<Token>& tokens);
} // namespace srt
