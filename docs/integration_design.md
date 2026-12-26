# E · integration 模块设计报告草稿

负责模块：字体颜色扩展、主程序及系统集成
核心文件：`src/StyleParser.cpp`、`src/main.cpp`、`CMakeLists.txt`、`tests/test_contract.cpp`、`tests/test_style.cpp`、`tests/test_integration.cpp`、`README.md`、`include/SourceLocation.h`、`include/Errors.h`
分支：`feat/integration`（PR #1 已合并）、`docs/integration-status`（PR #4 已合并）；最终验收基线 `origin/main` = `aed314d`

## 1. 设计目标

1. 按教师任务与 `README.md` v1.0 规范，实现命令行入口，把 A/B/C/D 四个模块组合成完整处理链路。
2. 实现选做的字体/颜色标签分析器（`parseStyles`），仅作只读预览与验证，不改写 `Subt.content`、不影响 `SRTWriter`。
3. 维护冻结接口、CMake 与契约测试，负责端到端验收与报告汇总。

## 2. 总架构与调用关系

```
main (E)
  ├─ 参数验证 → 输入输出同文件检查
  ├─ readSRT(path) (D) → std::string
  ├─ tokenize(source) (A) → vector<Token>
  ├─ parse(tokens) (B) → vector<SubtitleNode>
  ├─ analyze(nodes) (C) → vector<Subt>
  ├─ parseStyles(content) (E，仅 --check-styles 时调用)
  ├─ shiftSubtitles(items, deltaMs) (D)
  │    └─ timeToMs / msToTime (C)
  └─ writeSRT(items, path) (D)
       └─ serializeSRT(items) (D)
```

依赖方向单向：`Lexer→Token`、`Parser→Token,AST`、`Semantic→AST,Models`、`Editor/Writer→Models`，`StyleParser` 独立，`main` 只做组合。`main` 不重新分析文件，业务模块不调用 `main`。所有业务输入均为 const 引用，返回值由调用方拥有。

## 3. 主程序（CLI）实现

### 3.1 命令行合同

```sh
srt_interpreter --input data/subtitle.srt --output output/result.srt --shift-ms 2000
srt_interpreter --input data/subtitle.srt --output output/result.srt --shift-ms -1000
srt_interpreter --help
```

- `--input`、`--output` 必填；`--shift-ms` 默认 0，为有符号十进制 `int64_t`。解析先做字符集检查（可选 `-` 前缀 + 全数字），再用 `std::from_chars` 要求完整消费并检测溢出，禁止空白、前导 `+` 与十六进制。
- `--help` 独立执行返回 0；未知参数、重复参数、缺值参数返回 2，并向 stderr 输出原因与用法。
- 演示增强开关：`--show-tokens`、`--show-ast`、`--show-models`；选做开关 `--check-styles`。均不影响默认输出。
- 退出码：0 成功；2 参数错误；1 业务/文件错误。成功 stdout 输出处理字幕数量、平移量和目标路径；错误 stderr 输出错误类型、原因和可用行列。

### 3.2 处理次序与安全性

固定次序：参数验证 → 检查输入输出不是同一文件 → read → tokenize → parse → analyze → 可选样式检查 → shift → write。

- 同文件检查：`weakly_canonical` 得到规范路径比较；路径解析失败一律拒绝写入，不做不安全猜测。目标已存在时再用 `std::filesystem::equivalent` 覆盖硬链接/符号链接等同文件情况。
- `writeSRT` 位于所有分析、样式检查和平移之后；任一环节抛异常即跳出，绝不调用 writer，因此失败时已有输出文件保持不变。
- 错误格式化：`main` 捕获 `SRTError`，用 `dynamic_cast` 判定具体类型（`LexerError`/`ParseError`/`SemanticError`/`EditError`/`IOError`/`StyleError`），仅在 `location` 有效时附加行列；另捕获 `std::exception` 作为最终防线，不允许吞掉异常后返回成功。
- `--check-styles` 对每条字幕调用 `parseStyles`，捕获 `StyleError` 后输出 `sid` 并把位置明确标注为「字幕正文内行列」，不误当文件绝对位置；核心模式不调用标签解析。

## 4. 选做扩展：字体颜色标签分析器

### 4.1 文法

