# D · 文件读写与字幕时间平移模块设计报告

## 1. 设计目标及职责

本模块负责 SRT 文件二进制读取、字幕整体时间平移、规范化序列化和结果文件写入。输入模型由 C 的语义分析器产生；时间与毫秒互转统一调用 C 的 `timeToMs` 和 `msToTime`，不重复实现 A/B/C 的词法、语法、语义分析。输入 vector、原始节点顺序和正文内容均不修改。

本次在原 D 实现基础上修正异常契约、时间平移边界、文件末尾换行和 locale 问题，同时补齐 T12–T17 对应的独立测试。全部公共头文件及接口保持冻结版本。

## 2. 数据结构与接口

使用 `include/Models.h` 中的现有 `Time`（hour、minute、second、msecond）及 `Subt`（sid、begin、end、content）。

```cpp
std::string readSRT(const std::filesystem::path& path);
std::vector<Subt> shiftSubtitles(const std::vector<Subt>& items, std::int64_t deltaMs);
std::string serializeSRT(const std::vector<Subt>& items);
void writeSRT(const std::vector<Subt>& items, const std::filesystem::path& path);
```

本模块无独立词法和语法文法，仅处理已验证的业务模型与文件字节。

## 3. 文件读取

`readSRT` 使用 `std::ifstream` 二进制打开文件，以 8192 字节缓冲区循环读取实际读到的字节。正常 EOF 不是读取错误；badbit 或非 EOF 的 failbit 则抛出 `IOError`。无法打开、读取目录或流异常均转换为带文件路径的 `IOError`。不进行 BOM 清理、换行转换或字符编码解释，交给 Lexer 统一处理。

时间及额外输出空间复杂度均为 O(S)，S 为文件字节数；工作缓冲区大小固定。

## 4. 时间平移与边界检查

对每条字幕，将起止时间分别转换为非负毫秒值。由 C 的转换函数确定最大合法时间：

```cpp
const std::int64_t maxMs =
    timeToMs(Time{std::numeric_limits<int>::max(), 59, 59, 999});
```

每个时间值 t 与偏移量 deltaMs 必须满足：

```text
-t <= deltaMs <= maxMs - t
```

先比较再加法，避免有符号整数溢出，也避免对 INT64_MIN 取相反数。整个文档分两阶段处理：第一阶段检查所有字幕并暂存平移后的毫秒值，第二阶段复制输入模型并将这些值转换为 Time；任一字幕失败均抛出带 sid 的 EditError，输入不变，也不返回部分结果。无效的 Time 字段由 SemanticError 转换为 EditError；非法起止顺序也被明确拒绝。

两个端点增加相同偏移量，因此每条字幕的持续时长不变：

```text
(endMs + deltaMs) - (beginMs + deltaMs) = endMs - beginMs
```

允许正向、负向、零偏移，支持进位和借位；允许恰好到达 0 或最大合法值。空 vector 直接返回空 vector，不依赖转换函数。设字幕数为 N、正文总字节数为 S，时间复杂度为 O(N + S)，除结果副本外还需 O(N) 暂存空间。

## 5. 规范序列化及文件输出

`serializeSRT` 使用唯一的 `std::ostringstream` 并设置 `std::locale::classic()`，使编号和所有时间数字均独立于系统 locale。每个时间字段采用规范宽度：小时至少两位、分秒各两位、毫秒三位；起止时间间固定输出 ASCII 箭头 ` --> `。字幕内容原样输出，不 trim、不解释标签。字幕块之间恰好一个空行，非空文件最终只有一个 LF；空 vector 返回空字符串，输出 UTF-8 字节无额外 BOM。

`writeSRT` 先在内存中完成序列化，随后以二进制截断方式打开指定文件，按顺序检查写入、flush 与 close。任何流级 I/O 失败均抛出包含目标路径的 IOError。允许覆盖目标文件，不自动创建父目录。CLI 层负责拒绝原始输入与输出指向同一文件；文件写入失败可能留下部分输出，原子替换属于可选增强。

## 6. 独立测试与实际运行结果

`tests/test_editor.cpp` 使用 C 的真实转换函数和手工构造的 Subt，不调用词法、语法分析器。所有条件均显式检查，预期错误必须匹配异常类型和字幕编号；Release 模式不会因 NDEBUG 而禁用验证。

| 测试 | 内容 | 结果 |
|---|---|---|
| T12 | +2000ms、保持 sid、顺序、正文、时长 | PASS |
| T13 | 跨分钟、跨小时进位与借位 | PASS |
| T14 | -1000ms、恰好归零、0ms | PASS |
| T15 | 负时间、上限、INT64_MIN/MAX、后续字幕失败不修改输入、非法 Time 和时间顺序 | PASS |
| T21 | 空 vector、极端偏移 | PASS |

`tests/test_writer.cpp` 直接使用合法 Subt 及独立临时文件，临时目录自动清理，不修改 data/ 原始数据。

| 测试 | 内容 | 结果 |
|---|---|---|
| T16 | 多块、多行、空白字符、长小时、单个末尾 LF、空 vector、locale、覆盖截断 | PASS |
| T17 | 文件不存在、读取目录、输出目录不存在、写入目录且异常带路径 | PASS |
| T04（D 层） | 原始 BOM、混合换行、NUL、UTF-8、缓冲区边界、空文件字节保留 | PASS |

### 6.1 2026-12-23 本地实际运行

环境：Linux GCC 14.2.0，C++17，`-Wall -Wextra -Wpedantic -Werror`。

```text
11/11 editor test groups passed
10/10 writer/reader test groups passed
```

两套测试在 UndefinedBehaviorSanitizer（UBSan）环境下均通过，没有检测到未定义行为。本轮开发期间 C 的真实转换实现已合入 main；复查确认实际合入的 Models.cpp、Semantic.cpp 和 test_semantic.cpp 与联合验证使用的版本一致。将最新 main 与此次 D 修复组合后，八个测试程序（contract、lexer、parser、semantic、editor、writer、style、integration）全部以退出码 0 执行完成，无跳过或失败。

真实 CLI 测试：合法独立字幕分别执行 +2000ms、-1000ms、0ms，输出逐字节符合预期。教师原始字幕的集成测试定位到第 21 号字幕的时间倒置异常（第 102 行第 1 列），CLI 退出 1，原有输出哨兵内容保持不变。原始 `data/subtitle.srt` 的 Git blob SHA 校验不变。

当前执行环境没有安装 CMake，故用等价 GCC 编译链接流程实际执行上述测试程序，尚未运行 CTest。C 合并后可执行正式验收：

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

## 7. 已知边界

本模块只接收语义层确认有效的模型，不重新实现编号、正文或时间戳词法校验。异常写入不是原子事务，失败时可能留下部分目标文件；不会修改原始输入。最终仍需在目标 Windows 环境执行完整 CMake/CTest 验收并汇总小组报告。
