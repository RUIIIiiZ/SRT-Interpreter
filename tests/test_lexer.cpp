#include "Lexer.h"

#include "Errors.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using srt::LexerError;
using srt::SourceLocation;
using srt::Token;
using srt::TokenType;
using srt::tokenize;

class TestSuite {
public:
    void check(bool condition, const std::string& detail) {
        ++checks_;
        if (!condition) {
            ++failures_;
            std::cerr << "  CHECK FAILED: " << detail << '\n';
        }
    }

    template <typename Function>
    void run(const std::string& name, Function&& body) {
        const int failuresBefore = failures_;
        const int checksBefore = checks_;
        try {
            body();
        } catch (const std::exception& error) {
            check(false, std::string("uncaught std::exception: ") + error.what());
        } catch (...) {
            check(false, "uncaught non-standard exception");
        }

        if (failures_ == failuresBefore) {
            ++passedTests_;
            std::cout << "[PASS] " << name << " ("
                      << (checks_ - checksBefore) << " checks)\n";
        } else {
            ++failedTests_;
            std::cout << "[FAIL] " << name << " ("
                      << (checks_ - checksBefore) << " checks)\n";
        }
        std::cout.flush();
        std::cerr.flush();
    }

    int finish() const {
        std::cout << "\nSummary: " << passedTests_ << " passed, "
                  << failedTests_ << " failed tests; " << checks_
                  << " explicit checks.\n";
        return failedTests_ == 0 ? 0 : 1;
    }

private:
    int passedTests_ = 0;
    int failedTests_ = 0;
    int checks_ = 0;
    int failures_ = 0;
};

std::string quote(std::string_view value) {
    std::ostringstream out;
    constexpr char hex[] = "0123456789ABCDEF";
    out << '"';
    for (const unsigned char ch : value) {
        switch (ch) {
        case '\\':
            out << "\\\\";
            break;
        case '"':
            out << "\\\"";
            break;
        case '\n':
            out << "\\n";
            break;
        case '\r':
            out << "\\r";
            break;
        case '\t':
            out << "\\t";
            break;
        default:
            if (ch >= 0x20U && ch <= 0x7EU) {
                out << static_cast<char>(ch);
            } else {
                out << "\\x" << hex[ch >> 4] << hex[ch & 0x0FU];
            }
            break;
        }
    }
    out << '"';
    return out.str();
}

const char* tokenTypeName(TokenType type) {
    switch (type) {
    case TokenType::Index:
        return "Index";
    case TokenType::Time:
        return "Time";
    case TokenType::Arrow:
        return "Arrow";
    case TokenType::TextLine:
        return "TextLine";
    case TokenType::Newline:
        return "Newline";
    case TokenType::BlankLine:
        return "BlankLine";
    case TokenType::EndOfFile:
        return "EndOfFile";
    }
    return "Unknown";
}

Token makeToken(TokenType type, std::string value, std::size_t line,
                std::size_t column) {
    return Token{type, std::move(value), SourceLocation{line, column}};
}

std::string describeToken(const Token& token) {
    std::ostringstream out;
    out << tokenTypeName(token.type) << '(' << quote(token.value) << ")@"
        << token.location.line << ':' << token.location.column;
    return out.str();
}

bool sameToken(const Token& left, const Token& right) {
    return left.type == right.type && left.value == right.value &&
           left.location.line == right.location.line &&
           left.location.column == right.location.column;
}

bool sameTokens(const std::vector<Token>& left,
                const std::vector<Token>& right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(), sameToken);
}

void expectTokens(TestSuite& suite, const std::string& source,
                  const std::vector<Token>& expected) {
    const std::vector<Token> actual = tokenize(source);
    suite.check(actual.size() == expected.size(),
                "token count: expected " + std::to_string(expected.size()) +
                    ", got " + std::to_string(actual.size()) + " for " +
                    quote(source));
    const std::size_t common = std::min(actual.size(), expected.size());
    for (std::size_t i = 0; i < common; ++i) {
        suite.check(sameToken(actual[i], expected[i]),
                    "token[" + std::to_string(i) + "]: expected " +
                        describeToken(expected[i]) + ", got " +
                        describeToken(actual[i]));
    }
}