```text
StyledContent ::= ( PlainText | StyledSpan )*
StyledSpan    ::= OpenTag StyledText CloseTag
OpenTag       ::= '<' [ Attr (',' Attr)? ] '>'
Attr          ::= 'font=' PositiveInteger | 'color=' ColorName
CloseTag      ::= '</fc>'
PositiveInteger ::= 1..INT_MAX 的十进制正整数
ColorName     ::= ASCII 字母开头，后续字母/数字/连字符
```

教师要求：`<font=3, color=red>subtitle</fc>` 为 3 号字红色；省略字号默认 5、省略颜色默认 `black`；标签中的空格与换行无效，正文中的空格与换行有效；关闭标签可跨行拆写。

项目约定：标签大小写敏感、不嵌套；属性任意顺序、逗号分隔、不可重复；允许两属性均省略（`<>`）；不限制颜色表；只识别去除标签空白后以 `<font`、`<color`、`<>` 或 `</fc` 开头的候选标签，`<i>`、`</ i>`、`</ I>` 等普通尖括号文字原样保留；候选但格式错误抛 `StyleError`。

### 4.2 算法与数据结构

`parseStyles` 采用单遍状态扫描（`src/StyleParser.cpp`）：

1. 以字节扫描 `content`，非 `<` 字节直接累积到当前文本缓冲。
2. 遇 `<` 时向前扫到第一个 `>`，得到候选范围；对该范围去除 ASCII 空格、Tab、CR、LF 得到 `tag`。非候选时只把 `<` 作为普通文本保留一个字节继续，从而保证正文空白与换行逐字不变、不做 trim。
3. 候选开启标签：若已处于样式跨度内则报「不允许嵌套」；否则解析属性列表，冲刷缓冲，切换当前样式。
4. 候选关闭标签：必须是 `</fc>`；孤立关闭标签报错；冲刷缓冲并恢复默认样式。
5. 扫描结束若仍在样式跨度内，报「缺少关闭标签」。

输出 `vector<TextSegment>`，每段含 `content` 与 `Style{fontSize, color}`；相邻同样式片段合并，空片段省略，拼接后的文本与样式逐字对应一致。字号用 `std::from_chars<int>` 校验 `1..INT_MAX`，颜色名用 ASCII 字节判断，避免带符号 `char` 调用 cctype 的未定义行为。错误通过 `StyleError` 抛出，`location` 为字幕正文内行列（按 UTF-8 字节计数，从 1 开始）。所有字符判断均为 ASCII 判断，正文按字节保留。

## 5. 测试与实际运行结果

### 5.1 构建方式

本机使用 TDM-GCC 64 (g++ 10.3.0)，C++17，`-Wall -Wextra -Wpedantic`，无警告：

```sh
g++ -std=c++17 -Wall -Wextra -Wpedantic -Iinclude src/*.cpp -o srt_interpreter.exe
```

等价的 CMake 流程见 `README.md` 第 4 节（`cmake -S . -B build`、`cmake --build build`、`ctest --test-dir build --output-on-failure`）；`CMakeLists.txt` 已包含 `srt_core` 与 8 个测试目标及 `SKIP_RETURN_CODE 77`，E 侧无需改动冻结基线文件。

代码规范自查（本次复核）：E 的 4 个代码/测试文件与本文档均为 UTF-8 无 BOM、无 Tab、4 空格缩进；不含宏定义、`bits/stdc++.h`、`system("pause")`、`using namespace std`、`assert` 与 TODO 占位；头文件未被修改，冻结接口保持 `test_contract` 通过。

### 5.2 最终全量验收（2026-12-26）

验收对象：`origin/main` 的 `aed314d`（PR #1/#2/#3/#4/#6/#7 全部合并，7 个 PR 全部收口）。本机 g++ 10.3.0，C++17，`-Wall -Wextra -Wpedantic`，9 个目标全部编译成功、无警告；8 个测试**全部退出 0，无失败、无跳过（SKIP）**，满足 `README.md` 第 14 节最终验收条件。

| 测试 | 退出码 | 实测结果 |
|---|---|---|
| `test_contract` | 0 | 冻结接口的函数签名、`Style` 默认值、`Subt` 默认值、`LexerError` 位置均一致 |
| `test_lexer` | 0 | 成员 A：13 passed / 0 failed，373 explicit checks |
| `test_parser` | 0 | 成员 B：22/22 test groups passed，含 10000 cue 大文档 |
| `test_semantic` | 0 | 成员 C：`All semantic tests passed.` |
| `test_editor` | 0 | 成员 D：11/11 editor test groups passed |
| `test_writer` | 0 | 成员 D：10/10 writer/reader test groups passed |
| `test_style` | 0 | E：`test_style: all checks passed`（T22/T23） |
| `test_integration` | 0 | E：`test_integration: all checks passed`；T24 准确输出 `SemanticError: Subtitle begin time must be earlier than end time (begin=00:56:55,400, end=00:01:21,400)` |

