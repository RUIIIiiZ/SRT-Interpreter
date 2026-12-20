#include "Lexer.h"

#include "Errors.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace srt {
namespace {

struct LogicalLine {
    std::size_t offset;
    std::size_t length;
    std::size_t number;
};

struct LineTable {
    std::vector<LogicalLine> lines;
    SourceLocation eof;
};

struct TokenSpan {
    std::size_t offset;
    std::size_t length;
};

enum class LexerState {
    ExpectIndex,
    ExpectTime,
    ReadText
};

bool isAsciiDigit(char ch) noexcept {
    return ch >= '0' && ch <= '9';
}

bool isHorizontalSpace(char ch) noexcept {
    return ch == ' ' || ch == '\t';
}

void skipHorizontalSpaces(std::string_view text, std::size_t& cursor) noexcept {
    while (cursor < text.size() && isHorizontalSpace(text[cursor])) {
        ++cursor;
    }
}

[[noreturn]] void reportLexerError(const char* message, std::size_t line,
                                   std::size_t column) {
    throw LexerError(message, SourceLocation{line, column});
}

// 分行只识别 LF、CRLF、CR；CRLF 作为一个逻辑换行，不产生额外的空行。
LineTable splitLogicalLines(std::string_view text) {
    LineTable table;
    std::size_t cursor = 0;
    std::size_t lineNumber = 1;

    while (cursor < text.size()) {
        const std::size_t start = cursor;
        while (cursor < text.size() && text[cursor] != '\r' &&
               text[cursor] != '\n') {
            ++cursor;
        }
        table.lines.push_back(LogicalLine{start, cursor - start, lineNumber});

        if (cursor < text.size()) {
            if (text[cursor] == '\r' && cursor + 1 < text.size() &&
                text[cursor + 1] == '\n') {
                cursor += 2;
            } else {
                ++cursor;
            }
            ++lineNumber;
        }
    }

    // 文件末尾有换行时，EOF 在下一行第 1 列；否则在当前行末之后。
    table.eof = SourceLocation{lineNumber, 1};
    if (!table.lines.empty()) {
        const LogicalLine& last = table.lines.back();
        if (last.offset + last.length == text.size()) {
            table.eof.column = last.length + 1;
        }
    }
    return table;
}

Token makeNewline(const LogicalLine& line) {
    return Token{TokenType::Newline, "\n",
                 SourceLocation{line.number, line.length + 1}};
}

Token makeBlankLine(const LogicalLine& line) {
    return Token{TokenType::BlankLine, std::string{},
                 SourceLocation{line.number, 1}};
}

void expectCharacter(std::string_view text, std::size_t& cursor, char expected,
                     std::size_t lineNumber, const char* message) {
    if (cursor >= text.size() || text[cursor] != expected) {
        reportLexerError(message, lineNumber, cursor + 1);
    }
    ++cursor;
}

void expectDigits(std::string_view text, std::size_t& cursor,
                  std::size_t count, std::size_t lineNumber,
                  const char* message) {
    for (std::size_t i = 0; i < count; ++i) {
        if (cursor >= text.size() || !isAsciiDigit(text[cursor])) {
            reportLexerError(message, lineNumber, cursor + 1);
        }
        ++cursor;
    }
}

// 读取 EXPECT_INDEX 非空行：HSPACE* DIGIT+ HSPACE*。
void scanIndexLine(std::string_view text, const LogicalLine& line,
                   std::vector<Token>& tokens) {
    std::size_t cursor = 0;
    skipHorizontalSpaces(text, cursor);
    const std::size_t firstDigit = cursor;

    while (cursor < text.size() && isAsciiDigit(text[cursor])) {
        ++cursor;
    }
    if (cursor == firstDigit) {
        reportLexerError("expected a decimal subtitle index", line.number,
                         cursor + 1);
    }

    const std::size_t digitCount = cursor - firstDigit;
    skipHorizontalSpaces(text, cursor);
    if (cursor != text.size()) {
        reportLexerError("unexpected character in subtitle index line",
                         line.number, cursor + 1);
    }

    tokens.push_back(Token{
        TokenType::Index,
        std::string(text.substr(firstDigit, digitCount)),
        SourceLocation{line.number, firstDigit + 1}});
    tokens.push_back(makeNewline(line));
}

// 读取 TIME：HOUR(至少两位), ':', TWO, ':', TWO, ',', THREE。
TokenSpan scanTime(std::string_view text, std::size_t& cursor,
                   std::size_t lineNumber) {
    const std::size_t start = cursor;
    const std::size_t hourStart = cursor;
    while (cursor < text.size() && isAsciiDigit(text[cursor])) {
        ++cursor;
    }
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

// 读取 EXPECT_TIME 非空行：HSPACE* TIME HSPACE* '-->' HSPACE* TIME HSPACE*。
void scanTimeLine(std::string_view text, const LogicalLine& line,
                  std::vector<Token>& tokens) {
    std::size_t cursor = 0;
    skipHorizontalSpaces(text, cursor);

    const TokenSpan begin = scanTime(text, cursor, line.number);
    skipHorizontalSpaces(text, cursor);

    const std::size_t arrowOffset = cursor;
    const std::string_view arrow = "-->";
    for (const char expected : arrow) {
        if (cursor >= text.size() || text[cursor] != expected) {
            reportLexerError("expected '-->' between timestamps", line.number,
                             cursor + 1);
        }
        ++cursor;
    }
    skipHorizontalSpaces(text, cursor);

    const TokenSpan end = scanTime(text, cursor, line.number);
    skipHorizontalSpaces(text, cursor);
    if (cursor != text.size()) {
        reportLexerError("unexpected trailing characters in time line",
                         line.number, cursor + 1);
    }

    // 整行验证通过后再写入 Token，异常路径不会留下半成品。
    tokens.push_back(Token{TokenType::Time,
                           std::string(text.substr(begin.offset, begin.length)),
                           SourceLocation{line.number, begin.offset + 1}});
    tokens.push_back(Token{TokenType::Arrow, std::string(arrow),
                           SourceLocation{line.number, arrowOffset + 1}});
    tokens.push_back(Token{TokenType::Time,
                           std::string(text.substr(end.offset, end.length)),
                           SourceLocation{line.number, end.offset + 1}});
    tokens.push_back(makeNewline(line));
}

void scanTextLine(std::string_view text, const LogicalLine& line,
                  std::vector<Token>& tokens) {
    tokens.push_back(Token{TokenType::TextLine, std::string(text),
                           SourceLocation{line.number, 1}});
    tokens.push_back(makeNewline(line));
}

} // namespace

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
        const std::string_view lineText =
            text.substr(line.offset, line.length);
        const bool isEmpty = lineText.empty();

        switch (state) {
        case LexerState::ExpectIndex:
            if (isEmpty) {
                tokens.push_back(makeBlankLine(line));
            } else {
                scanIndexLine(lineText, line, tokens);
                state = LexerState::ExpectTime;
            }
            break;

        case LexerState::ExpectTime:
            if (isEmpty) {
                tokens.push_back(makeBlankLine(line));
                state = LexerState::ExpectIndex;
            } else {
                scanTimeLine(lineText, line, tokens);
                state = LexerState::ReadText;
            }
            break;

        case LexerState::ReadText:
            if (isEmpty) {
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

} // namespace srt
