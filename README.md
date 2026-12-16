# SRT 字幕解释器 · C++17 项目开发规范

**版本：v1.0 · 五人协作基线**  
适用：《编译原理》三级项目（小组项目）  
状态：接口冻结候选；小组确认后作为唯一开发依据。

## 1. 项目范围与交付目标

教师任务要求：词法文法、语法文法及相应分析器；将字幕解释为含 sid、begin、end、content 的对象并存入链表或数组；实现整体时间平移并更新字幕文件；报告包含文法（含语义规则）、程序代码、运行结果。教师特别强调正文可包含数字、冒号等任意字符，并可包含多行。时间范围合法性检查是教师建议的进一步功能，本项目将其纳入验收。字体颜色标签为选做功能。报告命名为组号.pdf，按教师要求提交至 lixin@stu.edu.cn；未完成的任务必须说明困难。

本规范确定 C++17、标准库、CMake、CTest、命令行入口、vector 存储、手写状态机与递归下降分析。图形界面不属于必做；禁止用第三方 SRT 库或单一整文件正则代替词法/语法分析。可使用标准库完成辅助转换。教师原始字幕已上传至 [`data/subtitle.srt`](data/subtitle.srt)。实测共 1309 个字幕块（编号 0–1308），其中单行正文 876 个、多行正文 433 个；采用 CRLF 换行，含尾随空格及 `<i>`、`</ i>`、`</ I>` 等普通正文。已知 sid=21 的时间行为 `00:56:55,400 --> 00:01:21,400`，起止时间倒置，必须报告语义错误，不得静默修改原始文件。

## 2. 分工、依赖与交付

| 成员 | 模块及代码所有权 | 测试 | 报告 |
|---|---|---|---|
| A | Token.h、Lexer.h、Lexer.cpp | test_lexer.cpp | lexer_design.md：词法文法、状态机、Token、运行结果 |
| B | AST.h、Parser.h、Parser.cpp | test_parser.cpp | parser_design.md：EBNF、递归下降、语法节点、运行结果 |
| C | Models.h/.cpp、Semantic.h/.cpp | test_semantic.cpp | semantic_design.md：语义规则、对象存储、时间转换、运行结果 |
| D | SubtitleEditor.h/.cpp、SRTReader.h/.cpp、SRTWriter.h/.cpp | test_editor.cpp、test_writer.cpp | editor_design.md：读写、平移算法、边界与运行结果 |
| E | StyleParser.h/.cpp、main.cpp、CMakeLists.txt、SourceLocation.h、Errors.h、README.md、test_contract.cpp；接口维护和集成 | test_style.cpp、test_integration.cpp | integration_design.md：总架构、扩展、测试、总结、报告汇总 |

公共头文件由各模块负责人维护，E 统筹批准接口变更。任何成员不得单方面改变已冻结接口。每人负责自己的单元测试、文档、实际运行证据及缺陷修复；E 不替其他成员补写业务逻辑。A/B/C/D 负责必做链路，E 优先完成 CLI 和集成，之后再实现选做标签。建议 A 审 B、B 审 A、C 审 D、D 审 C、E 的 PR 由至少一名其他成员审核。

## 3. 架构和调用关系

```
main (E)
  ├─ readSRT(path) (D) → std::string
  ├─ tokenize(source) (A) → vector<Token>
  ├─ parse(tokens) (B) → vector<SubtitleNode>
  ├─ analyze(nodes) (C) → vector<Subt>
  ├─ parseStyles(content) (E，可选，只读预览/验证)
  ├─ shiftSubtitles(items, deltaMs) (D)
  │    └─ timeToMs / msToTime (C)
  └─ writeSRT(items, path) (D)
       └─ serializeSRT(items) (D)
```

依赖方向：Lexer→Token；Parser→Token、AST；Semantic→AST、Models；Editor/Writer→Models；StyleParser 独立；main 负责组合。所有模块可使用 SourceLocation、Errors。禁止反向依赖、循环 include、业务模块调用 main、解析器重新读取文件。A/B/C/D 的输入均为 const 引用；返回值由调用方拥有，不使用裸 owning pointer、全局可变状态或跨模块共享可变对象。

## 4. 目录和环境

