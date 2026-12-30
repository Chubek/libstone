#include <lazuli/lazuli.hpp>
#include <cassert>

int main() {
    using namespace lazuli;
    constexpr std::string_view annotated = R"(# {!metadata}
text = '# {!not_a_directive}'
pattern = /# {!also_literal}/
payload = <<'DOC' # {!heredoc_header}
# {!heredoc_body}
DOC
=begin
# {!inside_comment}
=end
42 # {!export#answer:(first, second, "forty\ttwo")}
__END__
# {!after_end}
)";
    std::vector<Directive> directives;
    auto ast = parse(annotated, "demo.rb", {}, &directives);
    assert(directives.size() == 3 && directives.front().name == "metadata");
    assert(directives[1].name == "heredoc_header");
    const auto& declaration = directives.back();
    assert(declaration.name == "export" && declaration.target == "answer");
    assert((declaration.params == std::vector<std::string>{"first", "second"}));
    assert(declaration.value == "forty\ttwo");
    assert(annotated.substr(declaration.span.begin, declaration.span.end - declaration.span.begin)
           == R"({!export#answer:(first, second, "forty\ttwo")})");

    std::vector<std::string> seen;
    Options options;
    options.directives.add("export", [&](const Directive& directive, DirectiveContext& context) {
        seen.emplace_back(context.source_name);
        auto value = directive.value.value_or("");
        context.registry.global(directive.target,
            [value](NativeContext&, const Value&, const std::vector<Value>& args, const Value&) {
                arity(args, 0, 0);
                return Value::string(value);
            });
    });
    options.directives.add("reject", [&](const Directive&, DirectiveContext& context) {
        assert(context.registry.find_global("unpublished"));
        throw Error("directive rejected", "ArgumentError");
    });
    Session session(std::move(options));
    assert(session.eval("# {!export#answer:\"42\"}\nif", "invalid.rb").status == EvalStatus::Incomplete);
    assert(session.eval("# {!export#answer:\"42\"", "invalid.rb").status == EvalStatus::SyntaxError);
    assert(seen.empty());

    auto bytecode = compile(ast);
    bytecode.entry = bytecode.functions.size();
    try {
        session.engine().execute(bytecode, directives, "invalid-bytecode.rb");
        assert(false);
    } catch (const BytecodeError&) {
        assert(seen.empty());
    }

    auto result = session.eval(R"(# {!unknown}
# {!export#answer:'42'}
answer
)", "entry.rb");
    assert(result.ok() && result.value.as_string() == "42");
    assert(session.eval("answer").value.as_string() == "42");
    assert((seen == std::vector<std::string>{"entry.rb"}));

    result = session.eval("# {!export#unpublished}\n# {!reject}\n$directive_body = true");
    assert(result.exception_class == "ArgumentError");
    assert(session.eval("unpublished").exception_class == "NoMethodError");
    assert(session.eval("$directive_body").value.is_nil());

    assert(session.engine().evaluate_toplevel("# {!export#template_only}\n7").inspect() == "7");
    assert(session.eval("template_only").exception_class == "NoMethodError");
}
