#pragma once
#include <cstddef>
namespace srt {
struct SourceLocation {
    std::size_t line{0};
    std::size_t column{0};
};
} // namespace srt