```
SRT-Interpreter/
├── CMakeLists.txt
├── include/             # 下节列出全部公共头文件
├── src/                 # 各模块同名 .cpp 和 main.cpp
├── tests/               # test_contract、test_lexer、test_parser、test_semantic
│                        # test_editor、test_writer、test_style、test_integration
├── data/
│   └── subtitle.srt     # 教师原始数据，不得覆盖
├── output/              # 生成文件（不纳入 Git）
├── docs/                # 五个模块报告草稿
├── README.md
└── .gitignore
```

C++17 标准兼容的 GCC/Clang/MSVC；Windows 可使用 Visual Studio 2022 或 MinGW-w64 GCC 13+；CMake >= 3.16。仅依赖标准库，无需安装 GoogleTest；使用独立测试可执行文件和 CTest。不得提交 build 目录、本地绝对路径、IDE 用户配置。

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Windows 多配置生成器的可执行文件通常为 build/Debug/srt_interpreter.exe；单配置生成器通常在 build/ 根目录。以实际生成器为准。CMake target srt_core 包含业务实现，不包含 main；srt_interpreter 与各测试链接 srt_core。

## 5. 公共接口（完整头文件见项目 include/）

所有符号位于 `namespace srt`；头文件使用 `#pragma once`，包含自身所需标准头；头文件不得 `using namespace std;`。以下定义与骨架一致，若文档与头文件出现冲突，先暂停相关合并并由 E 协调同步，不能各自猜测。

### `SourceLocation.h`

```cpp
#pragma once
#include <cstddef>
namespace srt {
struct SourceLocation {
    std::size_t line{0};
    std::size_t column{0};
};
} // namespace srt
```

### `Errors.h`

```cpp
#pragma once
#include "SourceLocation.h"
#include <stdexcept>
#include <string>
namespace srt {
class SRTError : public std::runtime_error {
public:
    explicit SRTError(const std::string& message, SourceLocation location = {})
        : std::runtime_error(message), location_(location) {}
    SourceLocation location() const noexcept { return location_; }
private:
    SourceLocation location_;
};
class LexerError : public SRTError { public: using SRTError::SRTError; };
class ParseError : public SRTError { public: using SRTError::SRTError; };
class SemanticError : public SRTError { public: using SRTError::SRTError; };
class EditError : public SRTError { public: using SRTError::SRTError; };
class IOError : public SRTError { public: using SRTError::SRTError; };
class StyleError : public SRTError { public: using SRTError::SRTError; };
} // namespace srt
```

### `Token.h`

```cpp
#pragma once
#include "SourceLocation.h"
#include <string>
namespace srt {
enum class TokenType { Index, Time, Arrow, TextLine, Newline, BlankLine, EndOfFile };
struct Token {
    TokenType type;
    std::string value;
    SourceLocation location;
};
} // namespace srt
```

### `Lexer.h`

```cpp
#pragma once
#include "Token.h"
#include <string>
#include <vector>
namespace srt {
std::vector<Token> tokenize(const std::string& source);
} // namespace srt
```

### `AST.h`

```cpp
#pragma once
#include "SourceLocation.h"
#include <string>
namespace srt {
struct SubtitleNode {
    std::string sid;
    std::string beginTime;
    std::string endTime;
    std::string content;
    SourceLocation indexLocation;
    SourceLocation beginLocation;
    SourceLocation endLocation;
};
} // namespace srt
```

### `Parser.h`

```cpp
#pragma once
#include "AST.h"
#include "Token.h"
#include <vector>
namespace srt {
std::vector<SubtitleNode> parse(const std::vector<Token>& tokens);
} // namespace srt
```

### `Models.h`

```cpp
#pragma once
#include <cstdint>
#include <string>
namespace srt {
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
std::int64_t timeToMs(const Time& time);
Time msToTime(std::int64_t totalMs);
} // namespace srt
```

### `Semantic.h`

```cpp
#pragma once
#include "AST.h"
#include "Models.h"
#include <vector>
namespace srt {
std::vector<Subt> analyze(const std::vector<SubtitleNode>& nodes);
} // namespace srt
```

### `SubtitleEditor.h`

```cpp
#pragma once
#include "Models.h"
#include <cstdint>
#include <vector>
namespace srt {
std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs);
} // namespace srt
```

### `SRTReader.h`

```cpp
#pragma once
#include <filesystem>
#include <string>
namespace srt {
std::string readSRT(const std::filesystem::path& path);
} // namespace srt
```

### `SRTWriter.h`

