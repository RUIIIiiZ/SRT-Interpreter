# A · 词法分析器设计报告

| 项目 | 内容 |
| --- | --- |
| 成员 | A |
| 负责文件 | `include/Token.h`、`include/Lexer.h`、`src/Lexer.cpp`、`tests/test_lexer.cpp`、`docs/lexer_design.md` |
| 规范基线 | `docs/DEVELOPMENT_SPEC.md`（v1.0 五人协作基线）第 6、7、12、14 节 |
| 实现语言与标准 | C++17，仅使用标准库 |
| 完成状态 | 成员 A 范围内已完成；Debug、Release 构建均通过，`test_lexer` 实测 **13/13 通过、373 项显式检查、0 失败** |

> 范围说明：本报告只声明成员 A 的词法模块结果。B、C、D、E 的文件保持骨架原样；全项目最终验收需在其余成员完成后由 E 集成执行，不能把本报告的结果表述为全组所有测试均已通过。

## 1. 设计目标与职责边界

`tokenize(source)` 把原始字节串转换成完整的 `std::vector<Token>`，由调用方拥有返回值。实现是单遍、手写的状态相关扫描器，不借助第三方 SRT 库，不使用整文件正则，也不读取文件。

词法层只回答“字节属于哪一类 Token、Token 的原文和起点在哪里”：

- 检查编号行、时间行、箭头的外部形状，识别结构行与正文行。
- 统一 BOM 和 LF、CRLF、单独 CR 的处理，按 UTF-8 字节定位。
- 在结构行的词法格式错误时抛出带位置的 `LexerError`，不返回半成品。
- **不**把编号或时间转换成整数，**不**检查分、秒、时的数值范围、编号范围、重复编号、起止先后或溢出，这些属于 C 的语义层。
- **不**解析字体/颜色标签，不解释正文内容；标签、数字、冒号、箭头、Unicode、前后空格在正文中一律原样保留。
- 输入提前结束时，词法层保留已成功识别的 Token 并补一个 `EndOfFile`，缺失的时间行、正文、箭头等结构完整性问题由 B 的 Parser 判断。

## 2. 冻结接口、Token 与位置约定

`include/Token.h` 和 `include/Lexer.h` 的接口与骨架逐字一致，未擅自修改；新增的实现只放在 `src/Lexer.cpp` 的 `srt` 命名空间及匿名命名空间中。

```cpp
namespace srt {
enum class TokenType {
    Index, Time, Arrow, TextLine, Newline, BlankLine, EndOfFile
};

struct Token {
    TokenType type;
    std::string value;
    SourceLocation location;
};

std::vector<Token> tokenize(const std::string& source);
}
```

各 Token 的 `value` 和 `location` 约定如下：

| TokenType | `value` | `location`（起点） |
| --- | --- | --- |
| `Index` | 仅数字；不含前后 HSPACE；保留前导零和全部数字，不转整数 | 第一个数字所在字节 |
| `Time` | 原始时间戳，如 `00:00:01,000`；不含两侧 HSPACE | 时间戳第一个数字 |
| `Arrow` | 固定为 `"-->"` | 第一个 `-` |
| `TextLine` | 整条非空逻辑行的原文，不含行结束符；不 trim，不转码 | 该行第 1 列 |
| `Newline` | 固定为 `"\n"` | 行末后第一列，即物理行结束符起点；无物理换行时是虚拟换行点 |
| `BlankLine` | 空串 `""` | 该空逻辑行第 1 列 |
| `EndOfFile` | 空串 `""` | 最后一个已处理字符之后；若以换行结束则在下一行第 1 列 |

位置规则：

