#pragma once
#include "SourceLocation.h"
#include <stdexcept>
#include <string>
namespace srt {
class SRTError : public std::runtime_error {
public:
    explicit SRTError(const std::string& message, SourceLocation location = {})
        : std::runtime_error(message), location_(location) {}
    SourceLocation location() const noexcept { return location_; }
private:
    SourceLocation location_;
};
class LexerError : public SRTError { public: using SRTError::SRTError; };
class ParseError : public SRTError { public: using SRTError::SRTError; };
class SemanticError : public SRTError { public: using SRTError::SRTError; };
class EditError : public SRTError { public: using SRTError::SRTError; };
class IOError : public SRTError { public: using SRTError::SRTError; };
class StyleError : public SRTError { public: using SRTError::SRTError; };
} // namespace srt
