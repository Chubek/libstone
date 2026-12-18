#include "paskalin.hpp"
#include <iostream>
#include <stdexcept>
using namespace pask;
using namespace std;

static string run(const string &node, const string &args) {
    auto p = Program::parse("graph Main { r:" + node + "; " + args + "->r; output y:any; r->y; }");
    p.verify();
    return p.run("Main", {}).at("y").show();
}

static void check(const string &node, const string &args, const string &expected) {
    string actual;
    try {
        actual = run(node, args);
    } catch (const exception &e) {
        throw runtime_error(node + " " + args + ": " + e.what());
    }
    if (actual != expected)
        throw runtime_error(node + " " + args + ": expected " + expected + ", got " + actual);
}

static void reject(const string &node, const string &args, const string &expected) {
    try {
        run(node, args);
    } catch (const exception &e) {
        if (string(e.what()).find(expected) != string::npos)
            return;
        throw runtime_error(node + " " + args + ": expected " + expected + ", got " + e.what());
    }
    throw runtime_error(node + " " + args + ": accepted invalid operands");
}

int main() {
    try {
        check("matmul", "{[[1,2,3],[4,5,6]],[[7,8],[9,10],[11,12]]}", "[[58,64],[139,154]]");
        check("matmul", "{[[1/2,1/3]],[[1],[1]]}", "[[5/6]]");
        check("gemm [alpha=2,beta=3]", "{[[1,2]],[[3],[4]],[[5]]}", "[[37]]");
        check("gemm", "{[[1,2]],[[3],[4]],0}", "[[11]]");
        check("gemv", "{[[1,2],[3,4]],[5,6]}", "[17,39]");
        check("einsum [expr=\" ii , -> i \"]", "{[[1,2],[3,4]],2}", "[2,8]");
        check("einsum [expr=\"ijk,ijk->k\"]", "{[[[1,2],[3,4]]],[[[5,6],[7,8]]]}", "[26,44]");
        check("contract [expr=\"i,i->\"]", "{[1,2],[3,4]}", "11");
        check("einsum [expr=\",->\"]", "{2,3}", "6");
        check("einsum [expr=\"ij,jk->ik\"]", "{[],[[1],[2]]}", "[]");
        check("matmul", "{[],[[1],[2]]}", "[]");
        check("matmul", "{[[1,2],[3,4]],[[],[]]}", "[[],[]]");
        check("gemv", "{[[],[]],[]}", "[0,0]");
        check("einsum [expr=\"i,i->\"]", "{[],[]}", "0");

        reject("matmul", "{[[1],[2,3]],[[4]]}", "ragged tensor");
        reject("matmul", "{[[1]],[[],[]]}", "einsum extent mismatch");
        reject("gemm", "{[[1],[2]],[[3]],[[4],5]}", "ragged tensor");
        reject("gemm", "{[[1],[2]],[[3]],[4,5]}", "gemm accumulator shape mismatch");
        reject("gemv", "{[[1,2]],[[3],[4]]}", "einsum rank");
        reject("einsum [expr=\"i->i\"]", "{[1,2],3}", "einsum operand count");
        reject("einsum [expr=\"i,,->i\"]", "{[1,2],3}", "einsum operand count");
        reject("einsum [expr=\"ij,->i\"]", "{[],3}", "cannot infer einsum extent for j");
        reject("einsum [expr=\"ii,->i\"]", "{[[1,2]],3}", "einsum extent mismatch");
        reject("einsum [expr=\"i,->ii\"]", "{[1,2],3}", "invalid output labels");
        reject("einsum [expr=\"1,->\"]", "{[1,2],3}", "invalid einsum label");
        reject("matmul", "{[[true]],[[]]}", "expected numeric tensor elements");

        auto p =
            Program::parse("graph Loss { input x:matrix<f64,1,2>; r:matmul; {x,[[2],[3]]}->r; "
                           "s:sum; r->s; output y:f64; s->y; } "
                           "graph Main { input x:matrix<f64,1,2>; d:grad [graph=Loss,wrt=x]; x->d; "
                           "output y:matrix<f64,1,2>; d->y; }");
        p.verify();
        if (p.run("Main", {{"x", Value::parse("[[4.0,5.0]]")}}).at("y").show() != "[[2,3]]")
            throw runtime_error("matmul tangent");
        cout << "numeric checks passed\n";
    } catch (const exception &e) {
        cerr << "test failed: " << e.what() << "\n";
        return 1;
    }
}