1. 行号、列号均从 1 开始，列按**规范化后的 UTF-8 字节**计数，不按 Unicode 码点计数。一个汉字通常占 3 列。
2. 文件开头的一个 UTF-8 BOM（`EF BB BF`）先移除，不计入列；正文中间或第二个 BOM 不剥离，按普通字节处理。
3. 换行支持 LF、CRLF 和单独 CR，CRLF 只算一次逻辑换行；不把 CR/LF 写入正文或 `Newline.value`。
4. 空行严格定义为长度为 0 的逻辑行；仅由水平空白组成的行不是空行。文件末尾的单个换行不额外产生 `BlankLine`。
5. 最后一行无物理换行时合成 `Newline`，其位置与 `EndOfFile` 可相同。每次成功返回都恰好带一个 `EndOfFile`，且它是最后一个元素。

例如空输入返回 `EndOfFile("") @ 1:1`；输入 `"\n"` 返回 `BlankLine("") @ 1:1`、`EndOfFile("") @ 2:1`；输入 `"1"` 返回 `Index("1") @ 1:1`、`Newline("\n") @ 1:2`、`EndOfFile("") @ 1:2`。

## 3. 词法规则（状态相关）

```text
DIGIT       = '0' ... '9';
HSPACE      = ' ' | '\t';
INDEX       = DIGIT, { DIGIT };
HOUR        = DIGIT, DIGIT, { DIGIT };
TWO         = DIGIT, DIGIT;
THREE       = DIGIT, DIGIT, DIGIT;
TIME        = HOUR, ':', TWO, ':', TWO, ',', THREE;
ARROW       = '-->';
TEXT_LINE   = 在 READ_TEXT 状态下的非空逻辑行原文；
NEWLINE     = 逻辑行结束符（输出统一为 "\n"）；
BLANK_LINE  = 空逻辑行（若存在行结束符则连同它一起识别）；
EOF         = 输入结束。
```

结构行的整行形状由状态机约束：

```text
indexLine = HSPACE*, INDEX, HSPACE*;
timeLine  = HSPACE*, TIME, HSPACE*, ARROW, HSPACE*, TIME, HSPACE*;
```

- 编号行允许前后任意个 ASCII 空格或 Tab，至少一位 ASCII 数字；允许 `0`、前导零、任意多位数字；负号、字母、全角数字和额外字段均非法。数字后若还有非 HSPACE 字节，报该字节位置。
- 时间的 `HOUR` 至少两位且可任意多位，不设上限；`TWO` 恰为两位，`THREE` 恰为三位。因此 `00:60:65,999` 是合法 `Time` Token（数值范围留给 C 报错），`00:000:01,000`、`00:00:01,00`、`00:00:01,0000` 不是合法形状。
- 箭头只能是连续的 `-->`；首尾时间戳两侧及箭头两侧允许零个或多个 HSPACE，但时间戳内部禁止空白，整行也禁止坐标等附加字段。
- `READ_TEXT` 状态对整行不再做词法格式检查，所以 `123: -->`、`00:00:03,000 --> 00:00:04,000`、`<font=3>` 或单独的空白行都只是正文原文。

## 4. 状态机、数据结构与算法

### 4.1 状态图

```mermaid
stateDiagram-v2
    [*] --> EXPECT_INDEX
    EXPECT_INDEX --> EXPECT_INDEX: 空行 / BlankLine
    EXPECT_INDEX --> EXPECT_TIME: 合法编号行 / Index, Newline
    EXPECT_INDEX --> LexerError: 非空且格式错误
    EXPECT_TIME --> READ_TEXT: 合法时间行 / Time, Arrow, Time, Newline
    EXPECT_TIME --> EXPECT_INDEX: 空行 / BlankLine
    EXPECT_TIME --> LexerError: 非空且格式错误
    READ_TEXT --> READ_TEXT: 非空正文行 / TextLine, Newline
    READ_TEXT --> EXPECT_INDEX: 空行 / BlankLine
    EXPECT_INDEX --> [*]: EOF / EndOfFile
    EXPECT_TIME --> [*]: EOF / EndOfFile
    READ_TEXT --> [*]: EOF / EndOfFile
    LexerError --> [*]
```

状态图的独立渲染版见下图（PNG 同时保存在 [`docs/evidence/lexer_state_machine.png`](evidence/lexer_state_machine.png)）：

