#include "emit.hpp"

extern "C" {
#include "synthml_ast.h"
}

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <vector>

namespace synthml {
namespace {

std::string text_of(const synthml_string_t &value)
{
    if (!value.data || value.length == 0) return std::string();
    return std::string(value.data, value.length);
}

std::string text_of(const synthml_string_opt &value)
{
    return value.has_value ? text_of(value.value) : std::string();
}

bool is_identifier(const std::string &value)
{
    if (value.empty()) return false;
    if (!(std::isalpha(static_cast<unsigned char>(value[0])) || value[0] == '_')) return false;
    for (char ch : value) {
        if (!(std::isalnum(static_cast<unsigned char>(ch)) || ch == '_')) return false;
    }
    return true;
}

std::string flatten(std::string value)
{
    for (char &ch : value) {
        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    }
    size_t begin = 0, end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin]))) begin++;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) end--;
    return value.substr(begin, end - begin);
}

std::string quote_raw(const std::string &value)
{
    return "\"" + value + "\"";
}

struct Location {
    int line = 1;
    int column = 1;
};

Location location_of(const synthml_declaration_t declaration)
{
    if (!declaration) return {};
    synthml_location_t location = nullptr;
    switch (declaration->kind) {
    case synthml_Import_kind: location = declaration->v.Import.loc; break;
    case synthml_Language_kind: location = declaration->v.Language.loc; break;
    case synthml_LanguageBlock_kind: location = declaration->v.LanguageBlock.loc; break;
    case synthml_Summary_kind: location = declaration->v.Summary.loc; break;
    case synthml_Version_kind: location = declaration->v.Version.loc; break;
    case synthml_Start_kind: location = declaration->v.Start.loc; break;
    case synthml_Option_kind: location = declaration->v.Option.loc; break;
    case synthml_Precedence_kind: location = declaration->v.Precedence.loc; break;
    case synthml_Skip_kind: location = declaration->v.Skip.loc; break;
    case synthml_Token_kind: location = declaration->v.Token.loc; break;
    case synthml_Literal_kind: location = declaration->v.Literal.loc; break;
    case synthml_State_kind: location = declaration->v.State.loc; break;
    case synthml_Symtbl_kind: location = declaration->v.Symtbl.loc; break;
    case synthml_Exception_kind: location = declaration->v.Exception.loc; break;
    case synthml_TypeAlias_kind: location = declaration->v.TypeAlias.loc; break;
    case synthml_ProductType_kind: location = declaration->v.ProductType.loc; break;
    case synthml_SumType_kind: location = declaration->v.SumType.loc; break;
    case synthml_Rule_kind: location = declaration->v.Rule.loc; break;
    case synthml_Function_kind: location = declaration->v.Function.loc; break;
    case synthml_Macro_kind: location = declaration->v.Macro.loc; break;
    case synthml_Template_kind: location = declaration->v.Template.loc; break;
    case synthml_IrBlock_kind: location = declaration->v.IrBlock.loc; break;
    case synthml_Init_kind: location = declaration->v.Init.loc; break;
    case synthml_Raw_kind: location = declaration->v.Raw.loc; break;
    case synthml_Library_kind: location = declaration->v.Library.loc; break;
    case synthml_Module_kind: location = declaration->v.Module.loc; break;
    }
    if (!location) return {};
    return {static_cast<int>(location->line), static_cast<int>(location->column)};
}

class Emitter {
public:
    Emitter(std::string file_name) : file_(std::move(file_name)) {}

    std::string run(synthml_file_t file)
    {
        if (!file) fail(nullptr, "empty syntax tree");
        bool saw_wrapper = false;
        for (size_t i = 0; i < file->declarations.length; i++) {
            synthml_declaration_t declaration = file->declarations.items[i];
            if (!declaration) continue;
            if (declaration->kind == synthml_Library_kind || declaration->kind == synthml_Module_kind) {
                if (i != 0) fail(declaration, "a library/module block must be the first declaration");
                saw_wrapper = true;
                emit_library_or_module(declaration);
            } else if (declaration->kind == synthml_LanguageBlock_kind) {
                if (saw_wrapper) fail(declaration, "a language block cannot follow a library/module block");
                emit_language_block(declaration);
            } else {
                if (saw_wrapper) fail(declaration, "declarations cannot follow a library/module block; put them inside the block");
                emit_declaration(declaration);
            }
        }
        return out_;
    }

private:
    [[noreturn]] void fail(synthml_declaration_t declaration, const std::string &message) const
    {
        Location location = location_of(declaration);
        throw EmitError{file_, location.line, location.column, message};
    }

