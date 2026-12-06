// Internal lexer, grouping, and parser interfaces for the SLEIGH companion.
//
// The frontend deliberately mirrors DomSLEIGH's lossless grouping stage:
// the lexer produces a flat token stream, `groupTokens` nests (), [], and {},
// and `parseUnits` splits the result into top-level semicolon-terminated
// declarations plus constructor/macro/with units.  Typed parsers consume the
// nested item lists without re-reading source text.
#ifndef LLSYNTH_SLEIGH_INTERNAL_HPP
#define LLSYNTH_SLEIGH_INTERNAL_HPP

#include "SleighAst.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sleigh {

enum class TokenKind {
    Identifier,
    Integer,
    String,
    Operator,
    Keyword,
    Preprocessor,
    Comment,
    End
};

struct Token {
    TokenKind kind = TokenKind::End;
    std::string text;  // decoded text: strings lose quotes, integers keep spelling
    std::string raw;   // exact source spelling
    Location location;
};

bool isKeyword(const std::string &text);
bool isOperator(const std::string &text);
const char *tokenKindName(TokenKind kind);

// Lexer.  `source` is already preprocessed.  Comments are dropped, but
// newlines remain significant only for diagnostics.
bool lex(const std::string &source, const std::string &filename,
         std::vector<Token> &out, std::string &error);

// Preprocessor.  Supports @include, @define, @undef, @ifdef, @ifndef, @if,
// @else, and @endif, with ${NAME} / $(NAME) / bare-name expansion.  Includes
// are resolved relative to `filename` and then each include path.
bool preprocess(const std::string &source, const std::string &filename,
                const std::vector<std::string> &includePaths,
                const std::map<std::string, std::string> &defines,
                std::string &out, std::string &error);
bool preprocessFile(const std::string &path,
                    const std::vector<std::string> &includePaths,
                    const std::map<std::string, std::string> &defines,
                    std::string &out, std::string &error);

struct Group;
struct Item {
    enum class Kind { Text, Group } kind = Kind::Text;
    std::string text;
    std::shared_ptr<Group> group;

    bool isText() const { return kind == Kind::Text; }
    bool isGroup() const { return kind == Kind::Group; }
};
struct Group {
    enum class Kind { Paren, Bracket, Brace } kind = Group::Kind::Paren;
    std::vector<Item> items;
};

struct Unit {
    std::vector<Item> items;
    Location location;
};

// Group the raw tokens.  On success `out` holds one Unit per top-level
// declaration/constructor-like construct and `includes` receives every
// @include target in source order.
bool parseUnits(const std::vector<Token> &tokens, std::vector<Unit> &out,
                std::vector<std::string> &includes, std::string &error);

// Flattening helpers used by every typed parser.
std::string flatten(const Item &item);
std::string flatten(const std::vector<Item> &items, const char *separator = " ");
std::vector<std::string> words(const std::vector<Item> &items);
std::shared_ptr<Group> firstGroup(const std::vector<Item> &items,
                                  Group::Kind kind);
std::vector<std::shared_ptr<Group>> allGroups(const std::vector<Item> &items,
                                              Group::Kind kind);
std::vector<std::string> groupWords(const std::shared_ptr<Group> &group,
                                    const std::string &skip = ",");

// Top-level dispatch.  Each returns true when the unit belongs to it.
bool parseDeclaration(const Unit &unit, Spec &spec, std::string &error);
bool parseAttachment(const Unit &unit, Spec &spec, std::string &error);
bool parseMacro(const Unit &unit, Spec &spec, std::string &error);
bool parseWithBlock(const Unit &unit, Spec &spec, std::string &error);
bool parseConstructor(const Unit &unit, Spec &spec, std::string &error);

// Implemented by ConstructorParser.cpp.  `header` excludes the leading
// `with` and braces; `body` is the with-block's brace item list.
bool parseWithBody(const std::string &header, const std::vector<Item> &body,
                   const Location &location, Spec &spec, std::string &error);

// Implemented by PcodeParser.cpp.
bool parsePattern(const std::vector<Item> &items, PatternPtr &out,
                  std::string &error);
bool parsePcodeBlock(const std::shared_ptr<Group> &brace,
                     std::vector<StmtPtr> &out, std::string &error);
bool parsePcodeItems(const std::vector<Item> &items,
                     std::vector<StmtPtr> &out, std::string &error);
bool parseExpression(const std::vector<Item> &items, ExprPtr &out,
                     std::string &error);

// Implemented by Serialize.cpp.
std::string toJson(const Spec &spec);
std::string tokensToJson(const std::vector<Token> &tokens);
std::string diagnosticJson(const std::string &message,
                           const Location &location);

// Implemented by Api.cpp.  These wrappers expose the parse pipeline and the
// thread-local result buffers to companion libraries in the same project.
const char *storeResult(std::string value);
const char *storeFailure(const std::string &message);
bool readInputFile(const std::string &path, std::string &out,
                   std::string &error);
bool loadSpec(const std::string &source, const std::string &filename,
              const std::vector<std::string> &includePaths,
              const std::map<std::string, std::string> &defines, Spec &spec,
              std::string &error);

// Implemented by Validator.cpp.
struct Diagnostic {
    std::string severity;  // "error", "warning", "info"
    std::string code;
    std::string message;
    Location location;
};
bool validateSpec(const Spec &spec, std::vector<Diagnostic> &diagnostics);
std::string validationToJson(const Spec &spec,
                             const std::vector<Diagnostic> &diagnostics);

// Implemented by Assembler.cpp.
struct AssembledInstruction {
    std::string table;
    std::string display;
    std::string mnemonic;
    std::string constructorSource;
    std::vector<unsigned char> bytes;
    long long offset = 0;
    std::map<std::string, long long> fields;
};
struct AssemblyResult {
    std::string input;
    std::vector<AssembledInstruction> instructions;
    std::vector<unsigned char> bytes;
};
bool assembleText(const Spec &spec, const std::string &text,
                  AssemblyResult &result, std::string &error);
std::string assemblyToJson(const AssemblyResult &result);

// Implemented by Api.cpp.
const std::string &lastError();
void setLastError(const std::string &message);
void clearLastError();

} // namespace sleigh

#endif // LLSYNTH_SLEIGH_INTERNAL_HPP
