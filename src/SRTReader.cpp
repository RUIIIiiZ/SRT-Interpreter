#include "SRTReader.h"
#include "Errors.h"
#include <fstream>
#include <filesystem>

namespace srt {
    std::string readSRT(const std::filesystem::path& path)
    {
        // 二进制原样读取，不处理 BOM、换行
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            throw IOError("无法打开文件：" + path.string());
        }
        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        return content;
    }
}