![成员 A 词法分析器状态机](evidence/lexer_state_machine.png)

EOF 在任一状态都直接结束扫描：已经成功识别的 Token 保留，再追加且只追加一个 `EndOfFile`。例如只有编号、只有编号加时间行、或时间行后立即 EOF，词法层都成功返回，由 Parser 报 `ParseError`。

### 4.2 状态转移表

| 当前状态 | 当前逻辑行/事件 | 输出 | 后继状态 |
| --- | --- | --- | --- |
| `EXPECT_INDEX` | 空行 | `BlankLine` | `EXPECT_INDEX` |
| `EXPECT_INDEX` | 非空且符合 `indexLine` | `Index`、`Newline` | `EXPECT_TIME` |
| `EXPECT_INDEX` | 非空但不符合 `indexLine` | 抛 `LexerError`，不返回 Token | 终止 |
| `EXPECT_TIME` | 空行 | `BlankLine` | `EXPECT_INDEX`（由 B 识别缺时间行） |
| `EXPECT_TIME` | 非空且符合 `timeLine` | `Time`、`Arrow`、`Time`、`Newline` | `READ_TEXT` |
| `EXPECT_TIME` | 非空但不符合 `timeLine` | 抛 `LexerError`，不返回 Token | 终止 |
| `READ_TEXT` | 空行 | `BlankLine` | `EXPECT_INDEX` |
| `READ_TEXT` | 非空行 | `TextLine`、`Newline` | `READ_TEXT` |
| 任意状态 | EOF | `EndOfFile` | 成功返回 |

例如 `index -> 空行 -> 下一编号` 时，`EXPECT_TIME` 看到空行只发出 `BlankLine` 并回到 `EXPECT_INDEX`；下一行若是合法编号则仍可继续扫描，最终由 Parser 判断缺少时间行，而不会由 Lexer 越权报语法错误。

### 4.3 数据结构与复杂度

实现内部定义三个轻量结构：

- `LogicalLine { offset, length, number }`：逻辑行在去 BOM 后的原输入中的字节范围及物理行号。
- `LineTable { vector<LogicalLine> lines, SourceLocation eof }`：一次分行得到的行索引表和预先算好的 EOF 位置。
- `TokenSpan { offset, length }`：时间戳的字节范围，用于生成 `Time.value` 与起点。

`splitLogicalLines` 只扫描一遍输入：遇到 CR 时向前看一个字节，若为 LF 则一起消费，否则只消费 CR；随后行号加一。它只记录视图范围，不生成规范化副本，不改变正文。`tokenize` 先剥离开头 BOM，再按上述状态循环；每个结构行先完整验证，再一次性追加该行 Token，因此异常路径不会向结果写入半行。时间扫描是有限状态的前瞻过程：小时数字贪心读完再检查冒号，分、秒、毫秒按固定宽度检查。所有字符判断使用显式 ASCII 范围比较，不对带符号 `char` 调用 `isdigit`。

设输入长度为 `n` 字节、逻辑行数为 `L`、成功返回的 Token 数为 `T`：时间为 `O(n)`（每个字节至多参与分行和词法检查各一次），辅助空间为 `O(L)`，返回向量空间为 `O(T)`。没有全局可变状态；`source` 为 `const` 引用且从不修改，多次调用同一输入得到相同结果，返回向量及其字符串完全由调用方拥有。

## 5. 错误契约与定位

错误统一抛出 `srt::LexerError`，继承自冻结的 `SRTError`。`what()` 是不带固定行列前缀的原因文本，行列由 `error.location()` 提供；库模块中没有 `cout`、`cerr`、`exit`，也不吞异常。

定位规则是全文件统一的“**第一个不能按期望文法解释的字节**”：

- 遇到非法字符时指向该字节列。
- 字段位数不足或行提前结束、而后面还要求某个字符/数字时，指向要求该字符的位置；若已到行末，则为行末后一列。
- 非法箭头指向第一处与 `-->` 不匹配的字节；第二时间戳、行尾多余内容同理。
- 错误位置只按当前逻辑行内的 UTF-8 字节列计，不用文件绝对偏移；BOM 不计入第一行的列。

