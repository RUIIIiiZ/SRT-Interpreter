##include "SRTWriter.h"
#include "Errors.h"
#include <fstream>
#include <sstream>
#include <iomanip>

namespace srt {
    std::string serializeSRT(const std::vector<Subt>& items)
    {
        // 这里要按你们项目 Time 结构改成正确的格式化
        std::ostringstream oss;
        oss.imbue(std::locale::classic()); // 固定 locale，避免格式乱掉
        for (const auto& sub : items)
        {
            // 示例：自己改成项目里 Time 的成员（小时、分、秒、毫秒）
            oss << sub.id << "\n";
            oss << "00:00:00,000" << " --> " << "00:00:01,000" << "\n";
            oss << sub.text << "\n\n";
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