void expectLexerError(TestSuite& suite, const std::string& source,
                      std::size_t expectedLine, std::size_t expectedColumn) {
    try {
        const std::vector<Token> tokens = tokenize(source);
        suite.check(false,
                    "expected LexerError at " +
                        std::to_string(expectedLine) + ":" +
                        std::to_string(expectedColumn) + ", got " +
                        std::to_string(tokens.size()) + " tokens for " +
                        quote(source));
    } catch (const LexerError& error) {
        const SourceLocation location = error.location();
        suite.check(location.line == expectedLine &&
                        location.column == expectedColumn,
                    "LexerError location: expected " +
                        std::to_string(expectedLine) + ":" +
                        std::to_string(expectedColumn) + ", got " +
                        std::to_string(location.line) + ":" +
                        std::to_string(location.column) + " for " +
                        quote(source));
        suite.check(error.what() != nullptr &&
                        std::string_view(error.what()).size() > 0,
                    "LexerError message must not be empty for " +
                        quote(source));
    } catch (const std::exception& error) {
        suite.check(false,
                    "wrong exception type for " + quote(source) + ": " +
                        error.what());
    } catch (...) {
        suite.check(false,
                    "wrong non-standard exception for " + quote(source));
    }
}

void testSpecExample(TestSuite& suite) {
    const std::string source =
        "0\n00:00:01,000 --> 00:00:25,000\n123: -->\n";
    expectTokens(
        suite, source,
        {
            makeToken(TokenType::Index, "0", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::Time, "00:00:01,000", 2, 1),
            makeToken(TokenType::Arrow, "-->", 2, 14),
            makeToken(TokenType::Time, "00:00:25,000", 2, 18),
            makeToken(TokenType::Newline, "\n", 2, 30),
            makeToken(TokenType::TextLine, "123: -->", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 9),
            makeToken(TokenType::EndOfFile, "", 4, 1),
        });
}

void testBodyIsByteExact(TestSuite& suite) {
    const std::string indexLine = "7 \t";
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::string body1 =
        u8"123: --> <font=3, color=red>字幕\t尾随空格  ";
    const std::string body2 =
        u8"第二行 00:00:03,000 --> 00:00:04,000";
    const std::string source = indexLine + "\n" + timeLine + "\n" + body1 +
                               "\n" + body2 + "\n";

    expectTokens(
        suite, source,
        {
            makeToken(TokenType::Index, "7", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, indexLine.size() + 1),
            makeToken(TokenType::Time, "00:00:01,000", 2, 1),
            makeToken(TokenType::Arrow, "-->", 2, 14),
            makeToken(TokenType::Time, "00:00:02,000", 2, 18),
            makeToken(TokenType::Newline, "\n", 2, 30),
            makeToken(TokenType::TextLine, body1, 3, 1),
            makeToken(TokenType::Newline, "\n", 3, body1.size() + 1),
            makeToken(TokenType::TextLine, body2, 4, 1),
            makeToken(TokenType::Newline, "\n", 4, body2.size() + 1),
            makeToken(TokenType::EndOfFile, "", 5, 1),
        });

    suite.check(body1.size() == 49,
                "UTF-8 body1 should occupy 49 bytes, got " +
                    std::to_string(body1.size()));
    suite.check(body1.find(u8"字幕") != std::string::npos &&
                    body1.find(u8"尾随空格") != std::string::npos,
                "UTF-8 body bytes must be retained");
}

void testBlankLinesAndMultipleCues(TestSuite& suite) {
    const std::string firstTimeLine = "00:00:01,000 --> 00:00:02,000";
    const std::string secondTimeLine = "00:00:03,000 --> 00:00:04,000";
    std::string source;
    source += "\r\n\n3 \r\n";
    source += firstTimeLine + "\r\n";
    source += "first\r\nsecond\r\n\r\n\r\n4\r";
    source += secondTimeLine + "\r";
    source += "third\r\n\r\n";

    expectTokens(
        suite, source,
        {
            makeToken(TokenType::BlankLine, "", 1, 1),
            makeToken(TokenType::BlankLine, "", 2, 1),
            makeToken(TokenType::Index, "3", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 3),
            makeToken(TokenType::Time, "00:00:01,000", 4, 1),
            makeToken(TokenType::Arrow, "-->", 4, 14),
            makeToken(TokenType::Time, "00:00:02,000", 4, 18),
            makeToken(TokenType::Newline, "\n", 4, 30),
            makeToken(TokenType::TextLine, "first", 5, 1),
            makeToken(TokenType::Newline, "\n", 5, 6),
            makeToken(TokenType::TextLine, "second", 6, 1),
            makeToken(TokenType::Newline, "\n", 6, 7),
            makeToken(TokenType::BlankLine, "", 7, 1),
            makeToken(TokenType::BlankLine, "", 8, 1),
            makeToken(TokenType::Index, "4", 9, 1),
            makeToken(TokenType::Newline, "\n", 9, 2),
            makeToken(TokenType::Time, "00:00:03,000", 10, 1),
            makeToken(TokenType::Arrow, "-->", 10, 14),
            makeToken(TokenType::Time, "00:00:04,000", 10, 18),
            makeToken(TokenType::Newline, "\n", 10, 30),
            makeToken(TokenType::TextLine, "third", 11, 1),
            makeToken(TokenType::Newline, "\n", 11, 6),
            makeToken(TokenType::BlankLine, "", 12, 1),
            makeToken(TokenType::EndOfFile, "", 13, 1),
        });
}

