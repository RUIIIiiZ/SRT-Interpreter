#pragma once
#include <filesystem>
#include <string>
namespace srt {
std::string readSRT(const std::filesystem::path& path);
} // namespace srt
