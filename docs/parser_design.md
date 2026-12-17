# B · 语法分析器设计报告

## 1. 设计目标与分工

语法分析器（Parser）接收词法分析器 A 输出的 Token 序列，按照 SRT 字幕的语法文法识别一个完整文档，构建有序的 SubtitleNode 数组，交由语义分析器 C 处理。B 负责 AST 数据结构、递归下降语法分析算法及其独立测试。不重新读取字幕文件，不执行词法扫描、时间值转换、语义合法性检查、字幕平移或样式解释。

## 2. 语法文法与推导

以 TokenType 对应的符号作为终结符，Document 为开始符号。采用 EBNF 表示：

```text
Document  ::= BLANK_LINE* [ Cue (BLANK_LINE+ Cue)* BLANK_LINE* ] EOF
Cue       ::= INDEX NEWLINE TimeLine TextLines
TimeLine  ::= TIME ARROW TIME NEWLINE
TextLines ::= (TEXT_LINE NEWLINE)+
```

* `*` 表示零次或多次，`+` 表示一次或多次，`[...]` 表示可选。
* 每个字幕块具有编号、时间行以及至少一行正文；多个字幕块之间至少包含一个 BLANK_LINE。
* 文档可为空或仅由空行构成，最后必须有唯一 EOF，且 EOF 后不得有其他 Token。
* Lexer 负责将不同物理换行统一为逻辑 NEWLINE，并在末尾没有物理换行时补充该 Token。

例如，单块且仅包含一行正文的文档可作如下推导（选择前后空行及后续 Cue 的重复次数为零）：

```text
Document
=> Cue EOF
=> INDEX NEWLINE TimeLine TextLines EOF
=> INDEX NEWLINE TIME ARROW TIME NEWLINE TextLines EOF
=> INDEX NEWLINE TIME ARROW TIME NEWLINE TEXT_LINE NEWLINE EOF
```

单 Token 前瞻即可选择分支：跳过前置 BLANK_LINE 后，若为 EOF 则为空文档；否则应以 INDEX 开始 Cue。在 TextLines 中，仅 TEXT_LINE 启动下一行正文。Cue 结束后，非 EOF 情况下必须有块间 BLANK_LINE。每个循环均消费 Token，不需回溯。

## 3. 语法节点及公共接口

`include/AST.h` 定义 SubtitleNode，`include/Parser.h` 声明：

```cpp
std::vector<SubtitleNode> parse(const std::vector<Token>& tokens);
```

| 字段 | 内容和来源 |
|---|---|
| sid | INDEX 的原始数字字符串，保留前导零 |
| beginTime | 第一个 TIME 的原始字符串 |
| endTime | 第二个 TIME 的原始字符串 |
| content | TEXT_LINE 原文依次以一个 LF 拼接，末尾无额外 LF |
| indexLocation | INDEX 的行列位置 |
| beginLocation | 第一个 TIME 的行列位置 |
| endLocation | 第二个 TIME 的行列位置 |

原始字符串与位置从 Token 复制，不修改输入 vector。节点数组保持输入顺序，不以编号或时间排序。AST 保存的是语法层结构，语义层负责将编号和时间转成整数、检查重复编号和起止关系等。本实现保留原有冻结头文件，无公共接口变更。

## 4. 递归下降实现

`src/Parser.cpp` 在匿名命名空间中定义私有 Parser 类，持有 Token vector 的 const 引用与从零开始的游标。

| 方法 | 职责 |
|---|---|
| parseDocument | 跳过首尾及连续空行，逐块调用 parseCue，检查分隔符和唯一 EOF |
| parseCue | 消费 INDEX、NEWLINE，依次分析时间行和正文，生成 SubtitleNode |
| parseTimeLine | 消费 TIME、ARROW、TIME、NEWLINE，并复制时间和位置 |
| parseTextLines | 至少消费一对 TEXT_LINE、NEWLINE，随后循环读取正文行并保留全部原文 |
| peek / at | 安全前瞻，不移动游标 |
| expect | 验证当前 Token 类型，成功后游标加一，失败抛 ParseError |
| skipBlankLines | 连续消费 BLANK_LINE |

调用结构：

```text
parse(tokens)
└─ parseDocument()
   ├─ skipBlankLines()
   ├─ parseCue()
   │  ├─ expect(INDEX / NEWLINE)
   │  ├─ parseTimeLine()
   │  └─ parseTextLines()
   └─ expect(EOF)，检查尾部无多余 Token
```

