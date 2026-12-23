#include "Semantic.h"
#include "Errors.h"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <system_error>   // std::errc
#include <unordered_set>
#include <utility>
#include <vector>


// 语义分析：将语法层 SubtitleNode 转换为业务模型 Subt，并执行全部语义校验
// 1. sid 解析与重复检测
// 2. 时间字符串解码与字段范围校验
// 3. 正文合法性检查
// 所有失败抛出 SemanticError 并携带源位置；不修改输入顺序、不排序。

namespace srt {

    namespace {

        bool isAsciiDigit(char ch) {
            return ch >= '0' && ch <= '9';
        }

        bool allAsciiDigits(const std::string& text) {
            if (text.empty()) {
                return false;
            }
            for (char ch : text) {
                if (!isAsciiDigit(ch)) {
                    return false;
                }
            }
            return true;
        }

        bool parseSid(const std::string& text, int& outSid) {
            if (!allAsciiDigits(text)) {
                return false;
            }

            unsigned long long value = 0;
            const char* first = text.data();
            const char* last = text.data() + text.size();
            const auto result = std::from_chars(first, last, value, 10);
            if (result.ec != std::errc() || result.ptr != last) {
                return false;
            }

            if (value > static_cast<unsigned long long>(std::numeric_limits<int>::max())) {
                return false;
            }

            outSid = static_cast<int>(value);
            return true;
        }

        /// @brief 解析固定长度的 2/3 位 ASCII 十进制数字，仅用于分钟、秒、毫秒。
        /// 输入长度很短，不会发生 int 溢出；通用数字解析请使用 std::from_chars（如 parseSid）。
        bool parseFixedNumber(const std::string& text, int& out) {
            if (!allAsciiDigits(text)) {
                return false;
            }
            int value = 0;
            for (char ch : text) {
                value = value * 10 + (ch - '0');
            }
            out = value;
            return true;
        }

        bool parseTimeText(const std::string& text, Time& outTime) {
            // 严格形状：HOUR(>=2位):TWO:TWO,THREE
            const std::size_t firstColon = text.find(':');
            if (firstColon == std::string::npos) {
                return false;
            }

            const std::size_t secondColon = text.find(':', firstColon + 1);
            if (secondColon == std::string::npos) {
                return false;
            }

            const std::size_t comma = text.find(',', secondColon + 1);
            if (comma == std::string::npos) {
                return false;
            }

            // 时间戳内部不允许再有分隔符或空白，因此长度关系必须严格匹配
            if (text.size() != comma + 4) {
                return false;
            }

            const std::string hourText = text.substr(0, firstColon);
            const std::string minuteText =
                text.substr(firstColon + 1, secondColon - firstColon - 1);
            const std::string secondText =
                text.substr(secondColon + 1, comma - secondColon - 1);
            const std::string msText = text.substr(comma + 1);

            if (hourText.size() < 2 || minuteText.size() != 2 ||
                secondText.size() != 2 || msText.size() != 3) {
                return false;
            }

            if (!allAsciiDigits(hourText) || !allAsciiDigits(minuteText) ||
                !allAsciiDigits(secondText) || !allAsciiDigits(msText)) {
                return false;
            }

            unsigned long long hourValue = 0;
            const auto hourResult = std::from_chars(
                hourText.data(), hourText.data() + hourText.size(), hourValue, 10);
            if (hourResult.ec != std::errc() ||
                hourResult.ptr != hourText.data() + hourText.size()) {
                return false;
            }
            if (hourValue > static_cast<unsigned long long>(std::numeric_limits<int>::max())) {
                return false;
            }

            int minuteValue = 0;
            int secondValue = 0;
            int msValue = 0;
            if (!parseFixedNumber(minuteText, minuteValue) ||
                !parseFixedNumber(secondText, secondValue) ||
                !parseFixedNumber(msText, msValue)) {
                return false;
            }

            if (minuteValue > 59 || secondValue > 59 || msValue > 999) {
                return false;
            }

            outTime.hour = static_cast<int>(hourValue);
            outTime.minute = minuteValue;
            outTime.second = secondValue;
            outTime.msecond = msValue;
            return true;
        }

        bool isValidContent(const std::string& content) {
            if (content.empty()) {
                return false;
            }
            if (content.find('\r') != std::string::npos) {
                return false;
            }
            if (content.front() == '\n' || content.back() == '\n') {
                return false;
            }
            if (content.find("\n\n") != std::string::npos) {
                return false;
            }
            // 仅空格或 Tab 的正文是合法的，不做 trim，原样保留。
            return true;
        }

    } // namespace

    std::vector<Subt> analyze(const std::vector<SubtitleNode>& nodes) {
        std::vector<Subt> result;
        result.reserve(nodes.size());

        std::unordered_set<int> seenSids;
        seenSids.reserve(nodes.size());

        for (const SubtitleNode& node : nodes) {
            int sid = 0;
            if (!parseSid(node.sid, sid)) {
                throw SemanticError("Invalid subtitle id: " + node.sid,
                    node.indexLocation);
            }

            const auto insertResult = seenSids.insert(sid);
            if (!insertResult.second) {
                throw SemanticError("Duplicate subtitle id: " + std::to_string(sid),
                    node.indexLocation);
            }

            Time beginTime;
            if (!parseTimeText(node.beginTime, beginTime)) {
                throw SemanticError("Invalid begin time: " + node.beginTime,
                    node.beginLocation);
            }

            Time endTime;
            if (!parseTimeText(node.endTime, endTime)) {
                throw SemanticError("Invalid end time: " + node.endTime,
                    node.endLocation);
            }

            const std::int64_t beginMs = timeToMs(beginTime);
            const std::int64_t endMs = timeToMs(endTime);
            if (beginMs >= endMs) {
                throw SemanticError(
                    "Subtitle begin time must be earlier than end time (begin=" +
                    node.beginTime + ", end=" + node.endTime + ")",
                    node.beginLocation);
            }

            if (!isValidContent(node.content)) {
                throw SemanticError("Invalid subtitle content",
                    node.indexLocation);
            }

            Subt item;
            item.sid = sid;
            item.begin = beginTime;
            item.end = endTime;
            item.content = node.content;
            result.push_back(std::move(item));
        }

        return result;
    }

} // namespace srt