实际测试覆盖的例子（均为第 2 行的列号；第一行是合法的 `0`）：

| 非法时间行片段 | 抛出位置 | 原因 |
| --- | --- | --- |
| `0:00:01,000 --> ...` | 2:2 | 小时只有一位，冒号处需要第二位 |
| `00:0:01,000 --> ...` | 2:5 | 分钟只有一位，在 `:` 处缺少第二位 |
| `00:000:01,000 --> ...` | 2:6 | 分钟第三位应改成 `:`，实际仍是数字 |
| `00:00:01,00 --> ...` | 2:12 | 毫秒不足三位，在空格处要求第三位 |
| `00:00:01,000 -> ...` | 2:15 | 第二处箭头字符应为 `-`，实际为 `>` |
| `00:00:01,000 ---> ...` | 2:16 | 箭头后多出的 `-` 不能匹配 `>` |
| `00:00:01,000 --> 00:00:02,000 extra` | 2:31 | 第二时间戳及空格后出现不允许的附加字段 |

编号行同理：`abc` 在第 1 列，`  -12` 在第 3 列，`12a` 在第 3 列，`12 34` 在第 4 列；全角数字不是 ASCII 数字。结构行上下文中只有空串才是空行，`" \t "` 会因缺少数字而在行末后一列报错。异常不会返回半成品 `vector`。

## 6. 关键实现代码

完整的可编译实现见 `src/Lexer.cpp`；下面只摘出状态循环和核心扫描入口，姓名、函数名和 4 空格缩进与提交代码一致。

```cpp
std::vector<Token> tokenize(const std::string& source) {
    std::size_t bomLength = 0;
    if (source.size() >= 3 && static_cast<unsigned char>(source[0]) == 0xEFU &&
        static_cast<unsigned char>(source[1]) == 0xBBU &&
        static_cast<unsigned char>(source[2]) == 0xBFU) {
        bomLength = 3;
    }

    const std::string_view text(source.data() + bomLength,
                                source.size() - bomLength);
    const LineTable table = splitLogicalLines(text);
    std::vector<Token> tokens;
    tokens.reserve(table.lines.size() * 4 + 1);
    LexerState state = LexerState::ExpectIndex;

    for (const LogicalLine& line : table.lines) {
        const std::string_view lineText = text.substr(line.offset, line.length);
        switch (state) {
        case LexerState::ExpectIndex:
            if (lineText.empty()) {
                tokens.push_back(makeBlankLine(line));
            } else {
                scanIndexLine(lineText, line, tokens);
                state = LexerState::ExpectTime;
            }
            break;
        case LexerState::ExpectTime:
            if (lineText.empty()) {
                tokens.push_back(makeBlankLine(line));
                state = LexerState::ExpectIndex;
            } else {
                scanTimeLine(lineText, line, tokens);
                state = LexerState::ReadText;
            }
            break;
        case LexerState::ReadText:
            if (lineText.empty()) {
                tokens.push_back(makeBlankLine(line));
                state = LexerState::ExpectIndex;
            } else {
                scanTextLine(lineText, line, tokens);
            }
            break;
        }
    }

    tokens.push_back(Token{TokenType::EndOfFile, std::string{}, table.eof});
    return tokens;
}
```

时间扫描的关键约束是“先完整验证、再追加”：

