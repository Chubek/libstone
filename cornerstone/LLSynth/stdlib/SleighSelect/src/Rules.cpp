// Reader for the `rules` argument.
//
// The argument is a sequence of top-level forms:
//
//   (rules (rule NAME key=value ...) ...)
//   (rule NAME key=value ...)
//   (macros (macro NAME PATTERN REPLACEMENT) ...)
//   (macro NAME PATTERN REPLACEMENT)
//   (options macro-limit=64 macro-depth=512 max-rules=100000)
//
// Rule attributes are `cost`, `match` (aliases `macro`, `expand`), `emit`,
// `assembly`, `where` (repeatable), `table`, `dest`, `lenient`, and
// `encoding-bits`.  Unknown attributes and positional values are errors so a
// typo cannot silently weaken a rule.
#include "Selection.hpp"

#include <cctype>
#include <string>

namespace sleighsel {
namespace {

std::string lowerAscii(const std::string &text) {
    std::string out = text;
    for (char &character : out) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return out;
}

std::string trimmed(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string valueText(const NodePtr &value) {
    if (!value) {
        return "";
    }
    if (value->kind == NodeKind::Str) {
        return value->text;
    }
    if (value->kind == NodeKind::Op && value->kids.empty()) {
        return value->text;
    }
    return printNode(value);
}

bool truthy(const NodePtr &value) {
    if (!value) {
        return false;
    }
    if (value->kind == NodeKind::Int) {
        return value->value != 0;
    }
    const std::string text = lowerAscii(valueText(value));
    return text == "true" || text == "yes" || text == "on" || text == "1";
}

bool asInteger(const NodePtr &value, long long &out) {
    if (!value) {
        return false;
    }
    if (value->kind == NodeKind::Int) {
        out = value->value;
        return true;
    }
    return isConstantNode(value, out);
}

// Predicate shapes are validated when the rule is read so an unknown name is
// always an error even if another rule happens to win the covering.
bool validatePredicate(const NodePtr &predicate, std::string &error) {
    if (!predicate || predicate->kind != NodeKind::Op) {
        error = "where predicate must be a list such as (signed $k 12)";
        return false;
    }
    const std::string name = lowerAscii(predicate->text);
    const std::size_t arity = predicate->kids.size();
    if (name == "signed" || name == "unsigned") {
        if (arity != 2) {
            error = "(" + name + " VALUE WIDTH) expects two operands";
            return false;
        }
        return true;
    }
    if (name == "const") {
        if (arity != 1) {
            error = "(const VALUE) expects one operand";
            return false;
        }
        return true;
    }
    if (name == "not" || name == "!") {
        if (arity != 1) {
            error = "(not P) expects one operand";
            return false;
        }
        return validatePredicate(predicate->kids[0], error);
    }
    if (name == "and" || name == "&" || name == "or" || name == "|") {
        if (arity < 2) {
            error = "(" + name + " ...) expects at least two operands";
            return false;
        }
        for (const NodePtr &kid : predicate->kids) {
            if (!validatePredicate(kid, error)) {
                return false;
            }
        }
        return true;
    }
    if (name == "<" || name == "<=" || name == ">" || name == ">=" ||
        name == "==" || name == "=" || name == "!=") {
        if (arity != 2) {
            error = "(" + name + " A B) expects two operands";
            return false;
        }
        return true;
    }
    error = "unknown where predicate '" + predicate->text + "'";
    return false;
}

bool splitKey(const NodePtr &node, std::string &key, NodePtr &value) {
    if (!node || node->kind != NodeKind::Op || node->text != "@key" ||
        node->kids.size() != 2) {
        return false;
    }
    const NodePtr &nameNode = node->kids[0];
    if (!nameNode || nameNode->kind != NodeKind::Str) {
        return false;
    }
    key = lowerAscii(nameNode->text);
    value = node->kids[1];
    return true;
}

std::string formName(const NodePtr &form) {
    if (!form || form->kind != NodeKind::Op) {
        return "";
    }
    return lowerAscii(form->text);
}

bool parseRuleForm(const NodePtr &form, std::size_t order, Rule &rule,
                   std::string &error) {
    if (!form || form->kind != NodeKind::Op) {
        error = "each rule must be a list, for example (rule add-rr cost=1 ...)";
        return false;
    }
    if (form->kids.empty()) {
        error = "a rule needs a name";
        return false;
    }
    const NodePtr &nameNode = form->kids[0];
    if (nameNode->kind == NodeKind::Str) {
        rule.name = nameNode->text;
    } else if (nameNode->kind == NodeKind::Op && nameNode->kids.empty()) {
        rule.name = nameNode->text;
    } else {
        error = "rule name must be a symbol or string";
        return false;
    }
    if (rule.name.empty()) {
        error = "rule name must not be empty";
        return false;
    }
    rule.order = order;

    for (std::size_t index = 1; index < form->kids.size(); ++index) {
        const NodePtr &child = form->kids[index];
        std::string key;
        NodePtr value;
        if (!splitKey(child, key, value)) {
            error = "rule '" + rule.name +
                    "': expected key=value attributes after the name, found " +
                    printNode(child);
            return false;
        }
        if (key == "cost") {
            long long number = 0;
            if (!asInteger(value, number) || number < 0) {
                error = "rule '" + rule.name +
                        "': cost must be a non-negative integer";
                return false;
            }
            rule.cost = number;
        } else if (key == "match" || key == "macro" || key == "expand") {
            rule.pattern = value;
        } else if (key == "emit") {
            rule.emit = value;
        } else if (key == "assembly") {
            rule.assembly = valueText(value);
        } else if (key == "where") {
            std::string whereError;
            if (!validatePredicate(value, whereError)) {
                error = "rule '" + rule.name + "': " + whereError;
                return false;
            }
            rule.where.push_back(value);
        } else if (key == "table") {
            rule.table = valueText(value);
        } else if (key == "dest" || key == "destination") {
            rule.destinationVar = valueText(value);
        } else if (key == "lenient") {
            rule.lenientPlaceholders = truthy(value);
        } else if (key == "derived") {
            rule.derived = truthy(value);
        } else if (key == "encoding-bits" || key == "encoding") {
            long long number = 0;
            if (!asInteger(value, number) || number < 0) {
                error = "rule '" + rule.name +
                        "': encoding-bits must be a non-negative integer";
                return false;
            }
            rule.encodingBits = number;
        } else {
            error = "rule '" + rule.name + "': unknown attribute '" + key + "'";
            return false;
        }
    }

    if (!rule.pattern) {
        error = "rule '" + rule.name + "' needs match=(...)";
        return false;
    }
    if (!rule.emit) {
        rule.emit = makeOp("none");
    }
    return true;
}

bool parseMacroForm(const NodePtr &form, Macro &macro, std::string &error) {
    if (!form || form->kind != NodeKind::Op) {
        error = "each macro must be a list, for example (macro inc PATTERN REPLACEMENT)";
        return false;
    }
    if (form->kids.empty()) {
        error = "a macro needs a name";
        return false;
    }
    const NodePtr &nameNode = form->kids[0];
    if (nameNode->kind == NodeKind::Str) {
        macro.name = nameNode->text;
    } else if (nameNode->kind == NodeKind::Op && nameNode->kids.empty()) {
        macro.name = nameNode->text;
    } else {
        error = "macro name must be a symbol or string";
        return false;
    }
    if (macro.name.empty()) {
        error = "macro name must not be empty";
        return false;
    }

    std::vector<NodePtr> positional;
    for (std::size_t index = 1; index < form->kids.size(); ++index) {
        const NodePtr &child = form->kids[index];
        std::string key;
        NodePtr value;
        if (!splitKey(child, key, value)) {
            positional.push_back(child);
            continue;
        }
        if (key == "match" || key == "pattern") {
            macro.pattern = value;
        } else if (key == "replace" || key == "replacement" ||
                   key == "expand") {
            macro.replacement = value;
        } else {
            error = "macro '" + macro.name + "': unknown attribute '" + key +
                    "'";
            return false;
        }
    }
    if (!positional.empty()) {
        if (positional.size() != 2 || macro.pattern || macro.replacement) {
            error = "macro '" + macro.name +
                    "' expects (macro NAME PATTERN REPLACEMENT) or "
                    "match=/replace= attributes";
            return false;
        }
        macro.pattern = positional[0];
        macro.replacement = positional[1];
    }
    if (!macro.pattern || !macro.replacement) {
        error = "macro '" + macro.name + "' needs a pattern and a replacement";
        return false;
    }
    return true;
}

bool parseOptionsForm(const NodePtr &form, SelectionOptions &options,
                      std::string &error) {
    for (std::size_t index = 1; index < form->kids.size(); ++index) {
        std::string key;
        NodePtr value;
        if (!splitKey(form->kids[index], key, value)) {
            error = "options expects key=value attributes, found " +
                    printNode(form->kids[index]);
            return false;
        }
        long long number = 0;
        if (!asInteger(value, number) || number < 0) {
            error = "option '" + key + "' must be a non-negative integer";
            return false;
        }
        if (key == "macro-limit" || key == "macrolimit") {
            if (number < 1) {
                error = "macro-limit must be at least 1";
                return false;
            }
            options.macroLimit = static_cast<int>(number);
        } else if (key == "macro-depth" || key == "macrodepth") {
            if (number < 1) {
                error = "macro-depth must be at least 1";
                return false;
            }
            options.macroDepth = static_cast<int>(number);
        } else if (key == "max-rules" || key == "maxrules") {
            if (number < 1) {
                error = "max-rules must be at least 1";
                return false;
            }
            options.maxRules = static_cast<std::size_t>(number);
        } else {
            error = "unknown option '" + key + "'";
            return false;
        }
    }
    return true;
}

bool addForm(const NodePtr &form, RuleSet &out, std::size_t &order,
             std::string &error) {
    const std::string name = formName(form);
    if (name.empty()) {
        error = "top-level rule-set forms must be lists";
        return false;
    }
    if (name == "rules") {
        for (const NodePtr &child : form->kids) {
            if (formName(child) != "rule") {
                error = "(rules ...) may only contain (rule ...) forms, found " +
                        printNode(child);
                return false;
            }
            Rule rule;
            if (!parseRuleForm(child, order++, rule, error)) {
                return false;
            }
            out.rules.push_back(rule);
        }
        return true;
    }
    if (name == "rule") {
        Rule rule;
        if (!parseRuleForm(form, order++, rule, error)) {
            return false;
        }
        out.rules.push_back(rule);
        return true;
    }
    if (name == "macros") {
        for (const NodePtr &child : form->kids) {
            if (formName(child) != "macro") {
                error = "(macros ...) may only contain (macro ...) forms, "
                        "found " + printNode(child);
                return false;
            }
            Macro macro;
            if (!parseMacroForm(child, macro, error)) {
                return false;
            }
            out.macros.push_back(macro);
        }
        return true;
    }
    if (name == "macro" || name == "rewrite") {
        Macro macro;
        if (!parseMacroForm(form, macro, error)) {
            return false;
        }
        out.macros.push_back(macro);
        return true;
    }
    if (name == "options") {
        return parseOptionsForm(form, out.options, error);
    }
    error = "unknown rule-set form '" + name +
            "' (expected rules, rule, macros, macro, or options)";
    return false;
}

} // namespace

bool parseRuleSet(const std::string &text, RuleSet &out, std::string &error) {
    out = RuleSet();
    const std::string body = trimmed(text);
    if (body.empty() || body == "derive" || body == "(derive)") {
        return true;
    }
    const ParseResult parsed = parseSexpr(body);
    if (!parsed.ok) {
        error = "rules: " + parsed.error;
        return false;
    }
    std::size_t order = 0;
    for (const NodePtr &form : parsed.forms) {
        if (!addForm(form, out, order, error)) {
            return false;
        }
    }
    if (out.rules.size() > out.options.maxRules) {
        error = "rule set has " + std::to_string(out.rules.size()) +
                " rules, exceeding max-rules " +
                std::to_string(out.options.maxRules);
        return false;
    }
    return true;
}

} // namespace sleighsel
