#include "Errors.h"
#include "SRTReader.h"
#include "SRTWriter.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <locale>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using srt::Subt;
namespace fs = std::filesystem;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class TempDirectory {
public:
    TempDirectory() {
        const auto base = fs::temp_directory_path();
        const auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        for (int i = 0; i < 100; ++i) {
            const auto candidate = base / ("srt_writer_test_" + suffix + "_" + std::to_string(i));
            std::error_code error;
            if (fs::create_directory(candidate, error)) {
                path = candidate;
                return;
            }
            if (error && error != std::errc::file_exists) {
                throw std::runtime_error("Cannot create test directory: " + error.message());
            }
        }
        throw std::runtime_error("Cannot allocate unique test directory");
    }
    ~TempDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    fs::path path;
};

template <typename Operation>
void expectIOError(Operation action, const std::string& pathFragment) {
    try {
        action();
    } catch (const srt::IOError& error) {
        check(std::string(error.what()).find(pathFragment) != std::string::npos,
              "IOError must identify the target path");
        return;
    }
    throw std::runtime_error("Expected IOError");
}

void writeRaw(const fs::path& path, const std::string& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << bytes;
    file.close();
    check(!file.fail(), "Failed to make raw test fixture");
}

std::string readRaw(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    check(file.is_open(), "Cannot open output fixture");
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::vector<Subt> sample() {
    return {
        {0, {0, 0, 1, 2}, {0, 1, 2, 345}, "  123: -->  \n\t  "},
        {9, {1234, 2, 3, 4}, {1234, 2, 4, 50}, u8"字幕 <i>保留</i>"}
    };
}

std::string expectedSample() {
    return "0\n00:00:01,002 --> 00:01:02,345\n  123: -->  \n\t  \n\n"
           "9\n1234:02:03,004 --> 1234:02:04,050\n" + std::string(u8"字幕 <i>保留</i>") + "\n";
}

void testExactSerialization() {
    const auto items = sample();
    check(srt::serializeSRT(items) == expectedSample(), "Wrong SRT bytes, spacing or final LF");
}

void testSingleCue() {
    const std::vector<Subt> input{{7, {0, 0, 1, 0}, {0, 0, 2, 0}, "Hello"}};
    check(srt::serializeSRT(input) == "7\n00:00:01,000 --> 00:00:02,000\nHello\n",
          "Single cue must end with exactly one LF");
}

void testEmpty() {
    check(srt::serializeSRT({}).empty(), "Empty document must serialize to empty bytes");
    TempDirectory directory;
    auto target = directory.path / "empty.srt";
    writeRaw(target, "existing bytes");
    srt::writeSRT({}, target);
    check(readRaw(target).empty(), "Empty document must truncate the old output");
}

class GroupedNumbers : public std::numpunct<char> {
    char do_thousands_sep() const override { return '_'; }
    std::string do_grouping() const override { return "\3"; }
};

class LocaleGuard {
public:
    LocaleGuard() : previous(std::locale()) {}
    ~LocaleGuard() { std::locale::global(previous); }
    LocaleGuard(const LocaleGuard&) = delete;
    LocaleGuard& operator=(const LocaleGuard&) = delete;
private:
    std::locale previous;
};

void testLocaleIndependent() {
    LocaleGuard guard;
    std::locale::global(std::locale(std::locale::classic(), new GroupedNumbers));
    check(srt::serializeSRT(sample()) == expectedSample(), "Time formatting depends on global locale");
    const std::vector<Subt> input{{123456, {1234, 0, 0, 0}, {1234, 0, 1, 0}, "group"}};
    check(srt::serializeSRT(input) ==
          "123456\n1234:00:00,000 --> 1234:00:01,000\ngroup\n",
          "SID or hour contains locale grouping");
}

void testReadBytes() {
    TempDirectory directory;
    const auto path = directory.path / "raw.srt";
    std::string bytes = "\xEF\xBB\xBF" "0\r\nline\rnext\n";
    bytes.push_back('\0');
    bytes += u8"中文";
    bytes += std::string(17000, 'x'); // Cross multiple internal read buffers.
    writeRaw(path, bytes);
    check(srt::readSRT(path) == bytes, "Reader modified bytes or truncated a buffer");
    writeRaw(path, std::string(8192, 'y')); // Exact buffer boundary.
    check(srt::readSRT(path) == std::string(8192, 'y'), "Reader lost an exact-size buffer");
    writeRaw(path, "");
    check(srt::readSRT(path).empty(), "Empty file not preserved");
}

void testWriteBytes() {
    TempDirectory directory;
    const auto path = directory.path / "result.srt";
    srt::writeSRT(sample(), path);
    check(readRaw(path) == expectedSample(), "Writer did not emit the exact serialized bytes");
    check(srt::readSRT(path) == expectedSample(), "Reader cannot reread output");
    srt::writeSRT({sample().front()}, path);
    check(readRaw(path) == srt::serializeSRT({sample().front()}), "Overwrite left stale bytes");
}

void testMissingFile() {
    TempDirectory directory;
    const auto path = directory.path / "missing.srt";
    expectIOError([&] { (void)srt::readSRT(path); }, "missing.srt");
}

void testReadDirectory() {
    TempDirectory directory;
    const auto path = directory.path / "not-a-file";
    fs::create_directory(path);
    expectIOError([&] { (void)srt::readSRT(path); }, "not-a-file");
}

void testMissingParentDirectory() {
    TempDirectory directory;
    const auto path = directory.path / "missing-parent" / "result.srt";
    expectIOError([&] { srt::writeSRT(sample(), path); }, "result.srt");
    check(!fs::exists(path.parent_path()), "Writer silently created the missing directory");
}

void testWriteDirectory() {
    TempDirectory directory;
    const auto path = directory.path / "not-an-output";
    fs::create_directory(path);
    expectIOError([&] { srt::writeSRT(sample(), path); }, "not-an-output");
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests{
        {"multiple cues and exact text/spacing", testExactSerialization},
        {"single final LF", testSingleCue},
        {"empty output and truncation", testEmpty},
        {"locale-independent SID and time", testLocaleIndependent},
        {"raw input bytes and buffer boundaries", testReadBytes},
        {"binary write and overwrite", testWriteBytes},
        {"missing input file", testMissingFile},
        {"directory is not an input file", testReadDirectory},
        {"missing output parent", testMissingParentDirectory},
        {"directory is not an output file", testWriteDirectory}
    };
    std::size_t failed = 0;
    for (const auto& test : tests) {
        try {
            test.second();
            std::cout << "PASS: " << test.first << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cerr << "FAIL: " << test.first << ": " << error.what() << '\n';
        }
    }
    std::cout << tests.size() - failed << '/' << tests.size() << " writer/reader test groups passed\n";
    return failed == 0 ? 0 : 1;
}
