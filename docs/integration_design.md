# E · integration 模块设计报告草稿

负责模块：字体颜色扩展、主程序及系统集成
核心文件：`src/StyleParser.cpp`、`src/main.cpp`、`CMakeLists.txt`、`tests/test_contract.cpp`、`tests/test_style.cpp`、`tests/test_integration.cpp`、`README.md`、`include/SourceLocation.h`、`include/Errors.h`
分支：`feat/integration`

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

### 5.2 已执行测试

| 测试 | 结果 | 说明 |
|---|---|---|
2026-12-21 全量验收（本地已与 `origin/main` 同步，0 ahead/0 behind；g++ 10.3 C++17，`-Wall -Wextra -Wpedantic`，9 个目标全部编译成功无警告）：

| 测试 | 结果 | 说明 |
|---|---|---|
| `test_contract` | 退出 0 | 冻结接口的函数签名、`Style` 默认值、`Subt` 默认值、`LexerError` 位置均一致 |
| `test_lexer` | 退出 0 | 成员 A 的实现：13 组测试、373 项显式检查全部通过 |
| `test_parser` | 退出 0 | 成员 B 的实现：22/22 测试组通过，含 10000 cue 大文档 |
| `test_style` | 退出 0，`all checks passed` | T22/T23：14 组合法标签与空内容、21 组非法标签，全部验证具体异常类型 |
| `test_semantic` | 退出 77（SKIP） | 成员 C 的测试仍为占位 |
| `test_editor` | 退出 77（SKIP） | 成员 D 的测试仍为占位（实现已合入） |
| `test_writer` | 退出 77（SKIP） | 成员 D 的测试仍为占位（实现已合入） |
| `test_integration` | 退出 77（SKIP） | 当前阻塞为成员 C 的 `Semantic: not implemented`；属开发阶段显式跳过，非占位测试 |

结论：E 的代码与已合入的 A/B/D 组合无回归；最终验收的唯一阻塞是成员 C（语义实现 + 测试），另有成员 D 的两个测试待补。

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
| `--input data/subtitle.srt --output output/result.srt --shift-ms 2000` | 1 | 12-17 骨架阶段为 `Error: SRTReader: not implemented`；12-21 A/B/D/E 合入后为 `Error: Semantic: not implemented`，`output/result.srt` 始终未生成 |
| 同一命令 `--shift-ms -1000` | 1 | 同上，负数平移同样在语义分析环节失败，未生成输出 |
| `--show-tokens --show-ast --show-models` | 1 | 演示开关不影响默认输出与错误行为，当前停在 `analyze`（`--show-tokens` 可正常输出 Token） |
| `--check-styles` | 1 | 选做开关同样不改变核心链路，当前停在 `analyze` |
| 上述失败命令指向已有 `output/sentinel.srt` | 1 | 哨兵内容 `SENTINEL` 保持不变，writer 未被调用 |

全部命令执行后 `output/` 仍只有 `.gitkeep`，未产生任何输出文件或覆盖原始输入。

注：教师原始文件含 `sid=21` 时间倒置，按规范上述平移命令最终应报 `SemanticError` 且不生成/覆盖输出；当前实测因成员 C 的语义分析尚未实现，停止在 `analyze` 环节（`Error: Semantic: not implemented`）。但参数错误、同路径/硬链接保护、失败不覆盖输出等 CLI 合同行为已全链路验证通过。

## 6. 已知限制与待办