    void ensure_newline()
    {
        if (!out_.empty() && out_.back() != '\n') out_.push_back('\n');
    }

    void write_body(const std::string &body)
    {
        if (!body.empty()) out_ += body;
        ensure_newline();
    }

    void emit_declarations(synthml_declaration_seq declarations)
    {
        for (size_t i = 0; i < declarations.length; i++) emit_declaration(declarations.items[i]);
    }

    void emit_language_block(synthml_declaration_t declaration)
    {
        out_ += ".language " + quote_raw(text_of(declaration->v.LanguageBlock.value)) + "\n";
        emit_declarations(declaration->v.LanguageBlock.declarations);
    }

    void emit_library_or_module(synthml_declaration_t declaration)
    {
        if (declaration->kind == synthml_Library_kind) {
            const std::string name = text_of(declaration->v.Library.name);
            if (name.empty()) fail(declaration, "library name cannot be empty");
            out_ += ".library " + quote_raw(name) + "\n";
            emit_declarations(declaration->v.Library.declarations);
        } else {
            const std::string name = text_of(declaration->v.Module.name);
            if (!is_identifier(name)) fail(declaration, "module name must be an identifier");
            out_ += ".module " + name + "\n";
            emit_declarations(declaration->v.Module.declarations);
        }
    }

