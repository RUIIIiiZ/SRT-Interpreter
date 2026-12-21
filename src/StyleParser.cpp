#include "StyleParser.h"
#include "Errors.h"

#include <charconv>
#include <cstddef>
#include <string>
#include <system_error>
#include <vector>

namespace srt {
namespace {

// 全部判断均为 ASCII 字节判断，避免带符号 char 调用 cctype 造成未定义行为。
bool isAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool isAsciiDigit(char c) {
    return c >= '0' && c <= '9';
}

bool isAsciiAlpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isColorChar(char c) {
    return isAsciiAlpha(c) || isAsciiDigit(c) || c == '-';
}

// 标签内部空白（含换行）无效；正文空白不在此处处理。
std::string stripTagSpace(const std::string& raw) {
    std::string result;
    result.reserve(raw.size());
    for (char c : raw) {
        if (!isAsciiSpace(c)) {
            result.push_back(c);
        }
    }
    return result;
}

// 行列按字幕正文内的 UTF-8 字节计数，从 1 开始；这是 content 内位置，不是文件绝对位置。
SourceLocation contentLocation(const std::string& content, std::size_t offset) {
    std::size_t line = 1;
    std::size_t column = 1;
    const std::size_t limit = offset < content.size() ? offset : content.size();
    for (std::size_t i = 0; i < limit; ++i) {
        if (content[i] == '\n') {
            ++line;
            column = 1;
        } else {
            ++column;
        }
    }
    return SourceLocation{line, column};
}

[[noreturn]] void fail(const std::string& message, const std::string& content,
                       std::size_t offset) {
    throw StyleError(message, contentLocation(content, offset));
}

// 只识别本扩展的标签候选；<i>、</ i>、</ I> 等普通尖括号正文必须原样保留。
bool isCandidateTag(const std::string& tag) {
    const char* prefixes[] = {"<font", "<color", "<>", "</fc"};
    for (const char* prefix : prefixes) {
        const std::size_t length = std::char_traits<char>::length(prefix);
        if (tag.size() >= length && tag.compare(0, length, prefix) == 0) {
            return true;
        }
    }
    return false;
}

bool allDigits(const std::string& value) {
    if (value.empty()) {
        return false;
    }
    for (char c : value) {
        if (!isAsciiDigit(c)) {
            return false;
        }
    }
    return true;
}

int parseFontSize(const std::string& value, const std::string& content,
                  std::size_t offset) {
    // 字号为 1..INT_MAX 的十进制正整数，禁止符号、空白与空串。
    if (!allDigits(value)) {
        fail("字号必须是十进制正整数", content, offset);
    }
    int size = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto result = std::from_chars(begin, end, size);
    if (result.ec != std::errc{} || result.ptr != end || size < 1) {
        fail("字号超出 1..INT_MAX 范围", content, offset);
    }
    return size;
}

std::string parseColorName(const std::string& value, const std::string& content,
                           std::size_t offset) {
    // 颜色名：ASCII 字母开头，后续字母/数字/连字符，不限制颜色表。
    if (value.empty() || !isAsciiAlpha(value.front())) {
        fail("颜色名必须以 ASCII 字母开头", content, offset);
    }
    for (std::size_t i = 1; i < value.size(); ++i) {
        if (!isColorChar(value[i])) {
            fail("颜色名含非法字符", content, offset);
        }
    }
    return value;
}

// OpenTag ::= '<' [ Attr (',' Attr)? ] '>'，tag 为已去除内部空白的候选串。
Style parseOpenTag(const std::string& tag, const std::string& content,
                   std::size_t offset) {
    if (tag.size() < 2 || tag.front() != '<' || tag.back() != '>') {
        fail("开启标签格式错误", content, offset);
    }
    const std::string body = tag.substr(1, tag.size() - 2);
    Style style{};
    if (body.empty()) {
        return style;  // <>：两属性均省略，采用默认样式
    }

    bool hasFont = false;
    bool hasColor = false;
    std::size_t start = 0;
    for (;;) {
        const std::size_t comma = body.find(',', start);
        const std::size_t end = comma == std::string::npos ? body.size() : comma;
        const std::string attr = body.substr(start, end - start);
        if (attr.empty()) {
            fail("样式标签含空属性", content, offset);
        }
        const std::size_t equals = attr.find('=');
        if (equals == std::string::npos || equals == 0) {
            fail("样式属性必须符合 key=value 形式", content, offset);
        }
        const std::string key = attr.substr(0, equals);
        const std::string value = attr.substr(equals + 1);
        if (key == "font") {
            if (hasFont) {
                fail("重复属性 font", content, offset);
            }
            hasFont = true;
            style.fontSize = parseFontSize(value, content, offset);
        } else if (key == "color") {
            if (hasColor) {
                fail("重复属性 color", content, offset);
            }
            hasColor = true;
            style.color = parseColorName(value, content, offset);
        } else {
            fail("未知样式属性 " + key, content, offset);
        }
        if (comma == std::string::npos) {
            break;
        }
        start = comma + 1;
        if (start == body.size()) {
            fail("属性列表不能以逗号结尾", content, offset);
        }
    }
    return style;
}

}  // namespace

// StyledContent ::= ( PlainText | StyledSpan )*
// StyledSpan    ::= OpenTag StyledText CloseTag
// 只在候选标签范围内去除空白；正文的空格、换行逐字保留，且不改写 Subt.content。
std::vector<TextSegment> parseStyles(const std::string& content) {
    std::vector<TextSegment> segments;
    Style currentStyle{};
    bool insideSpan = false;
    std::string buffer;

    auto flush = [&]() {
        if (!buffer.empty()) {
            segments.push_back(TextSegment{buffer, currentStyle});
            buffer.clear();
        }
    };

    const std::size_t size = content.size();
    std::size_t pos = 0;
    while (pos < size) {
        if (content[pos] != '<') {
            buffer.push_back(content[pos]);
            ++pos;
            continue;
        }

        // 从 '<' 扫到第一个 '>'，构成标签候选范围；无 '>' 时取到正文末尾。
        std::size_t end = pos + 1;
        while (end < size && content[end] != '>') {
            ++end;
        }
        const bool hasClose = end < size;
        const std::string raw = content.substr(pos, (hasClose ? end + 1 : size) - pos);
        const std::string tag = stripTagSpace(raw);
        if (!isCandidateTag(tag)) {
            // 非本扩展的尖括号文字按普通正文逐字保留，不做任何 trim。
            buffer.push_back('<');
            ++pos;
            continue;
        }
        if (!hasClose) {
            fail("未闭合的样式标签", content, pos);
        }

        if (tag.rfind("</fc", 0) == 0) {
            if (tag != "</fc>") {
                fail("关闭标签格式错误，应为 </fc>", content, pos);
            }
            if (!insideSpan) {
                fail("孤立的关闭标签 </fc>", content, pos);
            }
            flush();
            currentStyle = Style{};
            insideSpan = false;
        } else {
            if (insideSpan) {
                fail("样式标签不允许嵌套", content, pos);
            }
            const Style opened = parseOpenTag(tag, content, pos);
            flush();
            currentStyle = opened;
            insideSpan = true;
        }
        pos = end + 1;
    }

    if (insideSpan) {
        fail("样式标签缺少关闭标签 </fc>", content, size);
    }
    flush();
    return segments;
}

}  // namespace srt
