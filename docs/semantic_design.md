# 成员 C：语义分析与数据模型设计说明

## 1. 模块目标

本模块负责将成员 B 生成的抽象语法节点 `SubtitleNode` 转换为内存数据结构
`std::vector<Subt>`，并提供全项目统一的时间转换函数：

- `std::int64_t timeToMs(const Time& time)`
- `Time msToTime(std::int64_t totalMs)`

模块文件：

- `include/Models.h`
- `src/Models.cpp`
- `include/Semantic.h`
- `src/Semantic.cpp`
- `tests/test_semantic.cpp`

## 2. 数据结构

`Models.h` 中冻结的数据结构如下：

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
```

字幕集合使用 `std::vector<Subt>` 存储，保持输入顺序，不排序、不合并、不改写正文。

## 3. 语义规则

### 3.0 核心语义规则汇总

```text
Cue.sid     = decimal(Index.value), 0 <= sid <= INT_MAX
Cue.begin   = decode(Time[0].value)
Cue.end     = decode(Time[1].value)
Cue.content = TextLines.content
0 <= hour <= INT_MAX
0 <= minute <= 59; 0 <= second <= 59; 0 <= msecond <= 999
begin_ms < end_ms
sid 在文档中唯一
```

### 3.1 analyze 流程

```text
遍历 SubtitleNode
  → 解析 sid，检查非负整数、无溢出，并检测文档内重复
  → 解析 begin/end 时间字符串
  → 严格校验 HH:MM:SS,mmm 形状与字段范围
  → timeToMs 转为毫秒
  → 判断 beginMs < endMs
  → 校验 content 合法性
  → 构造 Subt，按输入顺序加入 vector
