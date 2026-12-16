#pragma once
#include "Token.h"
#include <string>
#include <vector>
namespace srt {
std::vector<Token> tokenize(const std::string& source);
} // namespace srt
