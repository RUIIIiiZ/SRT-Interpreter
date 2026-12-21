#include "AST.h"
#include "Errors.h"
#include "Lexer.h"
#include "Models.h"
#include "Parser.h"
#include "SRTReader.h"
#include "SRTWriter.h"
#include "Semantic.h"
#include "StyleParser.h"
#include "SubtitleEditor.h"
#include "Token.h"

#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {

struct Options {
    std::filesystem::path input;
    std::filesystem::path output;
    std::int64_t shiftMs{0};
    bool showTokens{false};
    bool showAst{false};
    bool showModels{false};
    bool checkStyles{false};
};

void printUsage(std::ostream& stream) {
    stream << "Usage: srt_interpreter --input <file> --output <file> [--shift-ms <int64>]\n"
                 "Options:\n"
                 "  --input <file>       source SRT file (required)\n"
                 "  --output <file>      destination SRT file (required)\n"
                 "  --shift-ms <int64>   signed millisecond shift, default 0\n"
                 "  --show-tokens        print the token stream (demo only)\n"
                 "  --show-ast           print the syntax nodes (demo only)\n"
                 "  --show-models        print the semantic models (demo only)\n"
                 "  --check-styles       validate optional font/color tags per subtitle\n"
                 "  --help               show this help and exit\n"
                 "Exit codes: 0 success, 2 argument error, 1 business/IO error\n";
}

// 参数错误属于调用方错误，统一返回 2；业务与文件错误由 main 的异常处理返回 1。
[[noreturn]] void argumentError(const std::string& message) {
    std::cerr << "ArgumentError: " << message << "\n";
    printUsage(std::cerr);
    std::exit(2);
}

bool parseShiftMs(const std::string& text, std::int64_t& value) {
    // 有符号十进制，完整消费，禁止空白、前导 '+' 与十六进制；溢出由 from_chars 报告。
    std::size_t start = 0;
    if (!text.empty() && text[0] == '-') {
        start = 1;
    }
    if (start == text.size()) {
        return false;
    }
    for (std::size_t i = start; i < text.size(); ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
    }
    std::int64_t parsed = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end) {
        return false;
    }
    value = parsed;
    return true;
}

Options parseArguments(int argc, char* argv[]) {
    Options options;
    bool hasInput = false;
    bool hasOutput = false;
    bool hasShift = false;
    bool hasShowTokens = false;
    bool hasShowAst = false;
    bool hasShowModels = false;
    bool hasCheckStyles = false;

    auto nextValue = [&](int& index, const std::string& flag) -> std::string {
        if (index + 1 >= argc) {
            argumentError("missing value for " + flag);
        }
        const std::string value = argv[index + 1];
        if (value.rfind("--", 0) == 0) {
            argumentError("missing value for " + flag);
        }
        ++index;
        return value;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string flag = argv[i];
        if (flag == "--input") {
            if (hasInput) {
                argumentError("duplicate argument --input");
            }
            options.input = nextValue(i, flag);
            hasInput = true;
        } else if (flag == "--output") {
            if (hasOutput) {
                argumentError("duplicate argument --output");
            }
            options.output = nextValue(i, flag);
            hasOutput = true;
        } else if (flag == "--shift-ms") {
            if (hasShift) {
                argumentError("duplicate argument --shift-ms");
            }
            const std::string text = nextValue(i, flag);
            if (!parseShiftMs(text, options.shiftMs)) {
                argumentError("invalid --shift-ms value: " + text);
            }
            hasShift = true;
        } else if (flag == "--show-tokens") {
            if (hasShowTokens) {
                argumentError("duplicate argument --show-tokens");
            }
            options.showTokens = true;
            hasShowTokens = true;
        } else if (flag == "--show-ast") {
            if (hasShowAst) {
                argumentError("duplicate argument --show-ast");
            }
            options.showAst = true;
            hasShowAst = true;
        } else if (flag == "--show-models") {
            if (hasShowModels) {
                argumentError("duplicate argument --show-models");
            }
            options.showModels = true;
            hasShowModels = true;
        } else if (flag == "--check-styles") {
            if (hasCheckStyles) {
                argumentError("duplicate argument --check-styles");
            }
            options.checkStyles = true;
            hasCheckStyles = true;
        } else if (flag == "--help") {
            argumentError("--help must be used alone");
        } else {
            argumentError("unknown argument " + flag);
        }
    }
    if (!hasInput) {
        argumentError("missing required argument --input");
    }
    if (!hasOutput) {
        argumentError("missing required argument --output");
    }
    return options;
}

// 规范路径比较 + 目标存在时的 equivalent 检查（覆盖硬链接/符号链接）。
// 检查失败一律拒绝写入，不做不安全猜测。
bool isSameFile(const std::filesystem::path& input, const std::filesystem::path& output,
                std::string& reason) {
    std::error_code ec;
    const std::filesystem::path inCanon = std::filesystem::weakly_canonical(input, ec);
    if (ec) {
        reason = "cannot resolve input path: " + ec.message();
        return true;
    }
    const std::filesystem::path outCanon = std::filesystem::weakly_canonical(output, ec);
    if (ec) {
        reason = "cannot resolve output path: " + ec.message();
        return true;
    }
    if (inCanon == outCanon) {
        reason = "input and output refer to the same path";
        return true;
    }
    const bool outExists = std::filesystem::exists(outCanon, ec);
    if (ec) {
        reason = "cannot inspect output path: " + ec.message();
        return true;
    }
    if (!outExists) {
        return false;
    }
    const bool equivalent = std::filesystem::equivalent(inCanon, outCanon, ec);
    if (ec) {
        reason = "cannot compare input and output files: " + ec.message();
        return true;
    }
    if (equivalent) {
        reason = "input and output refer to the same file";
        return true;
    }
    return false;
}