```cpp
#pragma once
#include "Models.h"
#include <filesystem>
#include <string>
#include <vector>
namespace srt {
std::string serializeSRT(const std::vector<Subt>& items);
void writeSRT(const std::vector<Subt>& items, const std::filesystem::path& path);
} // namespace srt
```

### `StyleParser.h`

```cpp
#pragma once
#include <string>
#include <vector>
namespace srt {
struct Style {
    int fontSize{5};
    std::string color{"black"};
};
struct TextSegment {
    std::string content;
    Style style;
};
std::vector<TextSegment> parseStyles(const std::string& content);
} // namespace srt
```

## 6. 输入格式、位置和错误契约（全员遵守）

- 输入为 UTF-8 字节串，可带文件开头一个 UTF-8 BOM；A 移除该 BOM。正文按字节保留，不对 UTF-8 做额外编码校验或自动转码。支持 LF、CRLF、单独 CR，统一解释为 LF。输出 UTF-8 无 BOM、LF。保证语义/正文往返一致，不要求原文件字节级完全一致。
- 行号、列号从 1 开始，列按规范化后的 UTF-8 字节计数（BOM 不计列）；0 表示未知位置。Token 位置为起始字节，换行位置为行末后第一列，EOF 位于最后已处理物理字符之后；若最后是换行，则 EOF 在下一行第 1 列。虚拟换行与 EOF 可位于同一点。空行 Token 位置为第 1 列。
- 空行定义为长度为 0 的逻辑行；仅含空格或 Tab 的正文行不是空行，必须保留。空行是块分隔符，因此正文内部真正的空行不受核心 SRT 文法支持。无空行分隔时后续疑似编号/时间行仍属于正文，不能无歧义地猜测新块。这些属于明确的格式边界。
- 编号行允许前后 ASCII 空格、Tab；至少一位 ASCII 数字，允许编号 0（教师示例），允许前导零；负号不合法。不要求编号连续、从 1 开始或按时间排序。C 检查编号整数范围和重复编号。输出编号规范化为十进制。
- 时间行格式为 `HH:MM:SS,mmm --> HH:MM:SS,mmm`，小时至少两位数字，分钟/秒恰好两位，毫秒恰好三位。时间行允许前后及箭头两侧零个或多个 ASCII 空格或 Tab；时间戳内部禁止空白。禁止附加坐标等未定义字段。
- 文档允许前置/尾部空行和连续多个分隔空行，允许空文档（空 vector）；完整字幕块至少一行非空长度正文。文件末尾无换行也可解析。正文内的数字、时间戳、箭头、冒号、标签、前导/尾随空格均保持原样。标签仅在 E 的选做模式解释。
- SRTError 及其派生类为业务异常；message 不嵌入固定格式的行列前缀，由 main 统一展示。禁止在库模块中直接 cout/cerr、exit 或吞掉异常。错误发生时不返回半成品；CLI 返回非零。对缺少上下文的编辑/文件错误 location 可为 {0,0}，message 应含字幕编号或文件路径。
- 词法错误示例：时间字段数字位数不符、非法编号行字符、非法箭头。语法错误示例：文件结束导致块不完整、缺少正文、不符合 Token 顺序。语义错误示例：分秒范围越界、重复编号、起止关系非法、整数溢出。Lexer 状态决定结构行类型，错误分类以最先检测到的层为准；例如缺少时间行但下一行非时间格式，LexerError 合理。

## 7. 成员 A：词法分析器

**目标**：将原始字符串转换为完整 Token 序列，手写扫描器。禁止直接生成 Subt 或校验时间数值范围。

词法规则（EBNF 风格，状态相关）：

```text
DIGIT       = '0' ... '9';
HSPACE      = ' ' | '\t';
INDEX       = DIGIT, {DIGIT};
HOUR        = DIGIT, DIGIT, {DIGIT};
TWO         = DIGIT, DIGIT;
THREE       = DIGIT, DIGIT, DIGIT;
TIME        = HOUR, ':', TWO, ':', TWO, ',', THREE;
ARROW       = '-->';
TEXT_LINE   = nonempty logical line in READ_TEXT state;
NEWLINE     = logical line terminator (normalized to LF);
BLANK_LINE  = empty logical line, including its terminator if present;
EOF         = end of input;
```