```

### 3.2 详细语义规则

对每个语法节点执行完整校验，全部通过后才返回结果：

- **sid**
  - 必须是完整十进制无符号数字串；
  - 允许 `0` 和前导零；
  - 范围：`0 <= sid <= INT_MAX`；
  - 文档内唯一，重复编号在第二次出现位置报告 `SemanticError`。

- **时间字符串**
  - 严格形状：`HH:MM:SS,mmm`；
  - 小时至少 2 位数字，分钟、秒恰好 2 位，毫秒恰好 3 位；
  - 不允许内部空白或额外字符；
  - `hour` 范围 `0..INT_MAX`；
  - `minute`、`second` 范围 `0..59`；
  - `msecond` 范围 `0..999`；
  - 格式或范围错误抛出带对应时间位置的 `SemanticError`。

- **起止时间关系**
  - 使用 `timeToMs` 转换后必须满足 `begin_ms < end_ms`；
  - 相等或倒序均报 `SemanticError`；
  - 错误位置取 `beginLocation`，错误消息包含原始起止时间文本，便于主程序展示；
  - 教师原始字幕 `sid=21` 的倒置时间即由此规则检出。

- **正文 content**
  - 非空；
  - 禁止 `\r`；
  - 不允许首尾 `\n`；
  - 不允许内部空行 `\n\n`；
  - 仅空格或 Tab 的正文是合法的，不做 trim；
  - 数字、冒号、箭头、Unicode、前导/尾随空格等正文内容原样保留。

- **错误处理**
  - 统一抛出 `srt::SemanticError`，携带 `SourceLocation`；
  - 错误信息不嵌入行列前缀，由主程序统一格式化；
  - 输入校验失败时不返回半成品。

### 3.3 语义规则与属性对应表

| 语法节点/字段 | 语义规则 | 错误处理 |
|---|---|---|
| `Cue.sid` | `sid = decimal(Index.value)`，`0 <= sid <= INT_MAX`，文档内唯一 | 非纯数字/溢出/重复 → `SemanticError(indexLocation)`，重复报第二次出现位置 |
| `Cue.begin` | `Time = decode(Time[0].value)`，严格 `HH:MM:SS,mmm`，`hour<=INT_MAX`、`minute/second<=59`、`msecond<=999` | 格式或范围错误 → `SemanticError(beginLocation)` |
| `Cue.end` | `Time = decode(Time[1].value)`，规则同 `begin` | 格式或范围错误 → `SemanticError(endLocation)` |
| 起止关系 | `timeToMs(begin) < timeToMs(end)` | 相等或倒置 → `SemanticError(beginLocation)`，消息含原始起止时间 |
| `Cue.content` | `TextLines.content` 原样保留；非空；禁止 `\r`、首尾 `\n`、内部 `\n\n`；空格/Tab 不 trim | 非法正文 → `SemanticError(indexLocation)` |
| `Models.timeToMs` | `(((hour*60+minute)*60+second)*1000+msecond)`，`int64_t` 计算 | 字段越界 → `SemanticError` |
| `Models.msToTime` | 按毫秒/秒/分/小时除模分解 | 负数或 `hour > INT_MAX` → `SemanticError` |

### 3.4 实现说明

- `parseSid` 使用 `std::from_chars` 解析完整十进制无符号整数，并检查是否消费完整个字符串，避免溢出。
- `parseFixedNumber` 仅用于固定 2 位的分钟/秒和固定 3 位的毫秒；输入范围最多 `999`，不会发生 `int` 溢出。
- 时间格式错误在 `analyze` 层统一报告为 `Invalid begin time` / `Invalid end time`，同时通过 `SourceLocation` 和原始时间文本辅助定位；具体位数/范围细节由单元测试覆盖。
- 对 `content` 拒绝内部 `\n\n` 是依据核心 SRT 文法契约：合法语法层不会产生内部空行；若手工构造非法 AST 传入，则按规范抛出 `SemanticError`。

## 4. 时间转换公式与溢出处理

```text
totalMs = (((hour * 60 + minute) * 60 + second) * 1000 + msecond)
```

- 全程使用 `std::int64_t` 中间计算，避免 `int` 溢出；
- 最大合法时间为 `Time{INT_MAX, 59, 59, 999}`，约 `7.73e15 ms`，远小于 `int64_t` 上限；
- `timeToMs` 校验各字段范围，失败抛 `SemanticError`；
- `msToTime` 拒绝负数以及小时超过 `INT_MAX` 的输入，失败抛 `SemanticError`；
- 成员 D 的 `shiftSubtitles` 如遇无效模型调用时间转换抛出 `SemanticError`，由 D 捕获并转为 `EditError`。

## 5. 测试与运行结果

独立测试文件 `tests/test_semantic.cpp` 手工构造 `SubtitleNode`，不依赖词法/语法模块，覆盖：

- T01：`sid=0` 单条字幕；多块输入保持原顺序，不排序；
- T02：多行、数字、冒号、箭头、Unicode 正文原样保留；
- T05：仅空格正文、多行前后空格/Tab 保留；
- T07：秒 65、分钟 60 等范围错误；
- T09：负编号、溢出编号、非数字编号、`sid=INT_MAX`、重复编号及第二次出现位置；前导零规范化后重复编号（`01` 与 `1`）报第二次出现位置；
- T10：起止相等与倒置，包括 `hour=INT_MAX` 边界；使用 `sid=21` 相同的 `00:56:55,400 --> 00:01:21,400` 倒置时间样例验证报错；
- T11：`timeToMs`/`msToTime` 的 0、最大值、互逆、进位（60000ms、3600000ms、1:59:59,999）、负值、溢出；
- T21：空 AST 返回空 vector；
- 时间形状错误、正文空/CR/首尾 LF/内部空行等边界。

本地使用 Visual Studio 2022 + CMake（x64-Debug）构建并运行 `test_semantic.exe`，实际运行结果：

```text
All semantic tests passed.
test_semantic.exe (进程 24536) 已退出，代码为 0 (0x0)。
```

测试中故意触发的非法输入会抛出 `srt::SemanticError`，并由 `expectSemanticError` 捕获验证；这些异常属于预期测试行为，最终进程返回 0，表示全部用例通过。

集成说明：单元测试已验证 `sid=21` 对应的倒置时间样例会抛出 `SemanticError`；对教师原始 `data/subtitle.srt` 全量 1309 块的主程序集成验证，由成员 E 在总流程联调时最终确认。

## 6. 与其它模块的接口边界

- 依赖：`AST.h`、`SourceLocation.h`、`Errors.h`、`Models.h`；
- 不依赖：`Lexer.h`、`Token.h`、`Parser.h`、`StyleParser.h`；
- 下游依赖：成员 D 使用 `Time`、`Subt`、`timeToMs`、`msToTime`；成员 E 在主流程中调用 `analyze()`。
