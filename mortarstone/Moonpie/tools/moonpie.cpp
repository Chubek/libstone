#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <moonpie/moonpie.hpp>
#include <moonpie/parser/pegtl_parser.hpp>
#include <moonpie/static_tree/ast.hpp>
#include <moonpie/papermoon/semantic_analysis.hpp>
#include <moonpie/papermoon/pass_manager.hpp>
#include <moonpie/runtime/vm.hpp>
#include <moonpie/codegen/xbyak_engine.hpp>

namespace moonpie {

struct CLIOptions {
    bool interactive = false;
    bool execute_string = false;
    bool compile_only = false;
    bool show_ast = false;
    bool show_help = false;
    bool show_version = false;
    std::string script_file;
    std::string execute_code;
    std::string output_file;
    std::vector<std::string> script_args;
};

void print_version() {
    std::cout << "Moonpie 1.0.0 - Lua 5.4 AOT Compiler\n";
    std::cout << "Copyright (c) 2025 Moonpie Project\n";
}

void print_help() {
    print_version();
    std::cout << "\nUsage: moonpie [options] [script [args]]\n\n";
    std::cout << "Options:\n";
    std::cout << "  -e <code>       Execute string 'code'\n";
    std::cout << "  -i              Enter interactive mode after executing script\n";
    std::cout << "  -c              Compile to native image (requires -o)\n";
    std::cout << "  -o <file>       Output file for compiled image\n";
    std::cout << "  --ast           Show AST after parsing\n";
    std::cout << "  -v, --version   Show version information\n";
    std::cout << "  -h, --help      Show this help message\n";
    std::cout << "\nIf no script is provided, enters interactive REPL mode.\n";
}

CLIOptions parse_args(int argc, char* argv[]) {
    CLIOptions opts;
    
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        
        if (arg == "-h" || arg == "--help") {
            opts.show_help = true;
            return opts;
        } else if (arg == "-v" || arg == "--version") {
            opts.show_version = true;
            return opts;
        } else if (arg == "-i") {
            opts.interactive = true;
        } else if (arg == "-c") {
            opts.compile_only = true;
        } else if (arg == "--ast") {
            opts.show_ast = true;
        } else if (arg == "-e") {
            if (i + 1 < argc) {
                opts.execute_string = true;
                opts.execute_code = argv[++i];
            } else {
                std::cerr << "Error: -e requires an argument\n";
                std::exit(1);
            }
        } else if (arg == "-o") {
            if (i + 1 < argc) {
                opts.output_file = argv[++i];
            } else {
                std::cerr << "Error: -o requires an argument\n";
                std::exit(1);
            }
        } else if (arg[0] != '-') {
            opts.script_file = arg;
            for (int j = i + 1; j < argc; ++j) {
                opts.script_args.push_back(argv[j]);
            }
            break;
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            std::exit(1);
        }
    }
    
    return opts;
}

std::string read_file(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Cannot open file: " + path);
    }
    std::stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}

void print_ast(const ASTNode* node, int indent = 0) {
    if (!node) return;
    
    std::string prefix(indent * 2, ' ');
    std::cout << prefix << "- ";
    
    switch (node->type) {
        case NodeType::Program: std::cout << "Program"; break;
        case NodeType::LocalDeclaration: std::cout << "LocalDeclaration"; break;
        case NodeType::ExpressionStatement: std::cout << "ExpressionStatement"; break;
        case NodeType::Identifier: 
            std::cout << "Identifier (" << static_cast<const IdentifierNode*>(node)->name << ")";
            break;
        case NodeType::NumberLiteral:
            std::cout << "NumberLiteral (" << static_cast<const NumberLiteralNode*>(node)->value << ")";
            break;
        case NodeType::StringLiteral:
            std::cout << "StringLiteral (\"" << static_cast<const StringLiteralNode*>(node)->value << "\")";
            break;
        case NodeType::BooleanLiteral:
            std::cout << "BooleanLiteral (" << (static_cast<const BooleanLiteralNode*>(node)->value ? "true" : "false") << ")";
            break;
        case NodeType::NilLiteral: std::cout << "NilLiteral"; break;
        case NodeType::BinaryExpression: std::cout << "BinaryExpression"; break;
        case NodeType::UnaryExpression: std::cout << "UnaryExpression"; break;
        default: std::cout << "Node"; break;
    }
    
    std::cout << "\n";
    
    for (const auto& child : node->children) {
        print_ast(child.get(), indent + 1);
    }
}