Token 约定：Index.value 只存数字；Time.value 为原始时间戳；Arrow.value 为 `-->`；TextLine.value 为整行原文（不含行结束符）；Newline.value 为 `\n`；BlankLine.value 和 EndOfFile.value 为 `""`。每条非空逻辑行发一个 Newline（最后无物理换行则合成一个）；空行只发 BlankLine，不再发 Newline。每次成功扫描必须恰好发一个 EOF。文件末尾单个换行不产生额外空行。

状态机：EXPECT_INDEX 跳过/发出空行，非空行扫描 INDEX；EXPECT_TIME 扫描两个 TIME 及 ARROW，空行则发 BlankLine 并回 EXPECT_INDEX（由 B 报结构错误）；READ_TEXT 发 TextLine，遇到空行回 EXPECT_INDEX。若 EOF 到来，保留当前已成功识别的 Token 并发 EOF，缺失结构由 B 判断。非空结构行的词法格式不合法时立即抛 LexerError。使用 ASCII 字符判断，避免带符号 char 调用 isdigit 的未定义行为。

示例：`0\n00:00:01,000 --> 00:00:25,000\n123: -->\n` 产生：

```text
Index("0") Newline
Time("00:00:01,000") Arrow("-->") Time("00:00:25,000") Newline
TextLine("123: -->") Newline EndOfFile
```

验收：T01–T06、T07（只确认 65 秒可作为 Time Token）、T08。测试 Token 顺序、值、位置、BOM、换行、非法结构行、EOF 唯一性。测试不依赖 B/C/D。交付词法文法、状态图和实际 Token 输出。

## 8. 成员 B：语法分析器

**目标**：只根据 TokenType 和 Token.value 组织语法节点，不再次扫描原始文件。建议递归下降，方法可私有实现为 parseDocument、parseCue、parseTimeLine、parseTextLines、expect、peek。

```text
Document ::= BLANK_LINE* [ Cue (BLANK_LINE+ Cue)* BLANK_LINE* ] EOF
Cue      ::= INDEX NEWLINE TimeLine TextLines
TimeLine ::= TIME ARROW TIME NEWLINE
TextLines::= (TEXT_LINE NEWLINE)+
```

实现时先跳过 BLANK_LINE，若当前 EOF 则结束；否则解析一个 Cue。随后若非 EOF，必须至少消费一个 BLANK_LINE，再继续。正文各行仅用一个 `\n` 拼接，最后不附加换行；禁止 trim。将三个关键 Token 的位置复制到 SubtitleNode。不得将 sid 或时间转换为整数，不检查时间范围或标签。必须验证恰好一个 EOF 且其后无 Token；空 Token 输入、缺 EOF、缺正文、缺分隔符等均抛 ParseError，禁止越界访问。非法 Token 流可使用当前位置或未知位置报错。

验收：手工构造 Token vector（不调用 A），测试空文档、多块、多行、位置传递、缺 TIME/ARROW/Newline/正文/EOF、EOF 后存在额外 Token、缺少分隔符。输出 SubtitleNode 字段和语法分析推导。对缺分隔符的测试使用直接构造的结构 Token，不把原始正文歧义当作必然可检测错误。

## 9. 成员 C：语义分析和数据模型

**目标**：将语法节点转换成 `std::vector<Subt>`，提供全项目唯一时间转换逻辑。

语义规则：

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

解析数字须检查整个输入被消费、无符号字符、无溢出，推荐 `std::from_chars` 或逐位带溢出判断；禁止 `atoi` 静默吞错。保持输入顺序，不排序，不改正文。重复编号报告第二次出现的位置；时间错误报告相应时间 Token 的位置。即使 C 单独接收手工构造 AST，也应检查编号和时间的完整词法形状及正文非空、正文中不存在长度为零的内部行（不允许首/尾 LF）；非规范换行 CR 属于非法 AST 输入。所有输入全部验证后才返回结果。

时间转换公式：`totalMs = (((int64_t(hour) * 60 + minute) * 60 + second) * 1000 + msecond)`。`timeToMs` 对 Time 字段范围检查失败抛 SemanticError；`msToTime` 对负数或小时超 INT_MAX 抛 SemanticError，按除法、取模得到各字段。两者使用 int64_t，避免 int 中间溢出。最大毫秒值由 `Time{INT_MAX,59,59,999}` 对应计算得出（目标平台须支持常见 32 位 int；其范围可用 numeric_limits<int> 获取）。建议测试互逆、最大值、负值、分秒进位。