`test_style` 覆盖示例：`<font=3,\n color=red>sub\ntitle</f\nc>` → 单片段 `red/3`，正文 `sub\ntitle`；`< color=red>subtitle</fc>` → `red/5`；裸文本 → `black/5`；`<font=3>Hi</fc>` → `black/3`；`<>text</fc>` → `black/5`；属性任意顺序、颜色名含连字符、字号 `INT_MAX`、标签内空白无效而正文空白换行有效、`<i>` 等普通正文保留。非法用例包括孤立关闭标签、缺关闭标签、嵌套、重复属性、字号 0/负/非数字/溢出、未知属性、非法颜色名、逗号结尾、未闭合候选标签、大小写不匹配。

### 5.3 CLI 实际命令与退出码记录

| 命令 | 退出码 | 输出要点 |
|---|---|---|
| `--help` | 0 | 打印用法与退出码说明 |
| `--input data/subtitle.srt`（缺 `--output`） | 2 | `ArgumentError: missing required argument --output` |
| `--help --input ...`（`--help` 未独立使用） | 2 | `ArgumentError: --help must be used alone` |
| `--input`（缺值） | 2 | `ArgumentError: missing value for --input` |
| `--shift-ms` 后无值 | 2 | `ArgumentError: missing value for --shift-ms` |
| 重复 `--input` | 2 | `ArgumentError: duplicate argument --input` |
| 重复 `--shift-ms` | 2 | `ArgumentError: duplicate argument --shift-ms` |
| `--shift-ms abc` | 2 | `ArgumentError: invalid --shift-ms value: abc` |
| `--shift-ms 99999999999999999999` | 2 | 溢出被 `from_chars` 拒绝 |
| `--unknown` | 2 | `ArgumentError: unknown argument --unknown` |
| `--input data/subtitle.srt --output data/subtitle.srt` | 2 | `input and output refer to the same path`，原文件未被覆盖 |
| 输入/输出为同一硬链接 | 2 | `input and output refer to the same file`（`equivalent` 生效） |
| `--input data/subtitle.srt --output output/result.srt --shift-ms 2000` | 1 | `SemanticError: Subtitle begin time must be earlier than end time (begin=00:56:55,400, end=00:01:21,400) (line 102, column 1)`，输出文件未生成 |
| 同一命令 `--shift-ms -1000` | 1 | 同上，在 `analyze` 环节拒绝，输出文件未生成 |
| `--show-tokens`（原始文件） | 1 | 真实输出 `[tokens] count=12648`（`Index(0) @1:1`、`Time(00:00:01,000) @2:1` 等），随后在 `analyze` 报 `sid=21` 语义异常 |
| `--show-ast`（原始文件） | 1 | 真实输出 `[ast] cues=1309`（`sid=0 [00:00:01,000 --> 00:00:25,000] content="English subtitle by : Eduun" @1:1` 等），随后报 `sid=21` 语义异常 |
| `--show-models`（原始文件） | 1 | 演示开关不影响错误行为，直接报 `sid=21` 语义异常 |
| 上述失败命令指向已有 `output/sentinel.srt` | 1 | 哨兵内容 `SENTINEL` 保持不变，writer 未被调用 |

参数错误、同路径/硬链接保护、失败不覆盖输出等 CLI 合同行为已全链路验证。

### 5.4 成功链路与演示证据（T18/T25）

独立合法临时字幕（3 块，含多行正文、`<i>` 普通尖括号文字、尾随空格、跨小时边界）：

```sh
srt_interpreter --input valid.srt --output valid_shifted.srt --shift-ms 2000 --show-tokens --show-ast --show-models --check-styles
```