std::string errorType(const srt::SRTError& error) {
    if (dynamic_cast<const srt::LexerError*>(&error) != nullptr) return "LexerError";
    if (dynamic_cast<const srt::ParseError*>(&error) != nullptr) return "ParseError";
    if (dynamic_cast<const srt::SemanticError*>(&error) != nullptr) return "SemanticError";
    if (dynamic_cast<const srt::EditError*>(&error) != nullptr) return "EditError";
    if (dynamic_cast<const srt::IOError*>(&error) != nullptr) return "IOError";
    if (dynamic_cast<const srt::StyleError*>(&error) != nullptr) return "StyleError";
    return "SRTError";
}

std::string tokenTypeName(srt::TokenType type) {
    switch (type) {
        case srt::TokenType::Index: return "Index";
        case srt::TokenType::Time: return "Time";
        case srt::TokenType::Arrow: return "Arrow";
        case srt::TokenType::TextLine: return "TextLine";
        case srt::TokenType::Newline: return "Newline";
        case srt::TokenType::BlankLine: return "BlankLine";
        case srt::TokenType::EndOfFile: return "EndOfFile";
    }
    return "Unknown";
}

void printTokens(const std::vector<srt::Token>& tokens) {
    std::cout << "[tokens] count=" << tokens.size() << "\n";
    for (const auto& token : tokens) {
        std::cout << "  " << tokenTypeName(token.type) << "(" << token.value << ") @"
                  << token.location.line << ":" << token.location.column << "\n";
    }
}

void printAst(const std::vector<srt::SubtitleNode>& nodes) {
    std::cout << "[ast] cues=" << nodes.size() << "\n";
    for (const auto& node : nodes) {
        std::cout << "  sid=" << node.sid << " [" << node.beginTime << " --> "
                  << node.endTime << "] content=\"" << node.content << "\" @"
                  << node.indexLocation.line << ":" << node.indexLocation.column << "\n";
    }
}

void printModels(const std::vector<srt::Subt>& items) {
    std::cout << "[models] subtitles=" << items.size() << "\n";
    for (const auto& item : items) {
        std::cout << "  sid=" << item.sid << " begin=" << item.begin.hour << ":"
                  << item.begin.minute << ":" << item.begin.second << ","
                  << item.begin.msecond << " end=" << item.end.hour << ":"
                  << item.end.minute << ":" << item.end.second << ","
                  << item.end.msecond << " content=\"" << item.content << "\"\n";
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    // --help 独立执行返回 0。
    if (argc == 2 && std::string(argv[1]) == "--help") {
        printUsage(std::cout);
        return 0;
    }
    const Options options = parseArguments(argc, argv);

    try {
        std::string reason;
        if (isSameFile(options.input, options.output, reason)) {
            std::cerr << "ArgumentError: " << reason << "\n";
            return 2;
        }

        // 固定处理次序：read -> tokenize -> parse -> analyze -> 可选样式检查 -> shift -> write。
        const std::string source = srt::readSRT(options.input);
        const std::vector<srt::Token> tokens = srt::tokenize(source);
        if (options.showTokens) {
            printTokens(tokens);
        }
        const std::vector<srt::SubtitleNode> nodes = srt::parse(tokens);
        if (options.showAst) {
            printAst(nodes);
        }
        const std::vector<srt::Subt> items = srt::analyze(nodes);
        if (options.showModels) {
            printModels(items);
        }

        if (options.checkStyles) {
            for (const auto& item : items) {
                try {
                    srt::parseStyles(item.content);
                } catch (const srt::StyleError& error) {
                    // 位置是字幕正文内的行列，不是文件绝对位置；错误需带 sid。
                    std::cerr << "StyleError: subtitle sid=" << item.sid << ": " << error.what()
                              << " (content line " << error.location().line << ", column "
                              << error.location().column << ")\n";
                    return 1;
                }
            }
        }

        const std::vector<srt::Subt> shifted = srt::shiftSubtitles(items, options.shiftMs);
        // 只有全部分析、样式检查与平移成功后才会调用 writer。
        srt::writeSRT(shifted, options.output);
        std::cout << "Processed " << shifted.size() << " subtitles, shift "
                  << options.shiftMs << " ms -> " << options.output.string() << "\n";
        return 0;
    } catch (const srt::SRTError& error) {
        std::cerr << errorType(error) << ": " << error.what();
        const srt::SourceLocation location = error.location();
        if (location.line != 0 && location.column != 0) {
            std::cerr << " (line " << location.line << ", column " << location.column << ")";
        }
        std::cerr << "\n";
        return 1;
    } catch (const std::exception& error) {
        // 最终防线：不允许吞掉异常后仍返回成功。
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