void testBomAndLineEndings(TestSuite& suite) {
    const std::string bom = "\xEF\xBB\xBF";
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::string lf = "0\n" + timeLine + "\nabc\n";

    const std::vector<Token> expected = {
        makeToken(TokenType::Index, "0", 1, 1),
        makeToken(TokenType::Newline, "\n", 1, 2),
        makeToken(TokenType::Time, "00:00:01,000", 2, 1),
        makeToken(TokenType::Arrow, "-->", 2, 14),
        makeToken(TokenType::Time, "00:00:02,000", 2, 18),
        makeToken(TokenType::Newline, "\n", 2, 30),
        makeToken(TokenType::TextLine, "abc", 3, 1),
        makeToken(TokenType::Newline, "\n", 3, 4),
        makeToken(TokenType::EndOfFile, "", 4, 1),
    };

    const std::string crlf = "0\r\n" + timeLine + "\r\nabc\r\n";
    const std::string cr = "0\r" + timeLine + "\rabc\r";
    const std::string mixed = "0\r\n" + timeLine + "\rabc\n";

    expectTokens(suite, lf, expected);
    expectTokens(suite, bom + lf, expected);
    expectTokens(suite, crlf, expected);
    expectTokens(suite, bom + crlf, expected);
    expectTokens(suite, cr, expected);
    expectTokens(suite, bom + cr, expected);
    expectTokens(suite, mixed, expected);
    expectTokens(suite, bom + mixed, expected);

    // 最后一行没有物理换行：合成 Newline 与 EOF 位于同一点。
    std::vector<Token> expectedWithoutFinalNewline = expected;
    expectedWithoutFinalNewline.back().location = SourceLocation{3, 4};
    const std::string lfNoFinal = "0\n" + timeLine + "\nabc";
    const std::string crlfNoFinal = "0\r\n" + timeLine + "\r\nabc";
    const std::string crNoFinal = "0\r" + timeLine + "\rabc";
    const std::string mixedNoFinal = "0\r\n" + timeLine + "\rabc";

    expectTokens(suite, lfNoFinal, expectedWithoutFinalNewline);
    expectTokens(suite, bom + lfNoFinal, expectedWithoutFinalNewline);
    expectTokens(suite, crlfNoFinal, expectedWithoutFinalNewline);
    expectTokens(suite, bom + crlfNoFinal, expectedWithoutFinalNewline);
    expectTokens(suite, crNoFinal, expectedWithoutFinalNewline);
    expectTokens(suite, mixedNoFinal, expectedWithoutFinalNewline);
}

void testWhitespaceOnlyTextLine(TestSuite& suite) {
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::string whitespaceOnly = "   \t ";
    const std::string source = "1\n" + timeLine + "\n" + whitespaceOnly + "\n";

    expectTokens(
        suite, source,
        {
            makeToken(TokenType::Index, "1", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::Time, "00:00:01,000", 2, 1),
            makeToken(TokenType::Arrow, "-->", 2, 14),
            makeToken(TokenType::Time, "00:00:02,000", 2, 18),
            makeToken(TokenType::Newline, "\n", 2, 30),
            makeToken(TokenType::TextLine, whitespaceOnly, 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 6),
            makeToken(TokenType::EndOfFile, "", 4, 1),
        });

    // 结构行状态下，仅含水平空白的非空行不是 BlankLine。
    expectLexerError(suite, " \t \n", 1, 4);
}

