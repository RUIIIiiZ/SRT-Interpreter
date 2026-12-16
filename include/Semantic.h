#pragma once
#include "AST.h"
#include "Models.h"
#include <vector>
namespace srt {
std::vector<Subt> analyze(const std::vector<SubtitleNode>& nodes);
} // namespace srt
