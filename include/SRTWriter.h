#pragma once
#include "Models.h"
#include <filesystem>
#include <string>
#include <vector>
namespace srt {
std::string serializeSRT(const std::vector<Subt>& items);
void writeSRT(const std::vector<Subt>& items, const std::filesystem::path& path);
} // namespace srt