void testTimelineWhitespaceVariants(TestSuite& suite) {
    const std::string zeroSpace = "00:00:01,000-->00:00:02,000";
    const std::string sourceZeroSpace = "0\n" + zeroSpace + "\nx\n";
    expectTokens(
        suite, sourceZeroSpace,
        {
            makeToken(TokenType::Index, "0", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::Time, "00:00:01,000", 2, 1),
            makeToken(TokenType::Arrow, "-->", 2, 13),
            makeToken(TokenType::Time, "00:00:02,000", 2, 16),
            makeToken(TokenType::Newline, "\n", 2,
                      zeroSpace.size() + 1),
            makeToken(TokenType::TextLine, "x", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 2),
            makeToken(TokenType::EndOfFile, "", 4, 1),
        });

    const std::string indexLine = "\t 42 \t";
    const std::string spacedTimeLine =
        "\t 00:00:01,000 \t-->\t 00:00:02,000\t ";
    const std::size_t firstTimeColumn =
        spacedTimeLine.find("00:00:01,000") + 1;
    const std::size_t arrowColumn = spacedTimeLine.find("-->") + 1;
    const std::size_t secondTimeColumn =
        spacedTimeLine.find("00:00:02,000") + 1;
    const std::string sourceSpaced =
        indexLine + "\n" + spacedTimeLine + "\nx";

    expectTokens(
        suite, sourceSpaced,
        {
            makeToken(TokenType::Index, "42", 1, 3),
            makeToken(TokenType::Newline, "\n", 1, indexLine.size() + 1),
            makeToken(TokenType::Time, "00:00:01,000", 2, firstTimeColumn),
            makeToken(TokenType::Arrow, "-->", 2, arrowColumn),
            makeToken(TokenType::Time, "00:00:02,000", 2, secondTimeColumn),
            makeToken(TokenType::Newline, "\n", 2,
                      spacedTimeLine.size() + 1),
            makeToken(TokenType::TextLine, "x", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 2),
            makeToken(TokenType::EndOfFile, "", 3, 2),
        });
}

void testLexerDoesNotCheckTimeRanges(TestSuite& suite) {
    const std::string indexDigits = "000123456789012345678901234567890";
    const std::string begin = "00:60:65,999";
    const std::string end = "12345678901234567890:60:65,000";
    const std::string timeLine = begin + " --> " + end;
    const std::string source = indexDigits + "\n" + timeLine + "\ntext";

    expectTokens(
        suite, source,
        {
            makeToken(TokenType::Index, indexDigits, 1, 1),
            makeToken(TokenType::Newline, "\n", 1, indexDigits.size() + 1),
            makeToken(TokenType::Time, begin, 2, 1),
            makeToken(TokenType::Arrow, "-->", 2, 14),
            makeToken(TokenType::Time, end, 2, 18),
            makeToken(TokenType::Newline, "\n", 2, timeLine.size() + 1),
            makeToken(TokenType::TextLine, "text", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 5),
            makeToken(TokenType::EndOfFile, "", 3, 5),
        });
}