- 退出码 0；`[tokens] count=29`、`[ast] cues=3`、`[models] subtitles=3`，stdout 输出 `Processed 3 subtitles, shift 2000 ms`。
- 平移前后：块 0 `00:00:01,000 --> 00:00:02,000` → `00:00:03,000 --> 00:00:04,000`；块 1 `00:00:03,500 --> 00:00:04,000` → `00:00:05,500 --> 00:00:06,000`；块 2 `00:00:59,500 --> 00:01:00,500` → `00:01:01,500 --> 00:01:02,500`。编号、正文（含多行与尾随空格）、顺序、时长均不变。
- 将 `valid_shifted.srt` 作为输入再平移 `-2000ms`，回读结果与原始 `valid.srt` 逐字节一致（`diff` 无差异）。
- 样式扩展端到端：`<font=3, color=red>Hello</fc> world <i>plain</i>` 经 `--check-styles` 与 `+2000ms` 平移后退出 0、标签正文原样保留；非法样式 `<font=3, color=red>unclosed` 报 `StyleError: subtitle sid=1: 样式标签缺少关闭标签 </fc> (content line 1, column 28)`，退出 1 且已有输出哨兵内容不变。

## 6. 最终状态、复现命令与风险点

### 6.1 全员交付状态（2026-12-26）

| 成员 | 状态 | 交付物与 PR |
|---|---|---|
| A | ✅ 已完成 | `src/Lexer.cpp`、`tests/test_lexer.cpp`、`docs/lexer_design.md`（PR #3 MERGED） |
| B | ✅ 已完成 | `src/Parser.cpp`、`tests/test_parser.cpp`、`docs/parser_design.md`（PR #2 MERGED） |
| C | ✅ 已完成 | `src/Models.cpp`、`src/Semantic.cpp`、`tests/test_semantic.cpp`、`docs/semantic_design.md`（PR #6 MERGED） |
| D | ✅ 已完成 | `src/SRTReader.cpp`、`src/SRTWriter.cpp`、`src/SubtitleEditor.cpp`、`tests/test_editor.cpp`、`tests/test_writer.cpp`、`docs/editor_design.md`（PR #7 MERGED，含读写与平移契约修复） |
| E | ✅ 已完成 | `src/StyleParser.cpp`、`src/main.cpp`、`tests/test_style.cpp`、`tests/test_integration.cpp`、`docs/integration_design.md`（PR #1、#4 MERGED） |

`origin/main` 当前为 `aed314d`，全部 7 个 PR 已收口，8 个测试全部退出 0、无 SKIP，最终业务验收通过。按规范第 13 节 E 应最后合入，实际 PR #1 早于 C 合入（属顺序偏差，未造成接口冲突或回归）。组号已确认为 16，教师截止日不作硬性约束；接口冻结版本确认仍待小组归档。

### 6.2 样式扩展边界

`parseStyles` 按约定不做嵌套、大小写不敏感匹配与颜色表校验；`<>` 允许两属性均省略；非候选尖括号文字一律保留；仅用于 `--check-styles` 只读校验，不改写 `Subt.content` 与 `SRTWriter` 输出。

### 6.3 最终验收复现命令

```sh
git fetch origin && git switch main && git merge --ff-only origin/main
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
srt_interpreter --input data/subtitle.srt --output output/result.srt --shift-ms 2000
```

预期：9 个目标编译无警告；8 个 CTest 全部退出 0；最后一条命令返回 1 并报 `sid=21` 的 `SemanticError`（line 102, column 1），`output/result.srt` 不生成。

### 6.4 风险点

1. 教师原始 `data/subtitle.srt` 的 `sid=21` 时间为 `00:56:55,400 --> 00:01:21,400`，任何平移命令都必须报错且不得静默修改原文件；测试不得写入 `data/`。
2. 不得以「接口通过」或「构建成功」替代业务验收；不得提交 `build/` 目录、本地绝对路径或 IDE 用户配置；`output/` 下生成文件不纳入 Git。
3. 最终报告按 `README.md` 第 14 节汇总五人内容，**文件名为 `16.pdf`**；教师要求程序代码，正文若只放关键代码，须附完整源码附录，不能仅以仓库链接替代，提交至 lixin@stu.edu.cn。

## 7. 报告汇总建议

按「项目目标与人员分工 → 词法文法及分析器(A) → 语法文法及分析器(B) → 语义规则与数据结构(C) → 平移与文件读写(D) → 系统集成、选做、整体测试(E) → 关键程序代码与运行结果(全员) → 已知限制与总结」组织；E 负责把各成员 `docs/*_design.md` 与实际运行证据合并，并统一 `data/subtitle.srt` 1309 块、`sid=21` 异常的验收结论。
