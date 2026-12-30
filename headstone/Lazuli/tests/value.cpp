#include "lazuli/value.hpp"
#include <cassert>
#include <limits>
#include <cmath>
int main(){
    using namespace lazuli;
    assert(!Value{}.truthy()&&!Value(false).truthy()&&Value(0).truthy()&&Value::string("").truthy());
    auto n=parse_integer("0xFFFF_FFFF_FFFF_FFFF");assert(n.is_bigint()&&n.inspect()=="18446744073709551615");
    auto m=parse_integer("-9223372036854775808");assert(m.is_small_int()&&m.as_int()==std::numeric_limits<std::int64_t>::min());
    assert(parse_integer("077").as_int()==63&&parse_integer("0d89").as_int()==89);
    assert(Value::integer(n.as_bigint()+BigInt(1)).inspect()=="18446744073709551616");
    assert(Value::integer(n.as_bigint()+BigInt(1)).equal(Value(18446744073709551616.0)));
    assert(!n.equal(Value(18446744073709551616.0)));
    assert(Value(1).equal(Value(1.0))&&!Value(1).eql(Value(1.0)));
    assert(!Value(std::int64_t{9007199254740993LL}).equal(Value(9007199254740992.0)));
    assert(Value::string("alpha\n").inspect()=="\"alpha\\n\"");
    auto a=Value::array({Value(1),Value::string("x")});auto b=a;
    b.array_items().push_back(Value(2));assert(a.inspect()=="[1, \"x\", 2]");
    auto h=Value::hash();auto key=Value::string("foo");hash_set(h,key,a);key.mutable_string()="bar";
    assert(hash_get(h,Value::string("foo")).equal(a));assert(hash_get(h,key).is_nil());
    auto cyclic=Value::array();cyclic.array_items().push_back(cyclic);assert(cyclic.inspect()=="[[...]]");
    cyclic.array_items().clear(); // break intentional cycle in host-owned fixture
    Heap heap(16);std::weak_ptr<Object> weak;
    {
        HeapScope scope(heap);
        auto cycle=Value::array();cycle.array_items().push_back(cycle);weak=cycle.ptr();
        assert(heap.collect()==0&&!weak.expired());
    }
    assert(heap.collect()==1&&weak.expired());
    {
        HeapScope scope(heap);auto root=Value::hash(),child=Value::array();hash_set(root,Value(1),child);child.array_items().push_back(root);
        assert(heap.collect()==0);root={};child={};
    }
    assert(heap.collect()>=2);
    try{(void)parse_integer("0xF_",32);assert(false);}catch(const Error& e){assert(e.ruby_class=="SyntaxError");}
    try{(void)parse_integer("0xFFFF",8);assert(false);}catch(const Error& e){assert(e.ruby_class=="RangeError");}
}