验收：手工构造 AST，不依赖 A/B。测试 sid=0、重复/溢出编号、65 秒、60 分、起止相等或倒序、超大小时、多行内容、时间转换往返。验收 D 依赖的转换接口后再合并。

## 10. 成员 D：读取、时间编辑、输出

**目标**：实现输入读取、字幕整体平移、SRT 序列化和输出。不得重新实现词法/语法分析或私自定义 Time。

`readSRT(path)`：以二进制方式读取全部字节，检查打开及读取失败，抛 IOError；不处理 BOM 或换行，不自动转码，由 A 统一完成。

`shiftSubtitles(items, deltaMs)`：输入为 C 产生的有效 Subt，返回新 vector，不修改输入；所有 begin/end 同时增加有符号毫秒值。先检查所有字幕是否可平移，再返回结果；任何一个超界时抛 EditError，不能截断、删除或只更新部分字幕。对每个时间 t，安全判断 `deltaMs < -t` 或 `deltaMs > maxMs - t`；仅在通过后计算 `t + deltaMs`，从而覆盖 INT64_MIN/MAX。由 C 提供的转换函数完成进借位；若传入无效模型导致 SemanticError，转为带编号的 EditError。空 vector 返回空 vector。保持编号、顺序、正文和每条字幕时长不变。

`serializeSRT(items)`：接受有效模型（C 或 D 输出），编号十进制，时间小时至少两位、分钟/秒两位、毫秒三位，固定箭头 ` --> `，正文原样输出，块间恰好一个空行；非空文件最后以一个 LF 结尾，空 vector 输出空字符串。使用 ASCII 十进制、固定宽度及经典 locale，不随本机语言设置改变数字格式。非法模型不是本函数正常输入；可额外防御性检查并抛 SemanticError，但不得静默修复。

`writeSRT(items,path)`：先完成内存序列化，再以二进制方式写入目标文件，检查打开、写入、flush/close 失败并抛 IOError。父目录不存在时抛错；CLI 可明确提示用户创建目录。允许覆盖指定的已有输出文件，不允许 CLI 覆盖原始输入（E 负责路径检查）。普通写入失败可能留下部分输出；原子替换为可选增强，不在本版必做范围。

验收：手工构造合法 Subt，使用 C 的公共转换；开发初期可在 C 未合并时使用独立测试替身（不得提交同名替身到正式 srt_core）。测试 +2000、-1000、0、跨分钟/小时、负数、上限和极端 delta、空 vector、输入不变、多行保留、文件错误。单测不要求调用 A/B；完整 parse→serialize→parse 往返由 E 负责。

## 11. 成员 E：扩展、CLI、集成

### 11.1 必做主程序

命令行合同（实现后）：

```sh
srt_interpreter --input data/subtitle.srt --output output/result.srt --shift-ms 2000
srt_interpreter --input data/subtitle.srt --output output/result.srt --shift-ms -1000
srt_interpreter --help
```

注意：原始文件含 sid=21 的已知语义异常，上述平移命令应报错且不生成或覆盖输出。成功平移测试使用独立合法临时字幕。

`--input`、`--output` 必填；`--shift-ms` 可省略（默认 0），有符号十进制 int64_t、完整消费且检查溢出；`--help` 独立执行返回 0；未知、重复、缺值参数报错。成功返回 0；参数错误返回 2；业务/文件错误返回 1。成功输出处理字幕数量、平移量和目标路径；错误输出类型、原因和可用行列到 stderr。可增加 `--show-tokens`、`--show-ast`、`--show-models` 作为演示增强，不影响默认输出。

处理次序：参数验证 → 检查输入输出不是同一文件 → read → tokenize → parse → analyze → 可选样式检查 → shift → write。用 std::filesystem 的规范路径（weakly_canonical 或等效处理）比较输入输出，目标已存在时再用 equivalent 检查硬链接/符号链接等同文件情况；路径检查失败时拒绝写入，不做不安全猜测。任何分析或平移失败时不得调用 writer。main 捕获 SRTError 后格式化位置；也捕获 std::exception 作为最终防线。不能用 catch-all 后仍返回成功。核心链路不依赖标签扩展。

### 11.2 选做样式分析器

