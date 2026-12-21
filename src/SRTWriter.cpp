#include "SRTWriter.h"
#include "Errors.h"
#include <fstream>
#include <sstream>
#include <locale>
#include <iomanip>

namespace srt {

static std::string formatTime(const Time& t)
{
    std::stringstream ss;
    ss << std::setfill('0')
       << std::setw(2) << t.hour << ":"
       << std::setw(2) << t.minute << ":"
       << std::setw(2) << t.second << ","
       << std::setw(3) << t.msecond;
    return ss.str();
}

std::string serializeSRT(const std::vector<Subt>& items)
{
    std::stringstream oss;
    oss.imbue(std::locale("C"));

    for (const auto& sub : items)
    {
        oss << sub.sid << "\n";
        oss << formatTime(sub.begin) << " --> " << formatTime(sub.end) << "\n";
        oss << sub.content << "\n\n";
    }
    return oss.str();
}

void writeSRT(const std::vector<Subt>& items, const std::filesystem::path& path)
{
    std::string data = serializeSRT(items);
    std::ofstream out(path, std::ios::binary);
    if (!out)
    {
        throw IOError("写入失败：" + path.string());
    }
    out << data;
    out.flush();
    if (!out.good())
    {
        throw IOError("文件写入出错");
    }
}

}
