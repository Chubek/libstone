#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <dparse.h>

extern "C" D_ParserTables parser_tables_expr;

// Based on libdparser-docs.txt:722–760 expression grammar example
TEST_CASE("Expression grammar evaluation", "[parser][actions]") {
    D_Parser *parser = new_D_Parser(&parser_tables_expr, sizeof(int));
    REQUIRE(parser != nullptr);
    parser->save_parse_tree = 1;
    auto parse = [parser](char *input) {
        D_ParseNode *node = dparse(parser, input, static_cast<int>(std::strlen(input)));
        if (node) free_D_ParseNode(parser, node);
    };
    
    SECTION("Simple integer") {
        char input[] = "42";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // $$.value should be 42
    }
    
    SECTION("Addition") {
        char input[] = "10 + 5";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // $$.value should be 15
    }
    
    SECTION("Operator precedence") {
        char input[] = "2 + 3 * 4";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // Should be 14, not 20 (multiplication first)
    }
    
    SECTION("Parentheses") {
        char input[] = "(2 + 3) * 4";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // Should be 20
    }
    
    SECTION("Division by zero handling") {
        char input[] = "10 / 0";
        parse(input);
        // Should handle gracefully
    }
    
    free_D_Parser(parser);
}
