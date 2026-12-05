#include <dynamo/facet.hpp>
#include <dynamo/facet_callback.hpp>

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace dynamo;
using enum FacetCallbackStatus;

unsigned checks = 0;

void check(bool condition, std::string_view message) {
    if (!condition)
        throw std::runtime_error(std::string(message));
    ++checks;
}

Project project(std::string result, std::string_view type = "boolean", bool imports = true) {
    return {"callbacks", "graphical",
        {"control.lua", "{!Tagged#Graph:(One,Two)}\nreturn {name='callbacks',kind='graphical'}\n{!Trailer}"},
        {{"analysis", {"facet.lua", "{!Global:(Param)}\n{!dynamo_callback#Accept:(v1)}\n"
            "return {facet='analysis', ir='callbacks', form='graphical', name='decision', callback={"
            "inputs={score='integer', enabled='boolean', label='string'}, output='" + std::string(type) + "', " +
            (imports ? "imports={threshold='integer'}, entry=function(input, imports) "
                     : "entry=function(input) ") + std::move(result) + " end}}"}}}};
}

void build_reject(const Project &fixture, std::string_view expected) {
    try {
        build(fixture);
    } catch (const std::runtime_error &error) {
        check(std::string_view(error.what()).find(expected) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("expected frontend rejection: " + std::string(expected));
}

void expect(const FacetCallbackResult &result, FacetCallbackStatus status) {
    check(result.status == status, "unexpected callback status: " + std::string(to_string(result.status)) +
                                       ": " + result.detail);
    check(result.value.has_value() == (status == ok), "callback leaked a value on failure");
}

void exercise() {
    const auto model = build(project("return input.enabled and input.score >= imports.threshold and #input.label > 0"));
    const auto *facet = model.find_facet("analysis", "decision");
    check(facet != nullptr, "missing facet");
    check(model.control_directives().size() == 2, "control directives lost");
    const auto &control = model.control_directives()[0];
    check(control.name == "Tagged" && control.target == "Graph" &&
        control.params == std::vector<std::string>{"One", "Two"}, "control spelling/order changed");
    check(control.location.begin.offset == 0 && control.location.end.offset == 25 &&
        control.statement && control.statement->begin.line == 2, "control spans lost");
    check(!model.control_directives()[1].statement, "invented a trailer statement anchor");
    check(facet->directives.size() == 2 && !facet->directives[0].target &&
        facet->directives[0].params == std::vector<std::string>{"Param"}, "global directive lost");
    check(facet->directives[1].target == "Accept" && facet->directives[1].location.begin.line == 2 &&
        facet->serialized_ast.find("dynamo_callback") != std::string::npos, "callback identity lost");
    const auto *signature = facet_callback_signature(*facet);
    check(signature && signature->name == "Accept" && signature->location.begin.line == 3 &&
        signature->inputs.at("score") == FacetCallbackType::integer &&
        signature->imports.at("threshold") == FacetCallbackType::integer &&
        signature->output == FacetCallbackType::boolean, "callback signature differs from declaration");

    FacetCallbackCall request{facet_callback_protocol, "Accept",
        {{"score", std::int64_t{9}}, {"enabled", true}, {"label", std::string("demo")}},
        {{"threshold", std::int64_t{8}}}};
    FacetCallbackOptions options{.allow_imports = true};
    const auto invoke = [&](const Model &input_model, const FacetCallbackOptions &policy) {
        return invoke_facet_callback(input_model, "analysis", "decision", request, policy);
    };
    auto answer = invoke(model, options);
    expect(answer, ok);
    check(std::get<bool>(*answer.value), "comparison was not executed");
    request.inputs["score"] = std::int64_t{7};
    answer = invoke(model, options);
    expect(answer, ok);
    check(!std::get<bool>(*answer.value), "callback did not follow input");
    request.name = "accept";
    expect(invoke(model, options), not_found);
    request.name = "Accept";
    request.protocol = "dynamo.facet-callback/v2";
    expect(invoke(model, options), schema_mismatch);
    request.protocol = facet_callback_protocol;
    expect(invoke(model, {}), capability_denied);
    request.imports.clear();
    expect(invoke(model, options), schema_mismatch);
    request.imports["threshold"] = std::int64_t{8};
    request.inputs["score"] = true;
    expect(invoke(model, options), schema_mismatch);
    request.inputs["score"] = std::int64_t{7};
    request.inputs["extra"] = false;
    expect(invoke(model, options), schema_mismatch);
    request.inputs.erase("extra");
    expect(invoke(model, {.allow_imports = true, .max_steps = 0}), resource_limit);
    expect(invoke(model, {.allow_imports = true, .max_steps = 8}), resource_limit);
    expect(invoke(model, {.allow_imports = true, .max_string_bytes = 3}), resource_limit);
    std::stop_source stop;
    stop.request_stop();
    expect(invoke(model, {.allow_imports = true, .stop = stop.get_token()}), cancelled);

    expect(invoke(build(project("return true or io.open('outside')")), options), capability_denied);
    expect(invoke(build(project("while true do end; return true")), options), capability_denied);
    expect(invoke(build(project("input.score = 0; return true")), options), capability_denied);
    expect(invoke(build(project("return require('typing')")), options), capability_denied);
    expect(invoke(build(project("return input.unlisted")), options), evaluation_error);
    expect(invoke(build(project("return input.score")), options), schema_mismatch);
    request.imports.clear();
    answer = invoke(build(project("return -input.score", "integer", false)), {});
    expect(answer, ok);
    check(std::get<std::int64_t>(*answer.value) == -7, "integer callback returned wrong value");
    answer = invoke(build(project("return input.label", "string", false)), {});
    expect(answer, ok);
    check(std::get<std::string>(*answer.value) == "demo", "string callback returned wrong value");
    request.inputs["label"] = std::string(8193, 'x');
    expect(invoke(build(project("return input.label", "string", false)),
                  {.max_string_bytes = 9000}), resource_limit);

    bool legacy_refused = false;
    try {
        run_facet({model, *facet, "{}"});
    } catch (const std::runtime_error &error) {
        legacy_refused = std::string_view(error.what()).find("explicit typed invocation") != std::string_view::npos;
    }
    check(legacy_refused, "native dispatch accepted a callback-only facet");
}

void frontend() {
    auto fixture = project("return true");
    fixture.facets[0].source.text.insert(0, "{!Tagged#Foo_Bar}\n{!TAGGED#fooBar}\n");
    build_reject(fixture, "facet.lua:2:1: directive normalization collision");
    fixture = project("return true");
    fixture.facets[0].source.text.insert(0, "{!DynamoCallback#Accept:(v1)}\n");
    build_reject(fixture, "reserved directive spelling");
    fixture = project("return true");
    fixture.facets[0].source.text.insert(0, "{!dynamo_callback#Accept:(v1)}\n");
    build_reject(fixture, "duplicate dynamo_callback binding");
    fixture = project("return true");
    auto *source = &fixture.facets[0].source.text;
    source->replace(source->find("(v1)"), 4, "(v2)");
    build_reject(fixture, "expected '{!dynamo_callback#Name:(v1)}'");
    fixture = project("return true");
    source = &fixture.facets[0].source.text;
    source->replace(source->find("score='integer'"), 15, "score='integer', ['score']='boolean'");
    build_reject(fixture, "duplicate field 'score'");
    fixture = project("return true");
    fixture.facets[0].source.text.insert(0, ccamr_max_source_bytes, ' ');
    build_reject(fixture, "source byte limit exceeded");
    fixture = project("return " + std::string(80, '(') + "true" + std::string(80, ')'));
    build_reject(fixture, "nesting");
    fixture = project("return true");
    fixture.facets[0].source.text.insert(0, 9000, ';');
    build_reject(fixture, "token");
    fixture = project("return true");
    fixture.facets.resize(5, {"analysis", {"large.lua", std::string(ccamr_max_source_bytes, ' ')}});
    build_reject(fixture, "source byte limit exceeded");
    fixture = project("return true");
    fixture.facets.resize(ccamr_max_facet_sources + 1);
    build_reject(fixture, "source count limit exceeded");
}

} // namespace

int main() {
    try {
        exercise();
        frontend();
        std::cout << "PASS=" << checks << " FAIL=0\n";
    } catch (const std::exception &error) {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
