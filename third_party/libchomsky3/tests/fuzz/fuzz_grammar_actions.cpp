// AFL fuzzer for grammar action evaluation and scope handling
#include <dparse.h>
#include <string>
#include <unistd.h>

extern "C" D_ParserTables parser_tables_expr;

__AFL_FUZZ_INIT();

int main() {
    __AFL_INIT();
    const auto *data = reinterpret_cast<const char *>(__AFL_FUZZ_TESTCASE_BUF);

    while (__extension__ __AFL_LOOP(10000)) {
        int len = __AFL_FUZZ_TESTCASE_LEN;
        std::string input(data, len);

        // Test with user parse node state
        D_Parser *parser = new_D_Parser(&parser_tables_expr, sizeof(int));
        if (parser) {
            parser->save_parse_tree = 1;
            D_ParseNode *node = dparse(parser, input.data(), len);
            if (node) free_D_ParseNode(parser, node);
            free_D_Parser(parser);
        }
    }
    return 0;
}
