#include <moonpie/papermoon/pass_manager.hpp>
#include <moonpie/papermoon/semantic_analysis.hpp>
#include <moonpie/parser/pegtl_parser.hpp>
#include <moonpie/static_tree/ast.hpp>
#include <cassert>
#include <memory>
#include <string>
#include <vector>

namespace {

struct RecordPass final : moonpie::papermoon::PaperMoonPass {
    explicit RecordPass(std::vector<std::string>& sink, std::string pass_name)
        : calls(sink), name_value(std::move(pass_name)) {}

    void run(moonpie::ASTNode*) override {
        calls.push_back(name_value);
    }

    const char* name() const override {
        return name_value.c_str();
    }

    std::vector<std::string>& calls;
    std::string name_value;
};

} // namespace

int main() {
    {
        auto ast = moonpie::parser::parse("local answer = 42");
        moonpie::papermoon::SemanticAnalyzer analyzer;
        analyzer.analyze(*ast);
        assert(analyzer.ok());
        assert(analyzer.symbols().contains("answer"));
    }

    {
        auto ast = moonpie::parser::parse("local first = second");
        moonpie::papermoon::SemanticAnalyzer analyzer;
        analyzer.analyze(*ast);
        assert(!analyzer.ok());
        assert(!analyzer.diagnostics().empty());
    }

    {
        auto ast = moonpie::parser::parse("local first = 1\nlocal first = 2");
        moonpie::papermoon::SemanticAnalyzer analyzer;
        analyzer.analyze(*ast);
        assert(!analyzer.ok());
        assert(analyzer.diagnostics().size() == 1);
    }

    {
        std::vector<std::string> calls;
        moonpie::papermoon::PassManager manager;
        manager.register_pass(std::make_unique<RecordPass>(calls, "later"), 20);
        manager.register_pass(std::make_unique<RecordPass>(calls, "earlier"), 10);

        auto ast = moonpie::parser::parse("local ordered = 1");
        manager.run_passes(ast.get());

        assert(calls.size() == 2);
        assert(calls[0] == "earlier");
        assert(calls[1] == "later");
    }

    {
        auto ast = moonpie::parser::parse("local folded = \"42\"");
        moonpie::papermoon::PassManager manager;
        manager.register_pass(std::make_unique<moonpie::papermoon::ConstantFoldPass>(), 0);
        manager.run_passes(ast.get());

        auto* local = static_cast<moonpie::LocalDeclarationNode*>(ast->children.front().get());
        assert(local->initializer->type == moonpie::NodeType::NumberLiteral);
        auto* folded = static_cast<moonpie::NumberLiteralNode*>(local->initializer);
        assert(folded->value == 42.0);
    }

    return 0;
}