1. 截至 2026-12-21，A（PR #3）、B（PR #2）、D（实现经直接提交）、E（PR #1）已进入 `main`，组号 16 已随 README 合入。**剩余缺口：成员 C 的 `Models.cpp`/`Semantic.cpp` 仍是 stub、`semantic_design.md` 为空模板、`test_semantic.cpp` 占位；成员 D 的 `test_editor.cpp`/`test_writer.cpp` 仍是占位。** 因此 `test_integration` 返回 77，CLI 平移报 `Semantic: not implemented`。`test_integration` 已包含 T18/T24/T25 的真实断言：独立合法临时字幕 +2000ms 平移与回读（编号、正文、顺序、时长逐项比对）、教师原始文件 1309 块词法/语法解析与 `sid=21` 语义异常定位。依赖补齐后同一段断言会自动真实执行，无需改写。
2. T19/T20 的 CLI 命令测试已按上表实做并记录；待全链路可用后，应补充 `--show-tokens`/`--show-ast`/`--show-models` 的真实 Token、AST、Subt 输出与修改前后字幕、回读结果，作为报告「运行结果」部分的证据，不能用模拟截图替代。
3. `--check-styles` 需在 `analyze` 之后才被调用，当前无法端到端演示；`parseStyles` 的行为已由 `test_style` 独立覆盖。
4. 样式扩展按约定不做嵌套、大小写不敏感匹配与颜色表校验；`<>` 允许两属性均省略；非候选尖括号文字一律保留。
5. 最终报告按 `README.md` 第 14 节建议结构汇总五人内容，**组号已确认为 16，报告文件名为 `16.pdf`**；教师要求程序代码，正文若只放关键代码，须附完整源码附录，不能仅以仓库链接替代，按教师要求提交至 lixin@stu.edu.cn。

### 6.1 现阶段边界（E 不得越界）

- `docs/DEVELOPMENT_SPEC.md` 第 2 节明确「E 不替其他成员补写业务逻辑」；不得为了实现链路跑通而临时实现 A–D 的函数。
- 第 10 节禁止把独立测试替身提交到正式 `srt_core`；当前 77 的 SKIP 是依赖检测，绝不可写成「测试通过」。
- 公共头文件由各模块负责人维护，E 统筹批准接口变更；文档与头文件冲突时先暂停合并并由 E 协调同步，不能各自猜测。

### 6.2 需等待的依赖清单

| 成员 | 状态（2026-12-21） | 待补内容 |
|---|---|---|
| A | 已合入（PR #3） | 无 |
| B | 已合入（PR #2） | 无 |
| C | ❌ 未交付 | `src/Models.cpp`、`src/Semantic.cpp`、`tests/test_semantic.cpp`、`docs/semantic_design.md` |
| D | 实现已进 main（直接提交） | `tests/test_editor.cpp`、`tests/test_writer.cpp`；`docs/editor_design.md` 仍为模板开头 |
| E | 已合入（PR #1） | 无 |

按规范第 13 节 E 应最后合入，PR #1 已于 2026-12-21 08:26 UTC 完成合并（早于 C，属实际情况与建议顺序的偏差，不影响接口一致性）。已确认：组号 16（报告命名 `16.pdf`）；教师截止日不作硬性约束。仍待小组确认：接口冻结版本。

### 6.3 依赖解除后的验收命令

```sh
git fetch origin && git switch main && git merge --ff-only origin/main
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

预期所有必做 CTest 无失败、无跳过；随后执行 11.1 的两条平移命令（原始文件期望 `SemanticError` 且不覆盖输出）、独立合法临时字幕 `+2000ms` 回读，以及 `--show-tokens`/`--show-ast`/`--show-models` 的真实证据采集，并把退出码、错误输出和目标文件状态补入本报告 5.3 节。

### 6.4 风险点

1. 教师原始 `data/subtitle.srt` 的 `sid=21` 时间行为 `00:56:55,400 --> 00:01:21,400`，任何平移命令都必须报错且不得静默修改原文件；测试不得写入 `data/`。
2. 不得以「接口通过」或「构建成功」替代业务验收；不得提交 `build/` 目录、本地绝对路径或 IDE 用户配置；`output/` 下生成文件不纳入 Git。

## 7. 报告汇总建议

按「项目目标与人员分工 → 词法文法及分析器(A) → 语法文法及分析器(B) → 语义规则与数据结构(C) → 平移与文件读写(D) → 系统集成、选做、整体测试(E) → 关键程序代码与运行结果(全员) → 已知限制与总结」组织；E 负责把各成员 `docs/*_design.md` 与实际运行证据合并，并统一 `data/subtitle.srt` 1309 块、`sid=21` 异常的验收结论。