教师要求：`<font=3, color=red>subtitle</fc>` 表示 3 号字红色；省略字号默认 5、省略颜色默认 black；标签中空格与换行无效，而正文中的空格与换行有效，关闭标签甚至可以跨行拆写。

项目约定（教师未规定部分）：标签大小写敏感，不嵌套；属性任意顺序、逗号分隔，不能重复，允许两属性均省略（`<>`），字号为 1..INT_MAX，颜色为 ASCII 英文字母开头、后续字母/数字/连字符构成的名称，不限制颜色表。只识别本扩展的标签候选（去除标签空白后以 `<font`、`<color`、`<>` 或 `</fc` 开头），其他尖括号文字保留；候选但格式错误时抛 StyleError。普通模式无条件保留全部文字，不解析标签。

```text
StyledContent ::= ( PlainText | StyledSpan )*
StyledSpan    ::= OpenTag StyledText CloseTag
OpenTag       ::= '<' [ Attr (',' Attr)? ] '>'
Attr          ::= 'font=' PositiveInteger | 'color=' ColorName
CloseTag      ::= '</fc>'
```

实现：只在候选标签范围内去除 ASCII 空格、Tab、CR、LF（包括拆开的 `</f\nc>`）；正文不去空白、不 trim。遇到已开启样式后的新开启标签或未闭合标签报错；孤立关闭标签报错；属性未知/重复报错。输出 TextSegment 序列，裸文本默认 Style{5,"black"}；相邻同样式片段可合并也可保留，但拼接后的文本与样式逐字对应必须一致，空片段可省略。不得改写 Subt.content 或影响 SRTWriter。`--check-styles` 可作为选做 CLI 开关，对各字幕调用 parseStyles，错误需带 sid；核心模式不受 StyleError 影响。

测试示例：`<font=3,\n color=red>sub\ntitle</f\nc>` → 一个 red/3 的片段，content 为 `sub\ntitle`；`< color=red>subtitle</fc>` → red/5；裸文本 → black/5；`<font=3>Hi</fc>` → black/3。关闭标签缺失、重复属性、非法字号、嵌套应报错。标签位置若能确定可按 content 内行列报告，不能误当文件绝对位置。

### 11.3 集成责任

维护 CMake、契约测试、README；使用独立合法临时字幕验证成功链路，并对教师原始文件完成 1309 块词法、语法解析及 sid=21 语义异常定位；负责协调 PR 与文档汇总。端到端测试直接调用各模块；CLI 另做实际命令测试并记录退出码、错误输出和目标文件。不得以接口通过或构建成功替代业务验收。

## 12. 统一测试矩阵

| ID | 输入/场景 | 预期 | 负责人 |
|---|---|---|---|
| T01 | 单块，sid=0 | 正常解析 | A/B/C |
| T02 | 多行、数字、冒号、箭头、Unicode | 正文逐字保留 | A/B/C |
| T03 | 前后空行、连续空行、多块 | 正常分块 | A/B |
| T04 | BOM、LF/CRLF/CR、末尾无换行 | 等价解析 | A/B |
| T05 | 仅空格正文行 | 保留空格 | A/B |
| T06 | 时间位数错误、非法编号/箭头 | LexerError，位置正确 | A |
| T07 | 秒为 65 或分钟为 60 | Lexer 成功，SemanticError | A/C |
| T08 | EOF 截断、缺正文、错误 Token 序列 | ParseError | B |
| T09 | 负/溢出编号（手工 AST）、重复编号 | SemanticError | C |
| T10 | begin >= end | SemanticError | C |
| T11 | 时间转换 0、最大值、互逆 | 正确或按契约报错 | C |
| T12 | 整体延迟 2000ms | 所有起止时间 +2000 | D |
| T13 | 59.500s +1000ms、跨小时 | 正确进位 | D |
| T14 | -1000ms、0ms | 正确借位/不变 | D |
| T15 | 负时间、超上限、INT64_MIN/MAX | EditError，无输入修改 | D |
| T16 | 序列化、多行、空 vector | 规范文本，正文保留 | D |
| T17 | 文件不存在、目标目录不存在 | IOError | D |
| T18 | 原始→平移→输出→重新解析 | 字段一致、时长不变 | E |
| T19 | CLI 参数非法、输入输出同路径/同文件 | 非零退出，不覆盖原文件 | E |
| T20 | CLI 分析/平移失败，已有输出哨兵内容 | 不调用 writer，输出不变 | E |
| T21 | 空文档 | 空 Token 文档/空对象/空输出 | A/B/C/D/E |
| T22 | 选做字体颜色、默认值、跨行标签 | 正确样式、保留正文换行 | E |
| T23 | 选做非法标签 | StyleError，核心模式仍保留原文 | E |
| T24 | 教师原始 `data/subtitle.srt` | 全部 1309 块通过词法、语法分析；语义分析报告 sid=21 时间倒置 | E+全员 |
| T25 | 独立合法临时字幕，+2000ms | 完整平移及回读，编号、正文、顺序、时长不变 | C/D/E |

