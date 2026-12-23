#include "SRTReader.h"
#include "Errors.h"

#include <array>
#include <cstddef>
#include <fstream>
#include <ios>
#include <string>

namespace srt {

std::string readSRT(const std::filesystem::path& path) {
    const std::string pathText = path.u8string();
    try {
        // Preserve every byte: no BOM handling, newline conversion or decoding.
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            throw IOError("Cannot open subtitle file: " + pathText);
        }

        std::string content;
        std::array<char, 8192> buffer{};
        for (;;) {
            file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            content.append(buffer.data(), static_cast<std::size_t>(file.gcount()));
            if (file.bad() || (file.fail() && !file.eof())) {
                throw IOError("Cannot read subtitle file: " + pathText);
            }
            if (file.eof()) {
                break;
            }
        }
        return content;
    } catch (const std::ios_base::failure& error) {
        throw IOError("Cannot read subtitle file: " + pathText + ": " + error.what());
    }
}

} // namespace srt
