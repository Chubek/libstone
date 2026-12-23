%module Chomsky3

%{
#include <string.h>
#include "chomsky3/chomsky3.h"
%}

/* Deliberately expose only the ownership-safe parser facade, not raw pointers,
 * input buffers, or match structures whose storage belongs to the caller. */
%include <stdint.i>
%include <exception.i>

/* Both underlying parser functions require NUL-terminated text. Reject
 * embedded NULs rather than silently truncating, and never pass NULL. */
%typemap(in) const char *pattern, const char *input, const char *name {
    Py_ssize_t length;
    if (!PyUnicode_Check($input)) {
        SWIG_exception_fail(SWIG_TypeError, "expected a string");
    }
    $1 = ($1_ltype)PyUnicode_AsUTF8AndSize($input, &length);
    if (!$1) SWIG_fail;
    if (memchr($1, '\0', (size_t)length)) {
        SWIG_exception_fail(SWIG_ValueError, "embedded NUL is not supported");
    }
}

%rename(Parser) chomsky3_parser;
%exception chomsky3_parser::chomsky3_parser {
    $action
    if (!result) {
        SWIG_exception(SWIG_ValueError, "could not compile pattern");
    }
}

typedef struct chomsky3_parser {
    %extend {
        chomsky3_parser(const char *pattern) {
            return chomsky3_parser_new(pattern, NULL);
        }
        ~chomsky3_parser() {
            chomsky3_parser_free($self);
        }
        bool matches(const char *input) {
            return chomsky3_parse($self, input, strlen(input)) == 0;
        }
        const char *error_message() {
            return chomsky3_error_message($self);
        }
    }
} chomsky3_parser;

const char *chomsky3_version(void);
bool chomsky3_jit_available(void);
const char *chomsky3_unicode_name(uint32_t codepoint);
uint32_t chomsky3_unicode_codepoint(const char *name);