测试用例应独立、可复现，不写入 data 原始文件；使用独立临时目录并清理。每个测试程序使用显式检查（失败返回非零），避免 Release 下 assert 被 NDEBUG 移除。预期异常必须验证具体类型。开发阶段未实现测试返回 77，CTest 标为 Skipped；最终所有必做测试必须实际执行且通过，不能保留占位。选做未完成应说明，不能报告已完成。`test_contract` 仅验证接口类型与基础字段，不是业务测试。

## 13. Git 与代码规范

| 成员 | 分支 |
|---|---|
| A | feat/lexer |
| B | feat/parser |
| C | feat/semantic |
| D | feat/editor |
| E | feat/integration |

E 先提交骨架至 main，全员从该提交建立分支。例（A）：

```sh
git clone <repository-url>
cd SRT-Interpreter
git switch -c feat/lexer
# 修改自己的文件并执行测试
git add include/Token.h include/Lexer.h src/Lexer.cpp tests/test_lexer.cpp docs/lexer_design.md
git commit -m "feat(lexer): implement stateful tokenizer"
git push -u origin feat/lexer
```

通过 PR 审核再合并 main，禁止直接推送未经验证的业务代码。合并前同步 main、处理冲突、运行构建与相关测试。优先合并 A/B/C 独立模块，再 D，再 E；各模块可用手工构造输入并行开发。开发阶段允许其他未完成模块的测试显式跳过，但当前负责人测试必须实际通过；最终不允许核心测试跳过。

代码命名：类型 PascalCase，函数/变量 lowerCamelCase，枚举项 PascalCase，命名空间 srt；缩进 4 空格，文件 UTF-8，避免宏、裸 owning pointer、非标准 bits/stdc++.h、平台专用 system("pause")。使用 RAII 管理资源，关键文法、边界判断写注释。不得改变文件命名大小写。业务代码不写调试输出；测试/CLI 负责展示。新依赖、接口和语义变更先由群内确认，更新本规范版本及相应测试。

## 14. 阶段验收与报告

建议进度（可按教师截止日调整）：第1天冻结头文件和仓库；第2–3天并行开发；第4天独立测试与 PR；第5天核心链路集成；第6天异常/选做测试；第7天报告和演示。未指定实际截止日期，不将七天当作教师要求。

最终报告建议结构：项目目标与人员分工；词法文法及分析器（A）；语法文法及分析器（B）；语义规则与数据结构（C）；平移与文件读写（D）；系统集成、选做、整体测试（E）；关键程序代码与运行结果（全员）；已知限制与总结。教师要求程序代码，若正文仅放关键代码，应附完整源代码作为报告附录，不能仅用仓库链接替代。报告 PDF 以组号命名，组号尚未提供。

最终验收：干净克隆可以构建；所有必做 CTest 无失败或跳过；教师原始文件全部 1309 块通过词法、语法分析并准确报告 sid=21 语义异常；独立合法临时字幕平移 +2000ms、输出再解析；正文及编号、顺序、时长不变；非法输入报错且不覆盖原文件；五人代码与报告均提交。演示需有真实 Token、AST、Subt、修改前后字幕及回读结果，不能用模拟截图替代。

## 15. 当前骨架状态与待确认项

本次交付的是可构建的接口基线，而非完成版字幕解释器。业务函数均为明确抛出 logic_error 的 TODO，main 暂返回 1；模块测试占位返回 77。由各成员实现后替换占位。教师原始数据已位于 `data/subtitle.srt`；原文件不得修改。组号、截止日期待小组确认。默认采用本规范中的输入边界、编号唯一性、拒绝负时间、CLI 输出不覆盖原始输入、标准库和样式扩展策略，这些是项目统一决策而非教师逐条强制规定。