关键代码以实际源文件为准，例如正文分析：

```cpp
std::string parseTextLines() {
    std::string content = expect(TokenType::TextLine).value;
    expect(TokenType::Newline);

    while (at(TokenType::TextLine)) {
        content += '\n';
        content += expect(TokenType::TextLine).value;
        expect(TokenType::Newline);
    }
    return content;
}
```

先无条件匹配一行正文，保证一行是语法最低要求；后续每出现 TEXT_LINE，就追加一个 LF 和原始值。因此空格、数字、冒号、时间字符串、箭头、Unicode 字节和普通标签均不被解释或删除。

## 5. 错误处理和层次边界

当 expect 遇到错误类型时，抛出 ParseError，附带当前 Token 的 SourceLocation，并给出预期和实际类型。若 Token 序列提前耗尽，则安全抛出 ParseError，位置为约定的未知位置 (0, 0)。EOF 后出现 Token（包括第二个 EOF）时，报告该额外 Token 的位置。业务层不打印日志、不退出进程，异常由调用方处理。任何失败均不返回已构建的部分节点。

Parser 信任 Lexer 已验证的各 Token.value 词法形状，不重新扫描文本；即使时间数值越界、重复编号或起止倒置，也仍然按照正确的 TokenType 序列构建 AST，再由 C 报告相应语义异常。真正的块间空行是语法分隔符；若 Lexer 已将疑似编号或时间行识别成正文，Parser 不猜测其实际含义。

每个 Token 最多被常数次前瞻并消费一次，设 Token 数量为 N，需复制的字符串总字节数为 S，时间复杂度为 O(N + S)；游标和固定深度的语法调用占 O(1) 辅助栈空间，AST 及其字符串占 O(N + S) 空间。文档块和多行正文均采用循环处理，避免随字幕数量增大而递归加深。

## 6. 测试及实际运行结果

`tests/test_parser.cpp` 直接构造 Token vector，不调用 Lexer 或 Semantic。检查使用显式条件与异常，Release 下也不会因 NDEBUG 而失效；所有异常测试验证 ParseError 及位置。

| 测试组 | 验证内容 | 结果 |
|---|---|---|
| T01 | 0 号字幕、三个字段位置复制 | PASS |
| T02 | 多行、数字、冒号、箭头、Unicode、标签、前导零 | PASS |
| T03 | 前后空行、连续空行、多个字幕块、顺序 | PASS |
| T04（B 层） | 虚拟最终 NEWLINE 与 EOF 同位置 | PASS |
| T05 | 仅空格和 Tab 的正文 | PASS |
| T08 | 缺 INDEX、TIME、ARROW、各 NEWLINE、正文、分隔符、EOF；截断、EOF 后额外 Token、空行提前出现 | PASS |
| T21 | 空文档、仅空行文档 | PASS |
| 模块边界 | 重复/超大编号、65 秒、时间倒置原样交给 C | PASS |
| 状态与规模 | 失败不影响后续调用、10000 个字幕块及多行正文 | PASS |

2026-12-17 在 Linux GCC 14.2.0（C++17）环境独立编译及运行：

```sh
g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -Iinclude src/Parser.cpp tests/test_parser.cpp -o test_parser
./test_parser
```

实际输出节选（单块 AST 和汇总）：

```text
  AST: sid=0, begin=00:00:01,000, end=00:00:25,000, content=Hello
PASS: single cue and source locations
PASS: multiline text with arbitrary characters
PASS: multiple cues and surrounding blank lines
PASS: 10000 cue document
22/22 parser test groups passed
```

同一套测试在优化 Release（-O2 -DNDEBUG）及 AddressSanitizer/UndefinedBehaviorSanitizer 环境下均通过；当前受限环境不支持 LeakSanitizer 的进程检查，Sanitizer 运行关闭了泄漏检测。另以仓库当前全部业务源文件分别链接 test_contract、test_parser 和 CLI：全部编译链接成功，契约测试退出码为 0，完整链接的 Parser 测试仍为 22/22 组通过。

当前环境未安装 CMake，未直接执行 CTest；仓库已存在相应 target，安装 CMake 后可执行：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug -R "^parser$" --output-on-failure
```

目前 A 的 Lexer 尚未实现，故教师原始字幕的 T24（1309 块）与端到端 T18/T25 留待集成阶段；上述测试结果仅代表 B 模块及目前代码的构建兼容性，不能代替真实文件链路的最终验收。