void testEmptyAndTruncatedInputs(TestSuite& suite) {
    const std::string bom = "\xEF\xBB\xBF";
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::vector<Token> eofOnly = {
        makeToken(TokenType::EndOfFile, "", 1, 1),
    };

    expectTokens(suite, "", eofOnly);
    expectTokens(suite, bom, eofOnly);

    const std::vector<Token> oneBlank = {
        makeToken(TokenType::BlankLine, "", 1, 1),
        makeToken(TokenType::EndOfFile, "", 2, 1),
    };
    expectTokens(suite, "\n", oneBlank);
    expectTokens(suite, "\r\n", oneBlank);
    expectTokens(suite, "\r", oneBlank);

    expectTokens(
        suite, "\n\r\n",
        {
            makeToken(TokenType::BlankLine, "", 1, 1),
            makeToken(TokenType::BlankLine, "", 2, 1),
            makeToken(TokenType::EndOfFile, "", 3, 1),
        });

    expectTokens(
        suite, "1",
        {
            makeToken(TokenType::Index, "1", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::EndOfFile, "", 1, 2),
        });

    expectTokens(
        suite, "1\n",
        {
            makeToken(TokenType::Index, "1", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::EndOfFile, "", 2, 1),
        });

    expectTokens(
        suite, "1\n\n",
        {
            makeToken(TokenType::Index, "1", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::BlankLine, "", 2, 1),
            makeToken(TokenType::EndOfFile, "", 3, 1),
        });

    // EOF 在 EXPECT_TIME 或 READ_TEXT 中到达时只补 EOF，不替 Parser 报错。
    const std::vector<Token> noBody = {
        makeToken(TokenType::Index, "1", 1, 1),
        makeToken(TokenType::Newline, "\n", 1, 2),
        makeToken(TokenType::Time, "00:00:01,000", 2, 1),
        makeToken(TokenType::Arrow, "-->", 2, 14),
        makeToken(TokenType::Time, "00:00:02,000", 2, 18),
        makeToken(TokenType::Newline, "\n", 2, timeLine.size() + 1),
        makeToken(TokenType::EndOfFile, "", 2, timeLine.size() + 1),
    };
    expectTokens(suite, "1\n" + timeLine, noBody);

    std::vector<Token> noBodyWithFinalNewline = noBody;
    noBodyWithFinalNewline.back().location = SourceLocation{3, 1};
    expectTokens(suite, "1\n" + timeLine + "\n", noBodyWithFinalNewline);

    std::vector<Token> missingBodySeparated = noBodyWithFinalNewline;
    missingBodySeparated.insert(missingBodySeparated.end() - 1,
                                makeToken(TokenType::BlankLine, "", 3, 1));
    missingBodySeparated.back().location = SourceLocation{4, 1};
    expectTokens(suite, "1\n" + timeLine + "\n\n", missingBodySeparated);
}

void testBlankDuringExpectTimeReturnsToExpectIndex(TestSuite& suite) {
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::string source = "1\n\n2\n" + timeLine + "\nx";
    expectTokens(
        suite, source,
        {
            makeToken(TokenType::Index, "1", 1, 1),
            makeToken(TokenType::Newline, "\n", 1, 2),
            makeToken(TokenType::BlankLine, "", 2, 1),
            makeToken(TokenType::Index, "2", 3, 1),
            makeToken(TokenType::Newline, "\n", 3, 2),
            makeToken(TokenType::Time, "00:00:01,000", 4, 1),
            makeToken(TokenType::Arrow, "-->", 4, 14),
            makeToken(TokenType::Time, "00:00:02,000", 4, 18),
            makeToken(TokenType::Newline, "\n", 4, 30),
            makeToken(TokenType::TextLine, "x", 5, 1),
            makeToken(TokenType::Newline, "\n", 5, 2),
            makeToken(TokenType::EndOfFile, "", 5, 2),
        });
}

struct ErrorCase {
    const std::string source;
    std::size_t line;
    std::size_t column;
};

void testIndexErrors(TestSuite& suite) {
    const std::string bom = "\xEF\xBB\xBF";
    const std::string timeLine = "00:00:01,000 --> 00:00:02,000";
    const std::vector<ErrorCase> cases = {
        {"abc\n", 1, 1},
        {"  -12\n", 1, 3},
        {"12a\n", 1, 3},
        {"12 34\n", 1, 4},
        {std::string(u8"１２\n"), 1, 1},
        {"\n" + bom + "0\n", 2, 1},
        {bom + bom + "0\n", 1, 1},
        {"0\n" + timeLine + "\ntext\n\nnot-an-index\n", 5, 1},
    };

    for (const ErrorCase& item : cases) {
        expectLexerError(suite, item.source, item.line, item.column);
    }
}

