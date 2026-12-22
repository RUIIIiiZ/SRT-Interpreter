#include "AST.h"
#include "Errors.h"
#include "Models.h"
#include "Semantic.h"
#include "SourceLocation.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

    int gFailures = 0;

    void check(bool condition, const char* message) {
        if (!condition) {
            std::cerr << "[FAIL] " << message << '\n';
            ++gFailures;
        }
    }

    srt::SubtitleNode makeNode(const std::string& sid,
        const std::string& beginTime,
        const std::string& endTime,
        const std::string& content) {
        srt::SubtitleNode node;
        node.sid = sid;
        node.beginTime = beginTime;
        node.endTime = endTime;
        node.content = content;
        node.indexLocation = { 1, 1 };
        node.beginLocation = { 2, 1 };
        node.endLocation = { 2, 19 };
        return node;
    }

    template <typename Func>
    bool expectSemanticError(Func&& func, std::size_t expectedLine = 0,
        std::size_t expectedColumn = 0) {
        try {
            func();
            return false;
        }
        catch (const srt::SemanticError& err) {
            if (expectedLine != 0 || expectedColumn != 0) {
                return err.location().line == expectedLine &&
                    err.location().column == expectedColumn;
            }
            return true;
        }
        catch (...) {
            return false;
        }
    }

    void testValidBasics() {
        std::vector<srt::SubtitleNode> nodes;
        nodes.push_back(makeNode("0", "00:00:01,000", "00:00:25,000",
            "English subtitle by : Eduun"));

        const auto result = srt::analyze(nodes);
        check(result.size() == 1, "T01: single cue size");
        check(result[0].sid == 0, "T01: sid=0");
        check(result[0].begin.hour == 0 && result[0].begin.minute == 0 &&
            result[0].begin.second == 1 && result[0].begin.msecond == 0,
            "T01: begin time fields");
        check(result[0].end.hour == 0 && result[0].end.minute == 0 &&
            result[0].end.second == 25 && result[0].end.msecond == 0,
            "T01: end time fields");
        check(result[0].content == "English subtitle by : Eduun",
            "T01: content preserved");
    }

    void testMultilineAndSpecialContent() {
        const std::string content = "第一行 12:34:56,789 --> <i>text</i>\n第二行 : 任意字符";
        std::vector<srt::SubtitleNode> nodes;
        nodes.push_back(makeNode("007", "000:00:01,000", "00:00:02,500", content));

        const auto result = srt::analyze(nodes);
        check(result.size() == 1, "T02: multi-line cue size");
        check(result[0].sid == 7, "T01/T02: leading zeros sid");
        check(result[0].content == content, "T02: content byte-preserved");
        check(result[0].begin.hour == 0, "T04/T11: leading zero hour");
    }

    void testWhitespaceContent() {
        // T05: 仅空格正文合法且必须保留
        std::vector<srt::SubtitleNode> nodes;
        nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", "   "));
        const auto spaceOnly = srt::analyze(nodes);
        check(spaceOnly.size() == 1 && spaceOnly[0].content == "   ",
            "T05: space-only content preserved");

        // 多行且每行前后有空格/Tab，不 trim
        const std::string padded = "  line1  \n\tline2\t";
        std::vector<srt::SubtitleNode> nodes2;
        nodes2.push_back(makeNode("2", "00:00:03,000", "00:00:04,000", padded));
        const auto paddedRes = srt::analyze(nodes2);
        check(paddedRes.size() == 1 && paddedRes[0].content == padded,
            "T05/T02: leading/trailing spaces and tabs preserved");
    }

    void testIntMaxSidAndHour() {
        const std::string maxSid = std::to_string(std::numeric_limits<int>::max());
        std::vector<srt::SubtitleNode> nodes;
        nodes.push_back(makeNode(maxSid, "00:00:01,000", "00:00:02,000", "a"));
        const auto result = srt::analyze(nodes);
        check(result.size() == 1 &&
            result[0].sid == std::numeric_limits<int>::max(),
            "T09: sid == INT_MAX accepted");

        // hour = INT_MAX 可作为合法时间解析
        std::vector<srt::SubtitleNode> hugeNodes;
        hugeNodes.push_back(makeNode("1", "2147483646:59:59,999",
            "2147483647:59:59,999", "huge"));
        const auto hugeRes = srt::analyze(hugeNodes);
        check(hugeRes.size() == 1 &&
            hugeRes[0].begin.hour == 2147483646 &&
            hugeRes[0].end.hour == std::numeric_limits<int>::max(),
            "T11: hour near/at INT_MAX accepted");

        // hour = INT_MAX 时 begin == end 仍要拒绝
        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> bad;
            bad.push_back(makeNode("1", "2147483647:59:59,999",
                "2147483647:59:59,999", "bad"));
            srt::analyze(bad);
            }),
            "T10: begin == end rejected even at INT_MAX hour");
    }

    void testRangeAndTimeErrors() {
        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:65,000", "00:01:00,000", "a"));
            srt::analyze(nodes);
            }),
            "T07: second 65 rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:60:00,000", "00:61:00,000", "a"));
            srt::analyze(nodes);
            }),
            "T07: minute 60 rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,1000", "00:00:02,000", "a"));
            srt::analyze(nodes);
            }),
            "time shape: ms must be 3 digits");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "0:00:01,000", "00:00:02,000", "a"));
            srt::analyze(nodes);
            }),
            "time shape: hour must be at least 2 digits");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:01,000", "a"));
            srt::analyze(nodes);
            }),
            "T10: begin == end rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("21", "00:56:55,400", "00:01:21,400", "a"));
            srt::analyze(nodes);
            }),
            "T10/T24: begin > end rejected");
    }

    void testSidErrorsAndDuplicateLocation() {
        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("-1", "00:00:01,000", "00:00:02,000", "a"));
            srt::analyze(nodes);
            }),
            "T09: negative sid rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("2147483648", "00:00:01,000", "00:00:02,000", "a"));
            srt::analyze(nodes);
            }),
            "T09: overflow sid rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1a", "00:00:01,000", "00:00:02,000", "a"));
            srt::analyze(nodes);
            }),
            "T09: non-digit sid rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("5", "00:00:01,000", "00:00:02,000", "a"));
            srt::SubtitleNode dup =
                makeNode("5", "00:00:03,000", "00:00:04,000", "b");
            dup.indexLocation = { 9, 2 };
            nodes.push_back(dup);
            srt::analyze(nodes);
            }, 9, 2),
            "T09: duplicate sid reports second location");

        // 前导零规范化后重复：01 与 1 都表示 sid=1
        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("01", "00:00:01,000", "00:00:02,000", "a"));
            srt::SubtitleNode dup =
                makeNode("1", "00:00:03,000", "00:00:04,000", "b");
            dup.indexLocation = { 10, 1 };
            nodes.push_back(dup);
            srt::analyze(nodes);
            }, 10, 1),
            "T09: duplicate sid after leading-zero normalization");
    }

    void testContentErrors() {
        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", ""));
            srt::analyze(nodes);
            }),
            "T21/content: empty content rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", "\na"));
            srt::analyze(nodes);
            }),
            "content: leading LF rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", "a\n"));
            srt::analyze(nodes);
            }),
            "content: trailing LF rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", "a\n\nb"));
            srt::analyze(nodes);
            }),
            "content: internal empty line rejected");

        check(expectSemanticError([] {
            std::vector<srt::SubtitleNode> nodes;
            nodes.push_back(makeNode("1", "00:00:01,000", "00:00:02,000", "a\r\nb"));
            srt::analyze(nodes);
            }),
            "content: CR rejected");
    }

    void testTimeConversions() {
        srt::Time zero;
        check(srt::timeToMs(zero) == 0, "T11: 0 ms");
        const srt::Time backZero = srt::msToTime(0);
        check(backZero.hour == 0 && backZero.minute == 0 &&
            backZero.second == 0 && backZero.msecond == 0,
            "T11: msToTime(0)");

        // 进位检查
        const srt::Time oneMin = srt::msToTime(60000);
        check(oneMin.hour == 0 && oneMin.minute == 1 &&
            oneMin.second == 0 && oneMin.msecond == 0,
            "T11: msToTime(60000) == 00:01:00,000");

        const srt::Time oneHour = srt::msToTime(3600000);
        check(oneHour.hour == 1 && oneHour.minute == 0 &&
            oneHour.second == 0 && oneHour.msecond == 0,
            "T11: msToTime(3600000) == 01:00:00,000");

        const srt::Time carryTime{ 1, 59, 59, 999 };
        const std::int64_t carryMs = srt::timeToMs(carryTime);
        const srt::Time carryBack = srt::msToTime(carryMs);
        check(carryBack.hour == 1 && carryBack.minute == 59 &&
            carryBack.second == 59 && carryBack.msecond == 999,
            "T11: 01:59:59,999 round-trip");

        const srt::Time maxTime{ std::numeric_limits<int>::max(), 59, 59, 999 };
        const std::int64_t maxMs = srt::timeToMs(maxTime);
        const srt::Time maxBack = srt::msToTime(maxMs);
        check(maxBack.hour == maxTime.hour && maxBack.minute == 59 &&
            maxBack.second == 59 && maxBack.msecond == 999,
            "T11: max round-trip");

        check(expectSemanticError([maxMs] { srt::msToTime(maxMs + 1); }),
            "T11: msToTime overflow rejected");

        check(expectSemanticError([] { srt::msToTime(-1); }),
            "T11: negative msToTime rejected");

        check(expectSemanticError([] {
            srt::Time bad{ 0, 60, 0, 0 };
            srt::timeToMs(bad);
            }),
            "T11: timeToMs minute range check");

        check(expectSemanticError([] {
            srt::Time bad{ 0, 0, 0, 1000 };
            srt::timeToMs(bad);
            }),
            "T11: timeToMs msecond range check");
    }

    void testOrderPreserved() {
        std::vector<srt::SubtitleNode> nodes;
        nodes.push_back(makeNode("2", "00:00:03,000", "00:00:04,000", "second"));
        nodes.push_back(makeNode("0", "00:00:01,000", "00:00:02,000", "first"));

        const auto res = srt::analyze(nodes);
        check(res.size() == 2 &&
            res[0].sid == 2 && res[1].sid == 0 &&
            res[0].content == "second" && res[1].content == "first",
            "T01: input order preserved, no sorting");
    }

    void testEmptyDocument() {
        std::vector<srt::SubtitleNode> empty;
        const auto result = srt::analyze(empty);
        check(result.empty(), "T21: empty AST returns empty vector");
    }

} // namespace

int main() {
    testValidBasics();
    testMultilineAndSpecialContent();
    testWhitespaceContent();
    testIntMaxSidAndHour();
    testRangeAndTimeErrors();
    testSidErrorsAndDuplicateLocation();
    testContentErrors();
    testTimeConversions();
    testOrderPreserved();
    testEmptyDocument();

    if (gFailures == 0) {
        std::cout << "All semantic tests passed.\n";
        return 0;
    }
    std::cerr << gFailures << " test(s) failed.\n";
    return 1;
}
