#include "Parser.h"
#include "Errors.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using srt::ParseError;
using srt::SourceLocation;
using srt::Token;
using srt::TokenType;
using Tokens = std::vector<Token>;

Token tok(TokenType type, const std::string& value = "",
          std::size_t line = 0, std::size_t column = 0) {
    return {type, value, {line, column}};
}

Token eof(std::size_t line = 0, std::size_t column = 0) {
    return tok(TokenType::EndOfFile, "", line, column);
}

Token blank(std::size_t line = 0) {
    return tok(TokenType::BlankLine, "", line, 1);
}

Tokens cue(const std::string& sid = "0",
           const std::string& begin = "00:00:01,000",
           const std::string& end = "00:00:25,000",
           const std::vector<std::string>& lines = {"Hello"},
           std::size_t line = 1) {
    Tokens tokens{
        tok(TokenType::Index, sid, line, 2),
        tok(TokenType::Newline, "\n", line, 2 + sid.size()),
        tok(TokenType::Time, begin, line + 1, 3),
        tok(TokenType::Arrow, "-->", line + 1, 4 + begin.size()),
        tok(TokenType::Time, end, line + 1, 8 + begin.size()),
        tok(TokenType::Newline, "\n", line + 1, 8 + begin.size() + end.size())
    };
    for (std::size_t i = 0; i < lines.size(); ++i) {
        tokens.push_back(tok(TokenType::TextLine, lines[i], line + 2 + i, 1));
        tokens.push_back(tok(TokenType::Newline, "\n", line + 2 + i,
                             lines[i].size() + 1));
    }
    return tokens;
}

void append(Tokens& destination, const Tokens& source) {
    destination.insert(destination.end(), source.begin(), source.end());
}

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool sameLocation(SourceLocation actual, SourceLocation expected) {
    return actual.line == expected.line && actual.column == expected.column;
}

void expectParseError(const Tokens& tokens, SourceLocation location = {}) {
    try {
        (void)srt::parse(tokens);
    } catch (const ParseError& error) {
        check(sameLocation(error.location(), location), "Incorrect error location");
        check(std::string(error.what()).size() > 0, "Missing error message");
        return;
    }
    throw std::runtime_error("Expected ParseError");
}

void testSingleCue() {
    auto tokens = cue();
    tokens.push_back(eof(4, 1));
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 1, "Expected one node");
    const auto& node = nodes.front();
    check(node.sid == "0", "Incorrect sid");
    check(node.beginTime == "00:00:01,000", "Incorrect begin timestamp");
    check(node.endTime == "00:00:25,000", "Incorrect end timestamp");
    check(node.content == "Hello", "Incorrect content");
    check(sameLocation(node.indexLocation, tokens[0].location), "Incorrect index location");
    check(sameLocation(node.beginLocation, tokens[2].location), "Incorrect begin location");
    check(sameLocation(node.endLocation, tokens[4].location), "Incorrect end location");
    std::cout << "  AST: sid=" << node.sid << ", begin=" << node.beginTime
              << ", end=" << node.endTime << ", content=" << node.content << '\n';
}

void testMultiLine() {
    const std::vector<std::string> lines{
        "  123: -->  ", "00:00:03,000 --> 00:00:04,000",
        "2026", u8"字幕文本 <i>内容</i>", " \t "
    };
    auto tokens = cue("0007", "00:00:00,001", "00:00:05,999", lines);
    tokens.push_back(eof());
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 1, "Text lines mistaken for cues");
    check(nodes[0].sid == "0007", "Leading zeros lost");
    check(nodes[0].content == "  123: -->  \n00:00:03,000 --> 00:00:04,000\n"
                              "2026\n" + std::string(u8"字幕文本 <i>内容</i>") + "\n \t ",
          "Multiline content changed");
}

void testMultipleCues() {
    Tokens tokens{blank(1), blank(2)};
    append(tokens, cue("9", "00:00:03,000", "00:00:04,000", {"First", "Line"}, 3));
    tokens.push_back(blank(7));
    tokens.push_back(blank(8));
    append(tokens, cue("1", "00:00:01,000", "00:00:02,000", {"Second"}, 9));
    tokens.push_back(blank(12));
    tokens.push_back(blank(13));
    tokens.push_back(eof(14, 1));
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 2, "Incorrect cue count");
    check(nodes[0].sid == "9" && nodes[1].sid == "1", "Cue order changed");
    check(nodes[0].content == "First\nLine" && nodes[1].content == "Second",
          "Incorrect block boundaries");
    check(sameLocation(nodes[1].indexLocation, {9, 2}), "Second cue location lost");
}

void testEmptyDocument() {
    check(srt::parse({eof(1, 1)}).empty(), "EOF must create no nodes");
    check(srt::parse({blank(1), blank(2), eof(3, 1)}).empty(),
          "Blank-only document must create no nodes");
}

void testWhitespaceOnlyText() {
    auto tokens = cue("0", "00:00:00,000", "00:00:01,000", {" \t "});
    tokens.push_back(eof());
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 1 && nodes[0].content == " \t ", "Whitespace was trimmed");
}

void testSemanticBoundary() {
    // These lexically valid values are intentionally invalid semantically.
    Tokens tokens = cue("9999999999999999999999", "00:00:65,000", "00:00:00,000");
    tokens.push_back(blank());
    append(tokens, cue("9999999999999999999999", "00:00:03,000", "00:00:01,000"));
    tokens.push_back(eof());
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 2 && nodes[0].sid == nodes[1].sid, "Parser rejected duplicate sid");
    check(nodes[0].beginTime == "00:00:65,000", "Parser changed invalid second value");
    check(nodes[1].beginTime == "00:00:03,000" && nodes[1].endTime == "00:00:01,000",
          "Parser changed reversed timestamps");
}

