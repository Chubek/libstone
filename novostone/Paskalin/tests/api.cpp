#include "paskalin.hpp"
#include <atomic>
#include <iostream>
#include <stdexcept>
using namespace pask;
using namespace std;
static int checks;
static void check(bool b, string msg) {
    ++checks;
    if (!b)
        throw runtime_error(msg);
}
static Program compile(string s) {
    auto p = Program::parse(s);
    p.verify();
    return p;
}
static string run(string body, string type = "integer") {
    auto p = compile("graph Main {" + body + " output y : " + type + "; r -> y; }");
    return p.run("", {}).at("y").show();
}
static void reject(string s, string expected) {
    try {
        auto p = compile("graph Bad {" + s + "}");
        p.run("", {});
    } catch (const exception &e) {
        check(string(e.what()).find(expected) != string::npos, e.what());
        return;
    }
    throw runtime_error("accepted invalid graph: " + s);
}
static void rejectAtVerify(string s, string expected) {
    auto p = Program::parse(s);
    try {
        p.verify();
    } catch (const exception &e) {
        check(string(e.what()).find(expected) != string::npos, e.what());
        return;
    }
    throw runtime_error("verified invalid graph: " + s);
}
int main() {
    try {
        auto p =
            Program::parse("graph Main { input a:i64; d:double_it; a->d; output y:i64; d->y; }");
        atomic<int> calls{0};
        p.extensions["double_it"] = {{"arg"}, {"answer"}, [&](const Node &, const Args &a) {
                                         calls++;
                                         return Results{{"answer", Value(a[0].index() * 2)}};
                                     }};
        p.verify();
        check(p.run("", {{"a", 21}}).at("y").index() == 42 && calls == 1, "extension");
        auto q = compile("graph Main{input x:i64; input y:i64; "
                         "a:add;b:sub;c:mul;{x,y}->a;{x,y}->b;{a,b}->c;output r:i64;c->r;}");
        Options o;
        o.workers = 4;
        for (long i = -8; i <= 8; i++)
            for (long j = -8; j <= 8; j++)
                check(q.run("", {{"x", i}, {"y", j}}, o).at("r").integer() == i * i - j * j,
                      "parallel arithmetic");
        auto encoded = q.encode();
        for (size_t i = 4; i < encoded.size(); ++i) {
            bool rejected = false;
            try {
                Program::load(encoded.substr(0, i));
            } catch (const exception &) {
                rejected = true;
            }
            check(rejected, "truncation");
        }
        auto m = compile("graph Main{a:trap;output x:i64;output y:i64;1->x;a->y;}");
        o.output = "x";
        check(m.run("", {}, o).at("x").index() == 1, "demand pruning");
        check(run("r : add; {1/2,1/3}->r;", "rational") == "5/6", "rational");
        check(run("r : pow; {2,100}->r;") == "1267650600228229401496703205376", "bigint");
        check(run("r : mod; {-5,3}->r;") == "1", "mod");
        check(run("r : rem; {-5,3}->r;") == "-2", "rem");
        check(run("r : rotl<u8>; {129,1}->r;") == "3", "rotation");
        check(run("r : bitrev<u8>; 1->r;") == "128", "bit reversal");
        check(run("r : select; {false,42,99}->r;") == "99", "select");
        check(run("r : reshape [shape=[2,2]]; [1,2,3,4]->r;", "matrix<i64,2,2>") == "[[1,2],[3,4]]",
              "reshape");
        check(run("r : scatter; {[1,2,3],[2,0],[4,5]}->r;", "vector<i64>") == "[5,2,4]", "scatter");
        check(run("r : gemm; {[[2]],[[3]],[[4]]}->r;", "matrix<i64,1,1>") == "[[10]]", "gemm");
        check(run("r : gemv; {[[2,3]],[1,2]}->r;", "vector<i64>") == "[8]", "gemv");
        check(run("r : softmax; [0.0,0.0]->r;", "vector<f64>") == "[0.5,0.5]", "softmax");
        check(run("d:divmod;{17,5}->d; r:add;{d.quotient,d.remainder}->r;") == "5", "named ports");
        check(run("r : bswap<u16>; 258->r;") == "513", "byte swap");
        auto it = compile("graph Inc{input x:i64;r:add;{x,1}->r;output y:i64;r->y;} graph "
                          "Main{v:iterate[graph=Inc,count=50];0->v;output n:i64;v->n;}");
        check(it.run("", {}).at("n").index() == 50, "iterate");
        auto loop = compile("graph Main{a:call[target=Main];output y:i64;a->y;}");
        Options lim;
        lim.depth = 5;
        bool caught = false;
        try {
            loop.run("", {}, lim);
        } catch (const exception &) {
            caught = true;
        }
        check(caught, "recursion");
        reject("a:identity;b:identity;a->b->a;output y:i64;a->y;", "cycle");
        reject("a:mul;1->a;output y:i64;a->y;", "missing");
        reject("a:add;1->a.lhs;2->a.lhs;output y:i64;a->y;", "multiple");
        reject("a:add;{true,1}->a;output y:i64;a->y;", "number");
        reject("a:add<u8>;{255,1}->a;output y:u8;a->y;", "overflow");
        reject("a:div;{5,0}->a;output y:i64;a->y;", "division by zero");
        reject("a:merge;{1,2}->a;output y:i64;a->y;", "merge");
        reject("a:bogus;output y:i64;a->y;", "unknown operation");
        reject("output y:i64;missing->y;", "unknown source");
        reject("output y:i64;bad:identity;1->bad;bad.nope->y;", "invalid output");
        reject("input s:state<Heap>;output a:state<Heap>;output b:state<Heap>;s->{a,b};",
               "fan-out");
        reject("output a:badtype;1->a;", "unknown type");
        const string left = "graph Left{input a:any;input b:any;output out:any;a->out;}";
        const string filter =
            " graph Main{f:filter[graph=Predicate];[]->f;output y:vector<i64>;f->y;}";
        rejectAtVerify("graph Predicate{input x:i64;output y:i64;x->y;}" + filter,
                       "filter target must return bool");
        auto dynamicFilter =
            compile("graph Predicate{input x:i64;output y:any;true->y;}"
                    " graph Main{f:filter[graph=Predicate];[1,2]->f;output y:vector<i64>;f->y;}");
        check(dynamicFilter.run("", {}).at("y").show() == "[1,2]", "dynamic filter predicate");
        const string scan = " graph Main{s:scan[graph=Left,mode=exclusive];[]->s;"
                            "output y:vector<i64>;s->y;}";
        rejectAtVerify(left + scan, "exclusive scan needs initial");
        rejectAtVerify(left + " graph Main{s:scan[graph=Left,mode=reverse];[]->s;"
                              "output y:vector<i64>;s->y;}",
                       "unknown scan mode");
        rejectAtVerify(left + " graph Main{f:fold[graph=Left,initial=1/0];"
                              "[]->f;output y:i64;f->y;}",
                       "zero denominator");
        auto emptyFold =
            compile(left + " graph Main{f:fold[graph=Left,initial=\"seed\",identity=\"fallback\"];"
                           "[]->f;output y:string;f->y;}");
        check(emptyFold.run("", {}).at("y").str() == "seed", "quoted initial seed");
        auto recordScan = compile("record Count{n:i64;}" + left +
                                  "graph Main{s:scan[graph=Left,mode=exclusive,identity={n:7}];"
                                  "[1,2]->s;output y:vector<Count>;s->y;}");
        check(recordScan.run("", {}).at("y").show() == "[{n:7},{n:7}]", "record scan seed");
        check(compile(recordScan.dump()).run("", {}).at("y").show() == "[{n:7},{n:7}]",
              "record scan seed in source dump");
        const string grad =
            " graph Main{g:grad[graph=Loss,wrt=x];1.0->g;output y:f64;g->y;}";
        rejectAtVerify("graph Loss{input x:f64;output a:f64;output b:f64;x->{a,b};}" + grad,
                       "grad target must have one output");
        rejectAtVerify("graph Loss{input x:f64;output y:i64;1->y;}" + grad,
                       "grad requires scalar floating output");
        rejectAtVerify("graph Loss{input x:vector<i64>;output y:f64;1.0->y;}" + grad,
                       "grad input must be floating");
        auto genericGrad = compile("graph Loss<T:Numeric>{input x:T;output y:T;x->y;}" + grad);
        check(genericGrad.run("", {}).at("y").real() == 1.0, "generic gradient");
        cout << checks << " API checks passed\n";
    } catch (const exception &e) {
        cerr << "test failed: " << e.what() << "\n";
        return 1;
    }
}
