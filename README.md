# SRT Interpreter · C++17
五人协作项目骨架。完整开发契约见 [docs/DEVELOPMENT_SPEC.md](docs/DEVELOPMENT_SPEC.md)。

## 构建与测试
```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

目前仅提供公共接口、CMake 和契约测试；业务函数是明确抛异常的 TODO 占位，其他测试返回 77（CTest 跳过）。项目能构建并不代表字幕功能完成。各负责人应替换自己模块的 TODO 和测试，最终必做测试不得跳过。示例数据见 `data/example.srt`。