```cpp
// 读取 TIME：HOUR(至少两位), ':', TWO, ':', TWO, ',', THREE。
TokenSpan scanTime(std::string_view text, std::size_t& cursor,
                   std::size_t lineNumber) {
    const std::size_t start = cursor;
    const std::size_t hourStart = cursor;
    while (cursor < text.size() && isAsciiDigit(text[cursor])) ++cursor;
    if (cursor - hourStart < 2) {
        reportLexerError("timestamp hour must have at least two digits",
                         lineNumber, cursor + 1);
    }
    expectCharacter(text, cursor, ':', lineNumber,
                    "expected ':' after hour in timestamp");
    expectDigits(text, cursor, 2, lineNumber,
                 "expected two digits for minute in timestamp");
    expectCharacter(text, cursor, ':', lineNumber,
                    "expected ':' after minute in timestamp");
    expectDigits(text, cursor, 2, lineNumber,
                 "expected two digits for second in timestamp");
    expectCharacter(text, cursor, ',', lineNumber,
                    "expected ',' after second in timestamp");
    expectDigits(text, cursor, 3, lineNumber,
                 "expected three digits for millisecond in timestamp");
    return TokenSpan{start, cursor - start};
}
```

## 7. 测试设计、实际 Token 与运行结果

### 7.1 测试方法与环境

`tests/test_lexer.cpp` 只包含 `Lexer.h` 和 `Errors.h`，不调用 A/B/C/D 的业务实现，不写入 `data/subtitle.srt` 或任何文件，不依赖外部测试框架。每个测试用显式条件检查，失败立即计数并最终返回非零；没有使用会在 Release 下被 `NDEBUG` 移除的 `assert`。测试所用 UTF-8 文本以 C++17 `u8` 字面量保存，源文件为 UTF-8，MSVC 编译选项含 `/utf-8`。

实际环境：Windows x64、Visual Studio Community 2026 18.13.2、MSVC 19.52.37032.0（工具集 14.52）、CMake 4.3.1-msvc1、C++17、Debug 配置。

在项目根目录实际执行的构建/测试命令：

```powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_CONFIGURATION_TYPES=Debug -DBUILD_TESTING=ON
cmake --build build --config Debug --target test_lexer --parallel
.\build\Debug\test_lexer.exe
ctest --test-dir build -C Debug -R "^(contract|lexer)$" --output-on-failure
```

### 7.2 规范示例的实际 Token 流

对输入 `0\n00:00:01,000 --> 00:00:25,000\n123: -->\n`，实际返回的顺序、值与位置为：

| 序号 | Token | 值 | 位置 |
| --- | --- | --- | --- |
| 0 | `Index` | `"0"` | 1:1 |
| 1 | `Newline` | `"\n"` | 1:2 |
| 2 | `Time` | `"00:00:01,000"` | 2:1 |
| 3 | `Arrow` | `"-->"` | 2:14 |
| 4 | `Time` | `"00:00:25,000"` | 2:18 |
| 5 | `Newline` | `"\n"` | 2:30 |
| 6 | `TextLine` | `"123: -->"` | 3:1 |
| 7 | `Newline` | `"\n"` | 3:9 |
| 8 | `EndOfFile` | `""` | 4:1 |

其中正文 `123: -->` 中的冒号和箭头没有被当成结构行，体现了 `READ_TEXT` 状态优先于行首猜测。

### 7.3 覆盖矩阵