    void emit_declaration(synthml_declaration_t declaration)
    {
        if (!declaration) return;
        switch (declaration->kind) {
        case synthml_Import_kind: {
            auto &import = declaration->v.Import;
            const std::string path = text_of(import.path);
            if (path.empty()) fail(declaration, "import path cannot be empty");
            out_ += ".import ";
            if (import.qualified) out_ += "qualified ";
            out_ += quote_raw(path);
            const std::string alias = text_of(import.alias);
            if (!alias.empty()) {
                if (!is_identifier(alias)) fail(declaration, "import alias must be an identifier");
                out_ += " as " + alias;
            }
            out_ += "\n";
            break;
        }
        case synthml_Language_kind:
            out_ += ".language " + quote_raw(text_of(declaration->v.Language.value)) + "\n";
            break;
        case synthml_Summary_kind:
            out_ += ".summary " + quote_raw(text_of(declaration->v.Summary.value)) + "\n";
            break;
        case synthml_Version_kind:
            out_ += ".version " + quote_raw(text_of(declaration->v.Version.value)) + "\n";
            break;
        case synthml_Start_kind: {
            const std::string value = text_of(declaration->v.Start.value);
            if (value.empty()) fail(declaration, "start rule cannot be empty");
            out_ += ".start " + (is_identifier(value) ? value : quote_raw(value)) + "\n";
            break;
        }
        case synthml_Option_kind: {
            const std::string name = text_of(declaration->v.Option.name);
            const std::string value = flatten(text_of(declaration->v.Option.value));
            if (!is_identifier(name)) fail(declaration, "option name must be an identifier");
            if (value.empty()) fail(declaration, "option value cannot be empty");
            out_ += ".option " + name + " = " + value + "\n";
            break;
        }
        case synthml_Precedence_kind: {
            auto &precedence = declaration->v.Precedence;
            const std::string assoc = text_of(precedence.assoc);
            if (assoc != "left" && assoc != "right" && assoc != "nonassoc")
                fail(declaration, "precedence associativity must be left, right or nonassoc");
            if (precedence.terms.length == 0) fail(declaration, "precedence requires at least one term");
            out_ += ".precedence " + assoc;
            for (size_t i = 0; i < precedence.terms.length; i++) {
                const std::string term = text_of(precedence.terms.items[i]);
                if (term.empty()) fail(declaration, "precedence term cannot be empty");
                out_ += " " + term;
            }
            out_ += "\n";
            break;
        }
        case synthml_Skip_kind: {
            const std::string pattern = text_of(declaration->v.Skip.pattern);
            out_ += ".skip /" + pattern + "/\n";
            break;
        }
        case synthml_Token_kind: {
            auto &token = declaration->v.Token;
            const std::string name = text_of(token.name);
            const std::string type = text_of(token.type);
            if (!is_identifier(name)) fail(declaration, "token name must be an identifier");
            out_ += ".token " + name;
            if (!type.empty()) out_ += ": " + type;
            out_ += " = /" + text_of(token.pattern) + "/\n";
            break;
        }
        case synthml_Literal_kind: {
            auto &literal = declaration->v.Literal;
            const std::string name = text_of(literal.name);
            if (!is_identifier(name)) fail(declaration, "literal name must be an identifier");
            out_ += ".literal " + name + " = " + quote_raw(text_of(literal.value)) + "\n";
            break;
        }
        case synthml_State_kind: {
            auto &state = declaration->v.State;
            const std::string name = text_of(state.name);
            const std::string type = text_of(state.type);
            const std::string initial = text_of(state.initial);
            if (!is_identifier(name)) fail(declaration, "state name must be an identifier");
            if (type.empty()) fail(declaration, "state requires a type");
            if (initial.empty()) fail(declaration, "state requires an initializer");
            out_ += ".state @" + name + ": " + type + " = " + initial + "\n";
            break;
        }
        case synthml_Symtbl_kind: {
            auto &table = declaration->v.Symtbl;
            const std::string name = text_of(table.name);
            const std::string type = text_of(table.type);
            if (!is_identifier(name)) fail(declaration, "symbol table name must be an identifier");
            out_ += ".symtbl #" + name;
            if (!type.empty()) out_ += ": " + type;
            out_ += "\n";
            break;
        }
        case synthml_Exception_kind: {
            auto &exception = declaration->v.Exception;
            const std::string name = text_of(exception.name);
            const std::string params = text_of(exception.params);
            if (!is_identifier(name)) fail(declaration, "exception name must be an identifier");
            out_ += ".exception !" + name;
            if (!params.empty()) out_ += "(" + params + ")";
            out_ += " " + quote_raw(text_of(exception.message)) + "\n";
            break;
        }
        case synthml_TypeAlias_kind: {
            auto &alias = declaration->v.TypeAlias;
            const std::string name = text_of(alias.name);
            const std::string type = text_of(alias.type);
            if (!is_identifier(name)) fail(declaration, "type name must be an identifier");
            out_ += ".type %" + name;
            if (!type.empty()) out_ += " = " + type;
            out_ += "\n";
            break;
        }
        case synthml_ProductType_kind: {
            auto &product = declaration->v.ProductType;
            const std::string name = text_of(product.name);
            if (!is_identifier(name)) fail(declaration, "product type name must be an identifier");
            out_ += ".prodtype %" + name + "\n";
            emit_members(product.members, declaration);
            out_ += ".end\n";
            break;
        }
        case synthml_SumType_kind: {
            auto &sum = declaration->v.SumType;
            const std::string name = text_of(sum.name);
            if (!is_identifier(name)) fail(declaration, "sum type name must be an identifier");
            out_ += ".sumtype %" + name + "\n";
            emit_members(sum.members, declaration);
            out_ += ".end\n";
            break;
        }
        case synthml_Rule_kind:
            emit_rule(declaration);
            break;
        case synthml_Function_kind: {
            auto &function = declaration->v.Function;
            const std::string name = text_of(function.name);
            std::string signature = flatten(text_of(function.signature));
            if (!is_identifier(name)) fail(declaration, "function name must be an identifier");
            if (signature.empty() || signature[0] != '(')
                fail(declaration, "function requires a signature beginning with '('");
            out_ += ".function " + name + signature + "\n";
            write_body(text_of(function.body));
            out_ += ".end\n";
            break;
        }
        case synthml_Macro_kind: {
            auto &macro = declaration->v.Macro;
            const std::string name = text_of(macro.name);
            if (!is_identifier(name)) fail(declaration, "macro name must be an identifier");
            out_ += ".macro " + name + "(" + flatten(text_of(macro.params)) + ")\n";
            write_body(text_of(macro.body));
            out_ += ".end\n";
            break;
        }
        case synthml_Template_kind: {
            auto &template_ = declaration->v.Template;
            const std::string name = text_of(template_.name);
            const std::string body = flatten(text_of(template_.body));
            if (!is_identifier(name)) fail(declaration, "template name must be an identifier");
            if (body.empty()) fail(declaration, "template body cannot be empty");
            out_ += ".template " + name + "(" + flatten(text_of(template_.params)) + ") = " + body + "\n";
            break;
        }
        case synthml_IrBlock_kind: {
            auto &ir = declaration->v.IrBlock;
            const std::string name = text_of(ir.name);
            if (!is_identifier(name)) fail(declaration, "IR name must be an identifier");
            out_ += ".ir " + name + "\n";
            for (size_t i = 0; i < ir.ops.length; i++) {
                synthml_ir_op_t op = ir.ops.items[i];
                if (!op) continue;
                const std::string op_name = text_of(op->name);
                const std::string params = text_of(op->params);
                if (!is_identifier(op_name)) fail(declaration, "IR operation name must be an identifier");
                out_ += ".op " + op_name;
                if (!params.empty()) out_ += "(" + params + ")";
                out_ += ": " + text_of(op->signature) + "\n";
            }
            out_ += ".end\n";
            break;
        }
        case synthml_Init_kind:
            out_ += ".init\n";
            write_body(text_of(declaration->v.Init.body));
            out_ += ".end\n";
            break;
        case synthml_Raw_kind:
            write_body(text_of(declaration->v.Raw.body));
            break;
        case synthml_Library_kind:
        case synthml_Module_kind:
            emit_library_or_module(declaration);
            break;
        case synthml_LanguageBlock_kind:
            emit_language_block(declaration);
            break;
        }
    }

