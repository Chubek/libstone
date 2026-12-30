#include "lazuli/frontend.hpp"
#include "lazuli/native.hpp"
#include "lazuli/lazuli.hpp"
#include <cassert>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using namespace lazuli;
using native::ValueKind;
std::size_t count=0;
void expect(std::string_view source,ValueKind kind,std::int64_t value) {
    const auto node=parse(source);const auto ir=native::lower(node);const auto proof=native::verify(ir).at(ir.result);
    if(proof.kind!=kind||proof.value!=value)throw std::runtime_error("unexpected native proof: "+std::string(source));
    const auto json=native::emit_ir(ir);if(json.find("lazuli.scalar/1")==std::string::npos)throw std::runtime_error("missing typed module");
    auto vm=make_interpreter();auto result=vm->eval(source);
    bool matches=kind==ValueKind::Integer?result.is_int()&&result.as_int()==value:
       kind==ValueKind::Boolean?result.is_bool()&&result.as_bool()==(value!=0):result.is_nil();
    if(!matches)throw std::runtime_error("VM differential mismatch: "+std::string(source)+" -> "+result.inspect());
#ifdef LAZULI_WITH_MLVM
    auto artifact=native::compile(ir);if(artifact.bytes.empty()||artifact.result_kind!=kind)throw std::runtime_error("invalid MLVM artifact");
#if defined(__x86_64__) && (defined(__unix__) || defined(__APPLE__))
    if(native::execute(artifact)!=value)throw std::runtime_error("native result differs");
#endif
#endif
    ++count;
}
void reject(std::string_view source) {bool rejected=false;try{(void)native::lower(parse(source));}catch(const native::CompileError&){rejected=true;}if(!rejected)throw std::runtime_error("unexpectedly compiled "+std::string(source));}
void malformed() {
    auto ir=native::lower(parse("2+3"));ir.instructions.back().left=ir.result;bool rejected=false;
    try{(void)native::verify(ir);}catch(const native::CompileError&){rejected=true;}assert(rejected);
    ir=native::lower(parse("42"));ir.result_kind=ValueKind::Boolean;rejected=false;
    try{(void)native::verify(ir);}catch(const std::invalid_argument&){rejected=true;}assert(rejected);
    ir=native::lower(parse("true"));ir.instructions[ir.result].literal=2;rejected=false;
    try{(void)native::verify(ir);}catch(const native::CompileError&){rejected=true;}assert(rejected);
}
}
int main(int argc,char** argv){
    expect("(6 * 7) + 1 - 1",ValueKind::Integer,42);
    expect("0x20 + 0b1010",ValueKind::Integer,42);
    expect("-9223372036854775808",ValueKind::Integer,INT64_MIN);
    expect("(-9223372036854775808) % -1",ValueKind::Integer,0);
    expect("-8 / 3",ValueKind::Integer,-3);expect("-8 % 3",ValueKind::Integer,1);
    expect("8 / -3",ValueKind::Integer,-3);expect("8 % -3",ValueKind::Integer,-1);
    expect("(-8) / (-3)",ValueKind::Integer,2);expect("(-8) % (-3)",ValueKind::Integer,-2);
    expect("2 ** 10",ValueKind::Integer,1024);expect("-1 << 63",ValueKind::Integer,INT64_MIN);
    expect("(-7) >> 2",ValueKind::Integer,-2);expect("32 << -2",ValueKind::Integer,8);
    expect("~0",ValueKind::Integer,-1);expect("(6 & 3) | (5 ^ 1)",ValueKind::Integer,6);
    expect("42 == 42",ValueKind::Boolean,1);expect("42 == true",ValueKind::Boolean,0);expect("nil != false",ValueKind::Boolean,1);
    expect("false || nil",ValueKind::Nil,0);expect("0 && 42",ValueKind::Integer,42);expect("!0",ValueKind::Boolean,0);
    expect("if 0\n42\nelse\n23\nend",ValueKind::Integer,42);
    expect("a = 3\nb = 14\na *= b\na",ValueKind::Integer,42);
    expect("a=0\ni=0\nwhile i < 7\na += 6\ni += 1\nend\na",ValueKind::Integer,42);
    expect("case 7\nwhen 6\n11\nwhen 7\n42\nelse\n19\nend",ValueKind::Integer,42);
    expect("(-42).abs",ValueKind::Integer,42);expect("42.even?",ValueKind::Boolean,1);
    expect("(-8).remainder(3)",ValueKind::Integer,-2);
    expect("def times(a,b)\n a*b\nend\ntimes(6,7)",ValueKind::Integer,42);
    expect("def fact(x)\n return 1 if x<=1\n x*fact(x-1)\nend\nfact(6)",ValueKind::Integer,720);
    expect("a=3\ndef test(a)\n a=42\n a\nend\ntest(2)+a",ValueKind::Integer,45);
    // MLVM PC-relative branch fixups are exercised for both taken and not-taken
    // directions; signed comparison includes INT64_MIN and INT64_MAX.
    expect("-9223372036854775808 < 9223372036854775807",ValueKind::Boolean,1);
    expect("42 < -4",ValueKind::Boolean,0);expect("42 <= 42",ValueKind::Boolean,1);
    expect("42 > 42",ValueKind::Boolean,0);expect("42 >= 42",ValueKind::Boolean,1);
    expect("-3 <=> 8",ValueKind::Integer,-1);expect("9 <=> 2",ValueKind::Integer,1);expect("9 <=> 9",ValueKind::Integer,0);
    // Force live scalar values to exceed available registers, exercising the
    // bounded spill/recomputation path.
    std::string pressure;
    for(int i=1;i<=16;++i)pressure+="a"+std::to_string(i)+" = "+std::to_string(i)+"\n";
    for(int i=1;i<=16;++i){if(i>1)pressure+=" + ";pressure+="a"+std::to_string(i);}expect(pressure,ValueKind::Integer,136);
    reject("9223372036854775807+1");reject("(-9223372036854775808)/(-1)");reject("(-9223372036854775808)-1");reject("1/0");reject("2**-1");reject("1<<64");reject("puts(42)");reject("unknown_local");reject("1.0+2.0");reject("[1,2]");reject("while true\n1\nend");reject("def f(x=1)\nx\nend\nf(3)");reject("def f(x)\nf(x)\nend\nf(3)");
    malformed();
    std::mt19937 rng(12345);std::uniform_int_distribution<int> sample(-99,99);
    for(int i=0;i<60;++i){auto a=sample(rng),b=sample(rng);if(!b)b=1;auto sa="("+std::to_string(a)+")",sb="("+std::to_string(b)+")";
        auto q=a/b,r=a%b;if(r&&((r<0)!=(b<0))){--q;r+=b;}
        expect(sa+"+"+sb,ValueKind::Integer,a+b);expect(sa+"*"+sb,ValueKind::Integer,a*b);
        expect(sa+"/"+sb,ValueKind::Integer,q);expect(sa+"%"+sb,ValueKind::Integer,r);expect(sa+"<"+sb,ValueKind::Boolean,a<b);
    }
#ifdef LAZULI_WITH_MLVM
    if(argc==2){auto artifact=native::compile(parse("a=3\nb=14\na*b"));native::write_object(artifact,argv[1]);}
#else
    (void)argc;(void)argv;
#endif
    std::cout<<"native scalar/VM differential checks: "<<count<<"\n";
}