bool execute_code(const std::string& code, bool show_ast_flag) {
    try {
        auto ast = parser::parse(code);
        
        if (!ast) {
            std::cerr << "Parse error\n";
            return false;
        }
        
        if (show_ast_flag) {
            std::cout << "AST:\n";
            print_ast(ast.get());
            std::cout << "\n";
        }
        
        papermoon::SemanticAnalyzer analyzer;
        analyzer.analyze(*ast);
        
        if (!analyzer.ok()) {
            for (const auto& diag : analyzer.diagnostics()) {
                std::cerr << "Semantic error: " << diag.message << "\n";
            }
            return false;
        }
        
        papermoon::ConstantFoldPass folding_pass;
        folding_pass.run(ast.get());
        
        runtime::LuaVM vm;
        vm.execute(*ast);
        
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return false;
    }
}

bool compile_to_native(const std::string& code, const std::string& output_path) {
    try {
        auto ast = parser::parse(code);
        
        if (!ast) {
            std::cerr << "Parse error\n";
            return false;
        }
        
        papermoon::SemanticAnalyzer analyzer;
        analyzer.analyze(*ast);
        
        if (!analyzer.ok()) {
            for (const auto& diag : analyzer.diagnostics()) {
                std::cerr << "Semantic error: " << diag.message << "\n";
            }
            return false;
        }
        
        papermoon::ConstantFoldPass folding_pass;
        folding_pass.run(ast.get());
        
        codegen::XbyakEngine engine;
        auto image = engine.compile_image(*ast);
        
        auto serialized = image.serialize();
        std::ofstream out(output_path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(serialized.data()), serialized.size());
        
        std::cout << "Compiled to: " << output_path << "\n";
        return true;
    } catch (const std::exception& e) {
        std::cerr << "Compilation error: " << e.what() << "\n";
        return false;
    }
}

void run_repl() {
    std::cout << "Moonpie 1.0.0 REPL - Lua 5.4 AOT Compiler\n";
    std::cout << "Type 'exit' or press Ctrl+D to quit\n\n";
    
    runtime::LuaVM vm;
    
    while (true) {
        std::cout << ">>> ";
        std::string input;
        
        if (!std::getline(std::cin, input)) {
            std::cout << "\n";
            break;
        }
        
        if (input == "exit" || input == "quit") {
            break;
        }
        
        if (input.empty()) {
            continue;
        }
        
        execute_code(input, false);
    }
}

} // namespace moonpie

int main(int argc, char* argv[]) {
    using namespace moonpie;
    
    auto opts = parse_args(argc, argv);
    
    if (opts.show_help) {
        print_help();
        return 0;
    }
    
    if (opts.show_version) {
        print_version();
        return 0;
    }
    
    if (opts.execute_string) {
        bool success = execute_code(opts.execute_code, opts.show_ast);
        if (!success) return 1;
    }
    
    if (!opts.script_file.empty()) {
        try {
            std::string code = read_file(opts.script_file);
            
            if (opts.compile_only) {
                if (opts.output_file.empty()) {
                    std::cerr << "Error: -c requires -o <output>\n";
                    return 1;
                }
                bool success = compile_to_native(code, opts.output_file);
                return success ? 0 : 1;
            } else {
                bool success = execute_code(code, opts.show_ast);
                if (!success) return 1;
            }
        } catch (const std::exception& e) {
            std::cerr << "Error: " << e.what() << "\n";
            return 1;
        }
    }
    
    if (opts.interactive || (opts.script_file.empty() && !opts.execute_string)) {
        run_repl();
    }
    
    return 0;
}
