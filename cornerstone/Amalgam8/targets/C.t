{
  "id": "C",
  "schema": 1,
  "display": "ISO C11 (header-only)",
  "paradigm": "imperative",
  "hints": [],
  "extension": ".h",
  "kind": "compiled",
  "identifier": {
    "style": "verbatim",
    "reserved": ["auto", "break", "case", "char", "const", "continue", "default", "do", "double", "else", "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long", "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct", "switch", "typedef", "union", "unsigned", "void", "volatile", "while", "_Bool", "_Alignas", "_Atomic"],
    "escape": "suffix_underscore",
    "prefix": ""
  },
  "operators": {
    "+": "+", "-": "-", "*": "*", "/": "/", "%": "%",
    "==": "==", "!=": "!=", "<": "<", ">": ">", "<=": "<=", ">=": ">=",
    "&&": "&&", "||": "||", "&": "&", "|": "|", "^": "^",
    "!": "!", "~": "~", "<<": "<<", ">>": ">>", "=": "="
  },
  "literals": {
    "true": "1",
    "false": "0",
    "null": "((void*)0)"
  },
  "types": {
    "named": {
      "void": "void", "bool": "_Bool", "char": "char", "short": "short",
      "int": "int", "long": "long", "float": "float", "double": "double",
      "size_t": "size_t", "ptrdiff_t": "ptrdiff_t",
      "int8_t": "int8_t", "int16_t": "int16_t", "int32_t": "int32_t", "int64_t": "int64_t",
      "uint8_t": "uint8_t", "uint16_t": "uint16_t", "uint32_t": "uint32_t", "uint64_t": "uint64_t"
    },
    "pointer": "{inner} *",
    "array": "{inner}[{extent}]",
    "function": "{ret} (*)({params})",
    "opaque": "{name}",
    "default": "{name}",
    "qualifiers": { "const": "const ", "volatile": "volatile " }
  },
  "format": {
    "indent": "    ",
    "statement_end": ";",
    "param_sep": ", ",
    "arg_sep": ", ",
    "field_sep": "\n",
    "case_sep": ",\n",
    "stmt_sep": "\n",
    "decl_sep": "\n",
    "comment": "//",
    "decl_prefix": "static inline ",
    "init_prefix": " = ",
    "else_kw": "else",
    "member": ".",
    "ptr_member": "->",
    "block_open": "{",
    "block_close": "}",
    "block_colon": ""
  },
  "declarations": {
    "constant": "#define {name} ({expr0})",
    "alias": "typedef {type} {name}{sep}",
    "record": "typedef struct {name} {lbrace}{nl}{fields}{nl}{rbrace} {name}{sep}",
    "enum": "typedef enum {name} {lbrace}{nl}{cases}{nl}{rbrace} {name}{sep}",
    "function": "{prefix}{ret} {signature} {body}",
    "variable": "static {type} {name}{init}{sep}",
    "external": "extern {ret} {signature}{sep}",
    "raw_c": "{raw}",
    "raw_cpp": "",
    "param": "{type} {name}",
    "field": "    {type} {name}{sep}",
    "enumerator": "    {name}{init}"
  },
  "statements": {
    "block": "{block_open}{nl}{items}{nl}{indent}{block_close}{block_colon}",
    "local": "{indent}{type} {name}{init}{sep}",
    "assign": "{indent}{expr0} = {expr1}{sep}",
    "branch": "{indent}if ({cond}) {then}{else}",
    "loop": "{indent}while ({cond}) {body}",
    "return": "{indent}return {expr0}{sep}",
    "expression": "{indent}{expr0}{sep}",
    "opaque": "{indent}{raw}"
  },
  "expressions": {
    "name": "{text}",
    "number": "{text}",
    "string": "\"{value}\"",
    "call": "{callee}({args})",
    "unary": "({op}({operand}))",
    "binary": "({lhs} {op} {rhs})",
    "field": "({target}{member}{field})",
    "ptr_field": "({target}{ptr_member}{field})",
    "index": "({target}[{index}])",
    "opaque": "({text})"
  },
  "preamble": "#ifndef AMALGAM8_{NAME}_HPP\n#define AMALGAM8_{NAME}_HPP\n",
  "postamble": "#endif /* AMALGAM8_{NAME}_HPP */\n",
  "entry": "int main(int argc, char **argv) {lbrace}{nl}{indent}return {text}(argc, argv){sep}{nl}{rbrace}\n",
  "notes": [
    "Reference target; mirrors Emitter.hpp C output for the structured subset.",
    "Functions are static inline; mutable vars are translation-unit-local (see README).",
    "AMIR arrays/functions use simplified type spellings, not full C declarators."
  ]
}