void testSyntheticFinalNewline() {
    // Lexer normalizes physical terminators and synthesizes the final NEWLINE.
    auto tokens = cue();
    tokens.back().location = {3, 6};
    tokens.push_back(eof(3, 6));
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == 1 && nodes[0].content == "Hello",
          "Synthetic newline should be accepted");
}

void testMissingToken(std::size_t index) {
    auto tokens = cue();
    tokens.push_back(eof(4, 1));
    tokens.erase(tokens.begin() + static_cast<Tokens::difference_type>(index));
    expectParseError(tokens, tokens[index].location);
}

void testMissingSeparator() {
    auto tokens = cue();
    append(tokens, cue("1", "00:00:02,000", "00:00:03,000", {"Next"}, 4));
    tokens.push_back(eof(7, 1));
    expectParseError(tokens, {4, 2});
}

void testUnexpectedAfterEof() {
    expectParseError({eof(1, 1), eof(1, 1)}, {1, 1});
    expectParseError({eof(1, 1), blank(2)}, {2, 1});
    auto tokens = cue();
    tokens.push_back(eof(4, 1));
    append(tokens, cue("2", "00:00:04,000", "00:00:05,000", {"Extra"}, 5));
    expectParseError(tokens, {5, 2});
}

void testTruncatedTokens() {
    const auto complete = cue();
    // Every proper prefix of a complete cue has missing grammar symbols/EOF.
    for (std::size_t size = 0; size <= complete.size(); ++size) {
        const Tokens prefix(complete.begin(),
                            complete.begin() + static_cast<Tokens::difference_type>(size));
        expectParseError(prefix);
    }
    expectParseError({blank(1), blank(2)});
}

void testEofInsideCue() {
    const auto complete = cue();
    for (std::size_t size = 1; size < complete.size(); ++size) {
        Tokens prefix(complete.begin(),
                      complete.begin() + static_cast<Tokens::difference_type>(size));
        prefix.push_back(eof(20, 3));
        expectParseError(prefix, {20, 3});
    }
}

void testNoPartialResult() {
    auto tokens = cue();
    tokens.push_back(blank(4));
    tokens.push_back(tok(TokenType::Index, "2", 5, 1));
    tokens.push_back(eof(5, 2));
    expectParseError(tokens, {5, 2});
    auto valid = cue();
    valid.push_back(eof());
    check(srt::parse(valid).size() == 1, "Failure polluted subsequent parse");
}

void testLargeDocument() {
    Tokens tokens;
    constexpr std::size_t count = 10000;
    for (std::size_t i = 0; i < count; ++i) {
        append(tokens, cue(std::to_string(i), "00:00:00,000", "00:00:01,000",
                           {"Line 1", "Line 2"}, i * 5 + 1));
        if (i + 1 < count) {
            tokens.push_back(blank(i * 5 + 5));
        }
    }
    tokens.push_back(eof());
    const auto nodes = srt::parse(tokens);
    check(nodes.size() == count, "Large document lost cues");
    check(nodes.front().sid == "0" && nodes.back().sid == "9999", "Unexpected cue order");
    check(std::all_of(nodes.begin(), nodes.end(), [](const srt::SubtitleNode& node) {
        return node.content == "Line 1\nLine 2";
    }), "Large document content mismatch");
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests{
        {"single cue and source locations", testSingleCue},
        {"multiline text with arbitrary characters", testMultiLine},
        {"multiple cues and surrounding blank lines", testMultipleCues},
        {"empty and blank-only documents", testEmptyDocument},
        {"whitespace-only text", testWhitespaceOnlyText},
        {"semantic validation belongs to member C", testSemanticBoundary},
        {"synthetic final newline", testSyntheticFinalNewline},
        {"missing INDEX", [] { testMissingToken(0); }},
        {"missing index NEWLINE", [] { testMissingToken(1); }},
        {"missing begin TIME", [] { testMissingToken(2); }},
        {"missing ARROW", [] { testMissingToken(3); }},
        {"missing end TIME", [] { testMissingToken(4); }},
        {"missing time-line NEWLINE", [] { testMissingToken(5); }},
        {"missing TEXT_LINE", [] { testMissingToken(6); }},
        {"missing text NEWLINE", [] { testMissingToken(7); }},
        {"missing cue separator", testMissingSeparator},
        {"extra tokens or repeated EOF", testUnexpectedAfterEof},
        {"truncated input or missing EOF", testTruncatedTokens},
        {"EOF inside an incomplete cue", testEofInsideCue},
        {"unexpected blank line before text", [] {
             auto tokens = cue();
             tokens.insert(tokens.begin() + 6, blank(3));
             tokens.push_back(eof());
             expectParseError(tokens, {3, 1});
         }},
        {"no partial result or shared parser state", testNoPartialResult},
        {"10000 cue document", testLargeDocument}
    };

    std::size_t failures = 0;
    for (const auto& test : tests) {
        try {
            test.second();
            std::cout << "PASS: " << test.first << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL: " << test.first << ": " << error.what() << '\n';
        } catch (...) {
            ++failures;
            std::cerr << "FAIL: " << test.first << ": unknown exception\n";
        }
    }
    std::cout << tests.size() - failures << '/' << tests.size()
              << " parser test groups passed\n";
    return failures == 0 ? 0 : 1;
}
