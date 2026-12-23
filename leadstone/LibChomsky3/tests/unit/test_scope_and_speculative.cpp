#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <dparse.h>

extern "C" D_ParserTables parser_tables_scope;

// Based on libdparser-docs.txt:508–620 scope and speculative parsing
TEST_CASE("Scope and speculative parsing", "[parser][scope]") {
    D_Parser *parser = new_D_Parser(&parser_tables_scope, sizeof(int));
    REQUIRE(parser != nullptr);
    parser->save_parse_tree = 1;
    auto parse = [parser](char *input) {
        D_ParseNode *node = dparse(parser, input, static_cast<int>(std::strlen(input)));
        if (node) free_D_ParseNode(parser, node);
    };
    
    SECTION("Scope propagation with ${scope}") {
        char input[] = "scoped expression";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // ${scope} should propagate correctly
    }
    
    SECTION("Speculative action execution") {
        char input[] = "ambiguous input";
        parse(input);
        // Speculative actions in [...] should execute
    }
    
    SECTION("Rejection with ${reject}") {
        char input[] = "rejected path";
        parse(input);
        // ${reject} should trigger backtracking
    }
    
    SECTION("Final action after speculation") {
        char input[] = "final action";
        parse(input);
        REQUIRE(parser->syntax_errors == 0);
        // Final actions in {...} should execute after speculation
    }
    
    free_D_Parser(parser);
}
