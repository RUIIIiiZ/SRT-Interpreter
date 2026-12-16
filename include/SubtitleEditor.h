#pragma once
#include "Models.h"
#include <cstdint>
#include <vector>
namespace srt {
std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs);
} // namespace srt