void testTimeAndArrowErrors(TestSuite& suite) {
    const std::vector<ErrorCase> cases = {
        {"0\nx0:00:01,000 --> 00:00:02,000\n", 2, 1},
        {"0\n0:00:01,000 --> 00:00:02,000\n", 2, 2},
        {"0\n-00:00:01,000 --> 00:00:02,000\n", 2, 1},
        {"0\n00;00:01,000 --> 00:00:02,000\n", 2, 3},
        {"0\n00:xx:01,000 --> 00:00:02,000\n", 2, 4},
        {"0\n00:0:01,000 --> 00:00:02,000\n", 2, 5},
        {"0\n00:000:01,000 --> 00:00:02,000\n", 2, 6},
        {"0\n00:00:0,000 --> 00:00:02,000\n", 2, 8},
        {"0\n00:00:001,000 --> 00:00:02,000\n", 2, 9},
        {"0\n00:00:01;000 --> 00:00:02,000\n", 2, 9},
        {"0\n00:00:01,00 --> 00:00:02,000\n", 2, 12},
        {"0\n00:00:01,0x0 --> 00:00:02,000\n", 2, 11},
        {"0\n00:00:01,0001 --> 00:00:02,000\n", 2, 13},
        {"0\n00:00:01,000 -> 00:00:02,000\n", 2, 15},
        {"0\n00:00:01,000 ==> 00:00:02,000\n", 2, 14},
        {"0\n00:00:01,000 ---> 00:00:02,000\n", 2, 16},
        {"0\n00:00:01,000\n", 2, 13},
        {"0\n00:00:01,000 -->\n", 2, 17},
        {"0\n00:00:01,000 --> 0:00:02,000\n", 2, 19},
        {"0\n00:00:01,000 --> 00:00:02,000 extra\n", 2, 31},
        {"0\n00:00:01,000 --> 00:00:02,0000\n", 2, 30},
        {"0\nhello\n", 2, 1},
        {"0\n \t\n", 2, 3},
    };

    for (const ErrorCase& item : cases) {
        expectLexerError(suite, item.source, item.line, item.column);
    }
}

void testCallsAreRepeatable(TestSuite& suite) {
    const std::string source =
        "0\n00:00:01,000 --> 00:00:02,000\nbody\n";
    const std::string original = source;
    const std::vector<Token> reference = tokenize(source);
    std::vector<Token> first = tokenize(source);
    const std::vector<Token> second = tokenize(source);

    suite.check(sameTokens(reference, first) && sameTokens(first, second),
                "two calls on the same input must return identical tokens");
    suite.check(source == original, "input string must remain unchanged");

    first.front().value = "mutated";
    first.front().location = SourceLocation{99, 99};
    suite.check(sameTokens(reference, second) &&
                    sameTokens(reference, tokenize(source)),
                "caller-owned result mutation must not affect other results");
}

std::string readTeacherData(TestSuite& suite, const char* executablePath) {
    const std::filesystem::path compiledSource(__FILE__);
    const std::filesystem::path cwd = std::filesystem::current_path();
    const std::filesystem::path executable =
        std::filesystem::absolute(std::filesystem::path(executablePath));
    const std::filesystem::path executableDir = executable.parent_path();
    const std::vector<std::filesystem::path> candidates = {
        executableDir.parent_path().parent_path() / "data" / "subtitle.srt",
        executableDir.parent_path() / "data" / "subtitle.srt",
        executableDir / "data" / "subtitle.srt",
        compiledSource.parent_path().parent_path() / "data" / "subtitle.srt",
        cwd / "data" / "subtitle.srt",
        cwd.parent_path() / "data" / "subtitle.srt",
        cwd.parent_path().parent_path() / "data" / "subtitle.srt",
    };

    for (const std::filesystem::path& candidate : candidates) {
        std::ifstream input(candidate, std::ios::binary);
        if (!input.is_open()) {
            continue;
        }
        std::ostringstream buffer;
        buffer << input.rdbuf();
        if (input.bad()) {
            suite.check(false, "failed while reading data/subtitle.srt");
            return {};
        }
        return buffer.str();
    }

    suite.check(false,
                "data/subtitle.srt not found relative to this test or the "
                "working directory");
    return {};
}

