#include "SRTWriter.h"
#include "Errors.h"

#include <cstddef>
#include <fstream>
#include <iomanip>
#include <ios>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>

namespace srt {
namespace {

void writeTime(std::ostream& stream, const Time& time) {
    // The calling stream uses the classic locale for all numeric fields.
    stream << std::setfill('0')
           << std::setw(2) << time.hour << ':'
           << std::setw(2) << time.minute << ':'
           << std::setw(2) << time.second << ','
           << std::setw(3) << time.msecond;
}

} // namespace

std::string serializeSRT(const std::vector<Subt>& items) {
    std::ostringstream output;
    output.imbue(std::locale::classic());

    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& sub = items[i];
        if (i != 0) {
            output << '\n'; // Exactly one empty line between cues.
        }
        output << sub.sid << '\n';
        writeTime(output, sub.begin);
        output << " --> ";
        writeTime(output, sub.end);
        output << '\n' << sub.content << '\n'; // Exactly one final LF.
    }
    return output.str();
}

void writeSRT(const std::vector<Subt>& items, const std::filesystem::path& path) {
    // Finish serialization before opening (and possibly truncating) the file.
    const std::string data = serializeSRT(items);
    const std::string pathText = path.u8string();
    try {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            throw IOError("Cannot open subtitle output: " + pathText);
        }
        output << data;
        if (!output) {
            throw IOError("Cannot write subtitle output: " + pathText);
        }
        output.flush();
        if (!output) {
            throw IOError("Cannot flush subtitle output: " + pathText);
        }
        output.close();
        if (output.fail()) {
            throw IOError("Cannot close subtitle output: " + pathText);
        }
    } catch (const std::ios_base::failure& error) {
        throw IOError("Cannot write subtitle output: " + pathText + ": " + error.what());
    }
}

} // namespace srt
