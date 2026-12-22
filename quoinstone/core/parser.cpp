#include "parser.h"
#include "tokenizer.h"
#include "expander.h"
#include "../../third_party/utf8proc/utf8proc.h"

namespace quotex {

Parser::Parser(Tokenizer& tokenizer, Expander& expander)
    : tokenizer_(tokenizer), expander_(expander) {}

std::unique_ptr<AstNode> Parser::parse() {
    auto root = std::make_unique<AstNode>();
    root->kind = NodeKind::Group;
    root->text = "document";
    while (true) {
        auto node = parse_token();
        if (!node) break;
        root->children.push_back(std::move(node));
        if (tokenizer_.peek_token().cat_code == CatCode::Invalid) {
            auto tail = parse_token();
            if (!tail) break;
        }
    }
    return root;
}

std::unique_ptr<AstNode> Parser::parse_token() {
    auto token = tokenizer_.next_token();
    if (token.cat_code == CatCode::Invalid && token.char_code == 0) return nullptr;

    auto node = std::make_unique<AstNode>();
    switch (token.cat_code) {
        case CatCode::Escape:
            node->kind = NodeKind::Command;
            node->text = token.command_name;
            break;
        case CatCode::BeginGroup:
            return parse_group();
        case CatCode::EndGroup:
            node->kind = NodeKind::Group;
            node->text = "}";
            break;
        case CatCode::MathShift:
            node->kind = NodeKind::MathShift;
            node->text = "$";
            break;
        case CatCode::AlignmentTab:
            node->kind = NodeKind::AlignmentTab;
            node->text = "&";
            break;
        case CatCode::Parameter:
            node->kind = NodeKind::Parameter;
            node->text = "#";
            break;
        case CatCode::Superscript:
            node->kind = NodeKind::Superscript;
            node->text = "^";
            break;
        case CatCode::Subscript:
            node->kind = NodeKind::Subscript;
            node->text = "_";
            break;
        case CatCode::Active:
            node->kind = NodeKind::ActiveChar;
            node->text = "~";
            break;
        case CatCode::Comment:
            node->kind = NodeKind::Comment;
            node->text = "%";
            break;
        case CatCode::Space:
        case CatCode::EndOfLine:
            node->kind = NodeKind::Space;
            node->text = " ";
            break;
        default:
            node->kind = NodeKind::Character;
            utf8proc_uint8_t encoded[4];
            if (auto n = utf8proc_encode_char(static_cast<utf8proc_int32_t>(token.char_code), encoded); n > 0)
                node->text.assign(reinterpret_cast<const char*>(encoded), static_cast<size_t>(n));
            break;
    }
    return node;
}

std::unique_ptr<AstNode> Parser::parse_group() {
    auto group = std::make_unique<AstNode>();
    group->kind = NodeKind::Group;
    group->text = "group";
    while (true) {
        auto token = tokenizer_.peek_token();
        if (token.cat_code == CatCode::EndOfLine) {
            tokenizer_.next_token();
            continue;
        }
        if (token.cat_code == CatCode::Invalid) {
            break;
        }
        if (token.cat_code == CatCode::EndGroup) {
            tokenizer_.next_token();
            break;
        }
        auto child = parse_token();
        if (!child) break;
        group->children.push_back(std::move(child));
    }
    return group;
}

} // namespace quotex
