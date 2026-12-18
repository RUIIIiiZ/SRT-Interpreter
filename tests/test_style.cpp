#include "Errors.h"
#include "StyleParser.h"

#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int failures = 0;

void expect(bool condition, const std::string& label) {
    if (!condition) {
        std::cerr << "FAIL: " << label << "\n";
        ++failures;
    }
}

struct Expected {
    std::string text;
    int fontSize;
    std::string color;
};

// 校验片段序列、逐字拼接结果以及每个片段的样式对应关系。
void checkSegments(const std::string& label, const std::string& content,
                   const std::vector<Expected>& expected) {
    try {
        const std::vector<srt::TextSegment> segments = srt::parseStyles(content);
        expect(segments.size() == expected.size(), label + ": segment count");
        if (segments.size() != expected.size()) {
            return;
        }
        std::string joined;
        std::string expectedJoined;
        for (std::size_t i = 0; i < segments.size(); ++i) {
            joined += segments[i].content;
            expectedJoined += expected[i].text;
            expect(segments[i].content == expected[i].text, label + ": text[" + std::to_string(i) + "]");
            expect(segments[i].style.fontSize == expected[i].fontSize,
                   label + ": fontSize[" + std::to_string(i) + "]");
            expect(segments[i].style.color == expected[i].color,
                   label + ": color[" + std::to_string(i) + "]");
        }
        expect(joined == expectedJoined, label + ": concatenation");
    } catch (const std::exception& error) {
        expect(false, label + ": unexpected exception " + error.what());
    }
}

// 预期异常必须验证具体类型：只接受 StyleError。
void expectStyleError(const std::string& label, const std::string& content) {
    try {
        srt::parseStyles(content);
        expect(false, label + ": expected StyleError");
    } catch (const srt::StyleError&) {
        // 通过
    } catch (const std::exception& error) {
        expect(false, label + ": wrong exception type " + error.what());
    }
}

}  // namespace

int main() {
    // T22：教师示例与项目约定下的合法标签。
    checkSegments("跨行标签/正文换行", "<font=3,\n color=red>sub\ntitle</f\nc>",
                  {{"sub\ntitle", 3, "red"}});
    checkSegments("省略字号", "< color=red>subtitle</fc>", {{"subtitle", 5, "red"}});
    checkSegments("裸文本", "subtitle", {{"subtitle", 5, "black"}});
    checkSegments("省略颜色", "<font=3>Hi</fc>", {{"Hi", 3, "black"}});
    checkSegments("两属性均省略", "<>text</fc>", {{"text", 5, "black"}});
    checkSegments("属性任意顺序", "<color=red,font=7>Hi</fc>", {{"Hi", 7, "red"}});
    checkSegments("多个跨度与裸文本", "<color=red,font=7>Hi</fc> and <font=2>Bye</fc>",
                  {{"Hi", 7, "red"}, {" and ", 5, "black"}, {"Bye", 2, "black"}});
    checkSegments("标签内空白无效", "< font = 3 , color = red >Hi</ fc >",
                  {{"Hi", 3, "red"}});
    checkSegments("正文空白换行有效", "  a \n b  ", {{"  a \n b  ", 5, "black"}});
    checkSegments("普通尖括号正文保留", "<i>Hello</ i> </ I>",
                  {{"<i>Hello</ i> </ I>", 5, "black"}});
    checkSegments("关闭标签跨行拆写", "<font=3>sub\ntitle</f\nc>",
                  {{"sub\ntitle", 3, "black"}});
    checkSegments("颜色名含连字符数字", "<color=dark-blue2>Hi</fc>",
                  {{"Hi", 5, "dark-blue2"}});
    checkSegments("字号上界", "<font=" + std::to_string(std::numeric_limits<int>::max()) + ">Hi</fc>",
                  {{"Hi", std::numeric_limits<int>::max(), "black"}});
    checkSegments("空内容", "", {});

    // T23：非法标签必须抛 StyleError，且核心模式（不调用 parseStyles）不受影响。
    expectStyleError("孤立关闭标签", "Hi</fc>");
    expectStyleError("缺少关闭标签", "<font=3>Hi");
    expectStyleError("嵌套标签", "<font=3><color=red>Hi</fc></fc>");
    expectStyleError("嵌套标签（同类型）", "<font=3>a<font=4>b</fc></fc>");
    expectStyleError("重复属性 font", "<font=3,font=4>Hi</fc>");
    expectStyleError("重复属性 color", "<color=red,color=blue>Hi</fc>");
    expectStyleError("字号为 0", "<font=0>Hi</fc>");
    expectStyleError("字号为负", "<font=-1>Hi</fc>");
    expectStyleError("字号非数字", "<font=abc>Hi</fc>");
    expectStyleError("字号溢出", "<font=99999999999999999999>Hi</fc>");
    expectStyleError("未知属性", "<font=3,size=4>Hi</fc>");
    expectStyleError("颜色名以数字开头", "<color=1red>Hi</fc>");
    expectStyleError("颜色名含非法字符", "<color=red_blue>Hi</fc>");
    expectStyleError("属性列表逗号结尾", "<color=red,>Hi</fc>");
    expectStyleError("属性列表含空属性", "<font=3,,color=red>Hi</fc>");
    expectStyleError("未闭合候选标签", "<font=3");
    expectStyleError("未闭合关闭标签", "</fc");
    expectStyleError("关闭标签格式错误", "</fcx>");
    expectStyleError("大小写敏感导致未闭合", "<font=3>Hi</FC>");
    expectStyleError("属性缺少等号", "<font3>Hi</fc>");

    // 核心模式保留原文：不解析标签时正文逐字不变（parseStyles 不改写输入）。
    const std::string raw = "<font=3, color=red>sub\ntitle</fc> <i>plain</ i>";
    checkSegments("核心链路数据不被改写", raw,
                  {{"sub\ntitle", 3, "red"}, {" <i>plain</ i>", 5, "black"}});

    if (failures == 0) {
        std::cout << "test_style: all checks passed\n";
        return 0;
    }
    std::cerr << "test_style: " << failures << " check(s) failed\n";
    return 1;
}
