#include "Parser.h"
#include "Errors.h"

#include <cstddef>
#include <string>

namespace srt {
namespace {

const char* tokenName(TokenType type) noexcept {
    switch (type) {
        case TokenType::Index: return "INDEX";
        case TokenType::Time: return "TIME";
        case TokenType::Arrow: return "ARROW";
        case TokenType::TextLine: return "TEXT_LINE";
        case TokenType::Newline: return "NEWLINE";
        case TokenType::BlankLine: return "BLANK_LINE";
        case TokenType::EndOfFile: return "EOF";
    }
    return "UNKNOWN";
}

// Each grammar production consumes tokens from a single forward-only cursor.
class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens) : tokens_(tokens) {}

    std::vector<SubtitleNode> parseDocument() {
        std::vector<SubtitleNode> nodes;
        skipBlankLines();

        // Document ::= BLANK_LINE* [ Cue (BLANK_LINE+ Cue)* BLANK_LINE* ] EOF
        while (peek() != nullptr && !at(TokenType::EndOfFile)) {
            nodes.push_back(parseCue());

            if (peek() == nullptr || at(TokenType::EndOfFile)) {
                break;
            }
            // Between complete cues, at least one blank-line token is required.
            expect(TokenType::BlankLine);
            skipBlankLines();
        }

        expect(TokenType::EndOfFile);
        if (const Token* extra = peek()) {
            throw ParseError("Unexpected token after EOF: " +
                                 std::string(tokenName(extra->type)),
                             extra->location);
        }
        return nodes;
    }

private:
    const std::vector<Token>& tokens_;
    std::size_t position_{0};

    const Token* peek() const noexcept {
        return position_ < tokens_.size() ? &tokens_[position_] : nullptr;
    }

    bool at(TokenType type) const noexcept {
        const Token* token = peek();
        return token != nullptr && token->type == type;
    }

    const Token& expect(TokenType type) {
        const Token* token = peek();
        if (token == nullptr) {
            throw ParseError("Expected " + std::string(tokenName(type)) +
                             ", but reached the end of the token stream");
        }
        if (token->type != type) {
            throw ParseError("Expected " + std::string(tokenName(type)) +
                                 ", got " + tokenName(token->type),
                             token->location);
        }
        ++position_;
        return *token;
    }

    void skipBlankLines() noexcept {
        while (at(TokenType::BlankLine)) {
            ++position_;
        }
    }

    // Cue ::= INDEX NEWLINE TimeLine TextLines
    SubtitleNode parseCue() {
        SubtitleNode node{};
        const Token& index = expect(TokenType::Index);
        node.sid = index.value;
        node.indexLocation = index.location;
        expect(TokenType::Newline);
        parseTimeLine(node);
        node.content = parseTextLines();
        return node;
    }

    // TimeLine ::= TIME ARROW TIME NEWLINE
    void parseTimeLine(SubtitleNode& node) {
        const Token& begin = expect(TokenType::Time);
        node.beginTime = begin.value;
        node.beginLocation = begin.location;
        expect(TokenType::Arrow);

        const Token& end = expect(TokenType::Time);
        node.endTime = end.value;
        node.endLocation = end.location;
        expect(TokenType::Newline);
    }

    // TextLines ::= (TEXT_LINE NEWLINE)+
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
};

} // namespace

std::vector<SubtitleNode> parse(const std::vector<Token>& tokens) {
    return Parser(tokens).parseDocument();
}

} // namespace srt