void testTeacherData(TestSuite& suite, const char* executablePath) {
    const std::string data = readTeacherData(suite, executablePath);
    if (data.empty()) {
        return;
    }

    const std::vector<Token> tokens = tokenize(data);
    std::array<std::size_t, 7> counts{};
    for (const Token& token : tokens) {
        ++counts[static_cast<std::size_t>(token.type)];
    }
    const std::array<std::size_t, 7> expectedCounts = {
        1309, // Index
        2618, // Time
        1309, // Arrow
        1742, // TextLine: 876 * 1 + 433 * 2
        4360, // Newline, one per nonempty logical line
        1309, // BlankLine
        1,    // EndOfFile
    };

    suite.check(tokens.size() == 12648,
                "teacher data token count: expected 12648, got " +
                    std::to_string(tokens.size()));
    suite.check(counts == expectedCounts,
                "teacher data token-type counts do not match the measured "
                "1309-cue corpus");
    suite.check(!tokens.empty() &&
                    tokens.back().type == TokenType::EndOfFile &&
                    tokens.back().location.line == 5670 &&
                    tokens.back().location.column == 1,
                "teacher data must end in one EOF at line 5670, column 1");
    suite.check(!tokens.empty() && tokens.front().type == TokenType::Index &&
                    tokens.front().value == "0" &&
                    tokens.front().location.line == 1 &&
                    tokens.front().location.column == 1,
                "teacher data must start with Index(\"0\") at 1:1");

    bool indicesSequential = true;
    std::size_t nextIndex = 0;
    for (const Token& token : tokens) {
        if (token.type == TokenType::Index) {
            if (token.value != std::to_string(nextIndex)) {
                indicesSequential = false;
                break;
            }
            ++nextIndex;
        }
    }
    suite.check(indicesSequential && nextIndex == 1309,
                "teacher data index tokens must be decimal 0..1308");

    std::size_t block21 = tokens.size();
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].type == TokenType::Index && tokens[i].value == "21") {
            block21 = i;
            break;
        }
    }
    suite.check(block21 + 6 < tokens.size(),
                "teacher data must contain the complete sid=21 token frame");
    if (block21 + 6 < tokens.size()) {
        suite.check(tokens[block21 + 1].type == TokenType::Newline &&
                        tokens[block21 + 2].type == TokenType::Time &&
                        tokens[block21 + 2].value == "00:56:55,400" &&
                        tokens[block21 + 3].type == TokenType::Arrow &&
                        tokens[block21 + 4].type == TokenType::Time &&
                        tokens[block21 + 4].value == "00:01:21,400" &&
                        tokens[block21 + 5].type == TokenType::Newline &&
                        tokens[block21 + 6].type == TokenType::TextLine,
                    "sid=21 time tokens must be lexed literally even though "
                    "its semantic time range is inverted");
        suite.check(tokens[block21 + 6].value ==
                        "The Library, years later.",
                    "sid=21 body must be preserved byte-for-byte");
    }

    const std::string trailingSpaceBody =
        "The late fourth century A.D. the ";
    const bool trailingSpaceFound =
        std::any_of(tokens.begin(), tokens.end(), [&](const Token& token) {
            return token.type == TokenType::TextLine &&
                   token.value == trailingSpaceBody;
        });
    suite.check(trailingSpaceFound,
                "teacher data body with a trailing ASCII space must be "
                "retained without trimming");
}

} // namespace

int main(int argc, char* argv[]) {
    const char* executablePath = argc > 0 ? argv[0] : "";
    TestSuite suite;
    suite.run("T01_spec_example_token_stream", [&] {
        testSpecExample(suite);
    });
    suite.run("T02_body_is_byte_exact", [&] {
        testBodyIsByteExact(suite);
    });
    suite.run("T03_blank_lines_and_multiple_cues", [&] {
        testBlankLinesAndMultipleCues(suite);
    });
    suite.run("T04_BOM_and_LF_CRLF_CR_equivalence", [&] {
        testBomAndLineEndings(suite);
    });
    suite.run("T05_whitespace_only_text_line_is_preserved", [&] {
        testWhitespaceOnlyTextLine(suite);
    });
    suite.run("timeline_horizontal_whitespace_variants", [&] {
        testTimelineWhitespaceVariants(suite);
    });
    suite.run("T07_time_ranges_are_not_checked_by_lexer", [&] {
        testLexerDoesNotCheckTimeRanges(suite);
    });
    suite.run("empty_and_EOF_truncated_inputs_emit_EOF", [&] {
        testEmptyAndTruncatedInputs(suite);
    });
    suite.run("blank_during_EXPECT_TIME_returns_to_EXPECT_INDEX", [&] {
        testBlankDuringExpectTimeReturnsToExpectIndex(suite);
    });
    suite.run("T06_index_errors_report_first_invalid_column", [&] {
        testIndexErrors(suite);
    });
    suite.run("T06_time_and_arrow_errors_report_first_invalid_column", [&] {
        testTimeAndArrowErrors(suite);
    });
    suite.run("calls_are_repeatable_and_results_own_their_values", [&] {
        testCallsAreRepeatable(suite);
    });
    suite.run("T24_teacher_original_data_all_tokens", [&] {
        testTeacherData(suite, executablePath);
    });
    return suite.finish();
}
