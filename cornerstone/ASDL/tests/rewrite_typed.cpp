#include <asdl/typed_ast.hpp>
#include <stdexcept>
#include <iostream>
using namespace asdl;
namespace rw=asdl::rewrite;
int count=0;
void check(bool v){++count;if(!v)throw std::runtime_error("typed assertion failed");}
template<class F> void reject(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed);}
constexpr auto schema=R"(module Expr {
 expr = Number(int value) | Flag(bool value) | Add(expr left, expr right) | Pair(expr first, expr second) | IO(expr value) | Items(expr* values) | Opt(expr? item)
})";
constexpr auto model=R"((model
 (type integer 0) (type boolean 0) (type pair 2) (type list 1)
 (signature expr Number integer (effects))
 (signature expr Flag boolean (effects))
 (signature expr Add integer (one left integer) (one right integer) (effects))
 (signature expr Pair (pair ?a ?b) (one first ?a) (one second ?b) (effects))
 (signature expr IO integer (one value integer) (effects io))
 (signature expr Items (list ?a) (each values ?a) (effects))
 (signature expr Opt (list integer) (optional item integer) (effects))))";
constexpr auto input="(node expr Add _ (field left (node expr Number _ (field value (int 42)))) (field right (node expr Number _ (field value (int 0)))))";
constexpr auto reduced="(node expr Number integer (field value (int 42)))";
constexpr auto rules="(rules (rule (node expr Add integer (field left ?x) (field right (node expr Number integer (field value (int 0))))) ?x))";
constexpr auto dl=R"((datalog (rule (replace ?a ?left) (ast ?a expr Add integer) (field ?a left ?left) (field ?a right ?right) (ast ?right expr Number integer) (field ?right value ?v) (integer ?v 0))))";
int main(){
    TypedModel m(parse(schema),model);
    auto t=rw::parse(input);auto c=m.check(t);
    check(c.type=="integer"&&c.nodes==3&&c.pure());
    check(m.apply(t,"pattern",rules).tree==rw::parse(reduced));
    check(m.apply(t,"egraph",rules).tree==rw::parse(reduced));
    check(m.apply(t,"datalog",dl).tree==rw::parse(reduced));
    check(t==rw::parse(input));
    check(m.check(rw::parse("(node expr Pair _ (field first (node expr Number _ (field value (int 9)))) (field second (node expr Flag _ (field value (bool false)))))")).type=="pair<integer,boolean>");
    check(m.check(rw::parse("(node expr Items _ (field values (seq (node expr Number _ (field value (int 2))) (node expr Number _ (field value (int 3))))))")).type=="list<integer>");
    check(m.check(rw::parse("(node expr Opt _ (field item (nil)))")).type=="list<integer>");
    auto effect=rw::parse("(node expr IO _ (field value (node expr Number _ (field value (int 9)))))");
    check(m.check(effect).effects==std::set<std::string>{"io"});
    reject([&]{m.apply(effect,"egraph","(rules)");});
    reject([&]{m.apply(effect,"pattern","(rules (rule (node expr IO integer (field value ?x)) ?x))");});
    reject([&]{m.check(rw::parse("(node expr Number boolean (field value (int 1)))"));});
    reject([&]{m.check(rw::parse("(node expr Number _ (field value (bool true)))"));});
    reject([&]{m.check(rw::parse("(node expr Number _ (field wrong (int 1)))"));});
    reject([&]{m.check(rw::parse("(node expr Number _ (field value (int 01)))"));});
    reject([&]{m.check(rw::parse("(node expr Add _ (field left (node expr Flag _ (field value (bool true)))) (field right (node expr Number _ (field value (int 0)))))"));});
    reject([&]{m.check(rw::parse("(node expr Items _ (field values (seq)))"));});
    reject([&]{m.apply(t,"pattern","(rules (rule (node expr Add integer ?a ?b) (node expr Number boolean (field value (int 42)))))");});
    reject([&]{m.apply(t,"pattern","(rules (rule (node expr Add integer ?a ?b) (node expr Number _ (field value (int 42)))))");});
    reject([&]{TypedModel invalid(parse(schema),"(model (type integer 0) (signature expr Bad integer))");});
    reject([&]{TypedModel invalid(parse(schema),"(model (type integer 0) (signature expr Add integer (each left integer)))");});
    TypedModel payloads(parse("module Payload { payload = (string name, bool* flags, uint n, real sample) }"),
        "(model (type payload_type 0) (signature payload @product payload_type (effects)))");
    auto data=rw::parse("(node payload @product _ (field name (string x00ff)) (field flags (seq (bool false) (bool true))) (field n (int 7)) (field sample (real x3ff0000000000000)))");
    check(payloads.check(data).type=="payload_type");
    reject([&]{payloads.check(rw::parse("(node payload @product _ (field name (string x0)) (field flags (seq (bool false))) (field n (int 7)) (field sample (real x3ff0000000000000)))"));});
    reject([&]{payloads.check(rw::parse("(node payload @product _ (field name (string x)) (field flags (seq)) (field n (int -7)) (field sample (real x3ff0000000000000)))"));});
    reject([&]{payloads.check(rw::parse("(node payload @product _ (field name (string x)) (field flags (seq)) (field n (int 0)) (field sample (real x7ff0000000000000)))"));});
    std::cout<<count<<" checked typed AST assertions\n";
}
