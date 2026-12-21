# D · editor 模块设计报告

待负责人填写：设计目标、文法/规则（适用时）、算法、数据结构与接口、关键代码、测试用例及实际运行结果、已知限制。
# D · editor 模块设计报告

## 设计目标
实现字幕时间平移功能，对单条字幕的起始时间、结束时间同时加上偏移量；增加时间合法性校验，防止平移后出现负数时间，保障字幕时间有效。

## 文法规则（适用时）
本模块不涉及文法解析，此项无。

## 算法
1. 将 Time 结构体转为总毫秒数，方便数值加减；
2. 给起始、结束时间分别加上偏移量；
3. 判断平移后的时间是否小于 0，若小于 0 则抛出异常，拒绝非法时间；
4. 将新的总毫秒数转回 Time 时分秒毫秒结构，返回修改后的字幕。

## 数据结构与接口
### 数据结构
```cpp
struct Time {
    int hour{0};
    int minute{0};
    int second{0};
    int msecond{0};
};
struct Subt {
    int sid{0};
    Time begin;
    Time end;
    std::string content;
};
##对外接口
Subt shiftSubtitle(const Subt& sub, std::int64_t offsetMs);
##关键带码
#include "SubtitleEditor.h"
#include "Models.h"
#include <stdexcept>

namespace srt {
Subt shiftSubtitle(const Subt& sub, std::int64_t offsetMs)
{
    std::int64_t beginMs = timeToMs(sub.begin);
    std::int64_t endMs = timeToMs(sub.end);

    if (beginMs + offsetMs < 0 || endMs + offsetMs < 0)
    {
        throw std::runtime_error("时间平移后不能为负数");
    }

    Subt res = sub;
    res.begin = msToTime(beginMs + offsetMs);
    res.end = msToTime(endMs + offsetMs);
    return res;
}
}
用例	输入	预期结果
正常向后平移	字幕：00:00:00,000 ~ 00:00:02,000，偏移 +1000 ms	平移后：00:00:01,000 ~ 00:00:03,000，正常返回字幕
负偏移越界保护	字幕：00:00:00,500 ~ 00:00:02,000，偏移 -1000 ms	抛出异常，禁止生成负数时间