| 测试组（实际输出名） | 覆盖点 |
| --- | --- |
| `T01_spec_example_token_stream` | 规范示例的 9 个 Token 的类型、值、位置，正文含冒号和箭头 |
| `T02_body_is_byte_exact` | 多行正文；数字、冒号、箭头、伪标签、Unicode、Tab、前导/尾随空格逐字节保留；UTF-8 按字节计列 |
| `T03_blank_lines_and_multiple_cues` | 前置空行、连续空行、块间空行、尾部空行、多块；LF、CRLF、单独 CR 混排且不把一个 CRLF 当两次换行 |
| `T04_BOM_and_LF_CRLF_CR_equivalence` | 开头一个 BOM 不计列；LF/CRLF/CR/混排等价；有/无末尾换行；BOM-only；合成 `Newline` 与 EOF 同点 |
| `T05_whitespace_only_text_line_is_preserved` | 仅空格/Tab 的正文行是 `TextLine` 不是 `BlankLine`，原文保留；结构行下同类输入报错 |
| `timeline_horizontal_whitespace_variants` | 时间行前后、箭头两侧的 0 个/多个空格与 Tab；Token 起点和 `Newline` 列为行末后一列 |
| `T07_time_ranges_are_not_checked_by_lexer` | 分钟 `60`、秒 `65`、超长小时和超长带前导零编号均只按词法接受并保留原文 |
| `empty_and_EOF_truncated_inputs_emit_EOF` | 空文档、BOM-only、仅一个换行（含 CRLF/CR）、只有编号、编号后 EOF、只有时间行、缺正文等：恰好一个 EOF，不替 Parser 报错 |
| `blank_during_EXPECT_TIME_returns_to_EXPECT_INDEX` | `EXPECT_TIME` 遇到空行只发 `BlankLine` 并回索引态，后续合法块仍能扫描 |
| `T06_index_errors_report_first_invalid_column` | 非数字开头、负数、数字后杂字符、两组数字、全角数字、BOM 不在开头、分隔空行后的非法编号：类型与精确列号 |
| `T06_time_and_arrow_errors_report_first_invalid_column` | 时/分/秒/毫秒位数、分隔符、非法箭头/多余箭头、缺箭头/第二时间戳、附加字段、缺时间行；23 个位置断言 |
| `calls_are_repeatable_and_results_own_their_values` | 同输入重复调用一致；输入不变；修改调用方持有的返回值不影响其他调用 |
| `T24_teacher_original_data_all_tokens` | 只读扫描教师原始 `data/subtitle.srt`，全量计数、EOF 位置、编号顺序、`sid=21` 原样识别、原始尾随空格保留 |

### 7.4 实际运行输出

直接运行 `build\Debug\test_lexer.exe` 的完整标准输出（同时保存在 [`docs/evidence/lexer_test_output.txt`](evidence/lexer_test_output.txt)）：

```text
[PASS] T01_spec_example_token_stream (10 checks)
[PASS] T02_body_is_byte_exact (14 checks)
[PASS] T03_blank_lines_and_multiple_cues (25 checks)
[PASS] T04_BOM_and_LF_CRLF_CR_equivalence (140 checks)
[PASS] T05_whitespace_only_text_line_is_preserved (12 checks)
[PASS] timeline_horizontal_whitespace_variants (20 checks)
[PASS] T07_time_ranges_are_not_checked_by_lexer (10 checks)
[PASS] empty_and_EOF_truncated_inputs_emit_EOF (55 checks)
[PASS] blank_during_EXPECT_TIME_returns_to_EXPECT_INDEX (13 checks)
[PASS] T06_index_errors_report_first_invalid_column (16 checks)
[PASS] T06_time_and_arrow_errors_report_first_invalid_column (46 checks)
[PASS] calls_are_repeatable_and_results_own_their_values (3 checks)
[PASS] T24_teacher_original_data_all_tokens (9 checks)

Summary: 13 passed, 0 failed tests; 373 explicit checks.
```

进程退出码为 0。通过 CTest 同一次实际构建中执行接口契约测试和词法测试，结果为：

```text
1/2 Test #1: contract .........................   Passed
2/2 Test #2: lexer ............................   Passed
100% tests passed, 0 tests failed out of 2
```

`contract` 只验证冻结接口类型和基础默认字段，不能替代业务测试；`lexer` 是成员 A 的业务测试。其余成员的测试仍是返回 77 的骨架占位，本报告没有把它们计为通过；全组 8 项最终测试的无失败/无跳过验收由 E 在集成完成后执行。

同一 Visual Studio 工程另以 `--config Release` 重建并直接运行 `build\Release\test_lexer.exe`，实测同样为 `13 passed, 0 failed tests; 373 explicit checks.`，退出码 0。测试程序不使用 `assert`，该结果不依赖 `NDEBUG` 是否定义。

### 7.5 教师原始数据全量核对

测试以二进制只读方式读取教师原文件，不写回、不改名、不覆盖。文件 SHA-256 在运行前后与本项目骨架原件一致：

```text
D2C4F43FF2B43A3B0291B473ECCBD58FE0464119E1C07AD40FF2B167A32AB5BB
```