    void emit_members(synthml_member_seq members, synthml_declaration_t owner)
    {
        if (members.length == 0) return;
        for (size_t i = 0; i < members.length; i++) {
            synthml_member_t member = members.items[i];
            if (!member) continue;
            const std::string name = text_of(member->name);
            const std::string type = text_of(member->type);
            if (!is_identifier(name)) fail(owner, "type member name must be an identifier");
            if (type.empty()) fail(owner, "type member requires a type");
            out_ += "    " + name + ": " + type + "\n";
        }
    }

    void emit_rule(synthml_declaration_t declaration)
    {
        auto &rule = declaration->v.Rule;
        const std::string name = text_of(rule.name);
        if (!is_identifier(name)) fail(declaration, "rule name must be an identifier");
        if (rule.facets.length == 0) fail(declaration, "rule requires at least one facet");
        out_ += ".rule " + name + "\n";
        std::vector<std::string> seen;
        for (size_t i = 0; i < rule.facets.length; i++) {
            synthml_facet_t facet = rule.facets.items[i];
            if (!facet) continue;
            const std::string facet_name = text_of(facet->name);
            const std::string body = text_of(facet->body);
            if (facet_name != "syntax" && facet_name != "semantics" && facet_name != "lower" &&
                facet_name != "analyze" && facet_name != "emit")
                fail(declaration, "unknown rule facet '" + facet_name + "'");
            if (std::find(seen.begin(), seen.end(), facet_name) != seen.end())
                fail(declaration, "duplicate rule facet '" + facet_name + "'");
            seen.push_back(facet_name);
            if (facet_name == "syntax") {
                if (body.empty()) fail(declaration, "syntax facet cannot be empty");
                if (body.find('\n') != std::string::npos || body.find('\r') != std::string::npos)
                    fail(declaration, "syntax facet must be a single line");
                out_ += "'syntax: " + body + "\n";
            } else {
                out_ += "'" + facet_name + ":";
                if (body.empty()) {
                    out_ += "\n";
                } else if (body[0] == '\n') {
                    out_ += body;
                    ensure_newline();
                } else {
                    out_ += "\n";
                    write_body(body);
                }
            }
        }
        out_ += ".end\n";
    }

    std::string file_;
    std::string out_;
};

} // namespace

std::string emit_llsynth(void *file, const std::string &file_name)
{
    Emitter emitter(file_name);
    return emitter.run(static_cast<synthml_file_t>(file));
}

} // namespace synthml