该文件共 87634 字节、5669 个 CRLF、无 BOM；扫描后的实际 Token 计数为：

| TokenType | 实际数量 | 说明 |
| --- | ---: | --- |
| `Index` | 1309 | 值为十进制 `0` 到 `1308`，首块原始行是带尾随空格的 `"0 "`，Token 值只存 `"0"` |
| `Time` | 2618 | 每块两个，原文保留 |
| `Arrow` | 1309 | 每块一个 |
| `TextLine` | 1742 | 876 块各有 1 行正文，433 块各有 2 行正文：`876 + 433×2` |
| `Newline` | 4360 | 与 4360 条非空逻辑行一一对应 |
| `BlankLine` | 1309 | 每块之后一个空逻辑行；末尾两个连续 CRLF 中，第二个属于这个 `BlankLine` |
| `EndOfFile` | 1 | 位于 5670:1，是最后一个 Token |
| **合计** | **12648** | 与按原始行独立统计的结果一致 |

对题目特别指出的 `sid=21`，词法层实际得到相邻的以下原文，并继续成功扫描完整文件：

```text
Index("21") Newline
Time("00:56:55,400") Arrow("-->") Time("00:01:21,400") Newline
TextLine("The Library, years later.") Newline
```

这里结束时间在语义上早于开始时间，但时间和箭头本身的词法形状合法，所以 Lexer 不报 `SemanticError`，也不篡改 Token。另检查到原文件正文 `"The late fourth century A.D. the "` 的结尾空格被原样保留，没有被 trim。

## 8. 已知边界与限制

1. **只做词法分析。** 非数字编号范围、重复编号、负/超范围时间、分秒越界、起止倒置、编号不连续等由 C 检查；编号前导零在 `Index.value` 中保留，输出时规范化为十进制由 D/C 的序列化链负责。
2. **提前 EOF 不是 LexerError。** 只有编号或只有时间行的残块仍返回完整 Token 前缀加一个 EOF；这是为 B 保留语法诊断空间的规范要求，不代表文档合法。若应该出现时间行的位置出现非空且非时间格式的行，它属于结构行词法格式错误，Lexer 会立即抛 `LexerError`（规范明确允许这种分类）。
3. **正文不是无限吸收区。** 进入 `READ_TEXT` 后任意非空行都是正文；只有真正的空逻辑行才结束正文并回到 `EXPECT_INDEX`。因此空行后出现的非法编号行、空白-only 行、时间格式错误的候选结构行都会报错，而不会静默并入正文。
4. **空白和空行严格区分。** 仅包含空格或 Tab 的行只在正文中合法且原样保留；在需要编号或时间的结构状态中，它不是空行，不能作为块分隔符。
5. **不校验 UTF-8、不转码。** 规范要求按字节保留；本实现不做编码合法性检查，不会把非法字节序列替换掉或丢弃，Unicode 仅影响列号字节数。
6. **不处理选做样式。** 颜色/字号标签在词法阶段只是 `TextLine.value` 的普通字节；样式解析及 `StyleError` 属于 E 的 `parseStyles`，不影响核心模式。
7. **错误列采用明确边界。** 词法错误定位到第一处不符合期望文法之处；字段位数不足时指向要求下一位的位置或行末后一列，而不是一律指向时间戳首列。该规则在实现、测试和本报告中一致。

## 9. 结论

成员 A 已交付冻结的 Token/Lexer 接口、完整的手写词法分析器、覆盖 T01–T07、T08 的提前 EOF 情形、T21 空文档和 T24 原始语料的独立测试，以及本设计报告和原始测试输出证据。Visual Studio 2026 的 MSVC 工具链实际构建成功，`test_lexer` 13 组测试全部通过（373 项显式检查，退出码 0），`contract` 接口契约测试通过。模块只依赖标准库和冻结的 `SourceLocation`、`Errors`，没有修改其他成员的业务文件，可由 B、C、D、E 在集成时直接链接使用。
