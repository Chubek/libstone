#!/usr/bin/env python3
"""Exercise emitted source with native language implementations, not the emitter."""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import os
import random

generator = pathlib.Path(sys.argv[1]).resolve()
firestone = pathlib.Path(sys.argv[2]).resolve()

def run(*args, **opts):
    subprocess.run(args, check=True, **opts)

def arithmetic_cases():
    lo, hi = -(1 << 63), (1 << 63) - 1
    boundary = (lo, lo + 1, -(1 << 62), -2, -1, 0, 1, 2, (1 << 62), hi - 1, hi)
    rng = random.Random(73846)
    pairs = [(a, b) for a in boundary for b in boundary]
    pairs.extend((rng.randint(lo, hi), rng.randint(lo, hi)) for _ in range(128))
    for a, b in pairs:
        for op, out in enumerate((a + b, a - b, a * b, -a)):
            yield a, b, op, out if lo <= out <= hi else None

def c_i64(value):
    if value == -(1 << 63):
        return "INT64_MIN"
    if value < 0:
        return f"-INT64_C({-value})"
    return f"INT64_C({value})"

with tempfile.TemporaryDirectory(prefix="henpeck-proofgen-") as directory:
    d = pathlib.Path(directory)
    for mode in ("scalar", "data", "exact", "depth", "order"):
        p = d / ("hp_" + mode + ".py")
        p.write_bytes(subprocess.check_output([generator, "python", mode]))
    run(sys.executable, "-c", """
import hp_scalar as s, hp_data as d, hp_exact as e, hp_depth as depth, hp_order as o
for n in range(16):
    for i in (-7,0,9):
        for sh in (0,1,63,64,100):
            for flag in (False,True):
                assert s.hp_entry(n,i,3,sh,flag)==(n*(n-1)//2,(-i if flag else i*2,(3<<sh)&((1<<64)-1) if sh<64 else 0))
assert d.hp_entry(("List","Cons",(7,("List","Cons",(8,("List","Nil",()))))))==20
assert e.hp_entry(1<<200)==1<<400
assert o.hp_entry((None, (1<<64)-1), True)==42
assert o.hp_entry((None, (1<<64)-1), False)==(1<<64)-4
try: depth.hp_entry()
except depth.HPResourceLimit: pass
else: raise AssertionError("excessive call depth accepted")
class FakeTag:
    def __eq__(self, _): raise AssertionError("called overloaded datatype equality")
try: d.hp_entry((FakeTag(), "Nil", ()))
except ValueError: pass
else: raise AssertionError("bad datatype tag accepted")
try: s.hp_entry(0,0,0,0,False,fuel=0)
except s.HPResourceLimit: pass
else: raise AssertionError("fuel exhausted without failure")
try: e.hp_entry(-1)
except ValueError: pass
else: raise AssertionError("invalid input accepted")
""", cwd=d)
    cc = shutil.which(os.environ.get("CC","cc"))
    warnings = ["-Wall","-Wextra","-Wpedantic","-Werror"]
    sanitizer = ["-fsanitize=undefined","-fno-sanitize-recover=all"]
    if cc:
        (d/"hp_c.h").write_bytes(subprocess.check_output([generator,"c","scalar"]))
        (d/"main.c").write_text("""
#include "hp_c.h"
#include <assert.h>
int main(void){
    hp_pair1 o;
    for(uint64_t n=0;n<16;n++)for(int64_t i=-7;i<10;i++)for(uint64_t s=0;s<70;s++){
        for(int flag=0;flag<2;flag++){
            assert(hp_entry(n,i,3,s,flag!=0,&o)==HP_OK);
            assert(o.first==n*(n-1)/2 && o.second.first==(flag?-i:i*2));
            assert(o.second.second==(s>=64?0:UINT64_C(3)<<s));
        }
    }
    o.first=29;
    assert(hp_entry(0,INT64_MIN,1,63,true,&o)==HP_OVERFLOW && o.first==29);
    assert(hp_entry(0,INT64_MIN,1,63,false,&o)==HP_OVERFLOW && o.first==29);
    assert(hp_entry(0,INT64_MAX,1,63,false,&o)==HP_OVERFLOW && o.first==29);
    assert(hp_entry_with_fuel(5,-3,1,63,false,&o,0)==HP_RESOURCE_LIMIT && o.first==29);
    assert(hp_entry(0,0,0,0,false,NULL)==HP_INVALID_ARGUMENT);
}
""")
        for mode in ("scalar", "arith", "order", "depth"):
            (d/"hp_c.h").write_bytes(subprocess.check_output([generator,"c",mode]))
            # Also compile the artifact as its own translation unit, where
            # Clang diagnoses unused static helpers.
            run(cc,"-x","c","-std=c11",*warnings,*sanitizer,"-c",str(d/"hp_c.h"),"-o",str(d/"hp_c.o"))
            if mode == "arith":
                cases = ",\n".join(
                    f"{{{c_i64(a)}, {c_i64(b)}, {op}, {c_i64(out or 0)}, {str(out is None).lower()}}}"
                    for a,b,op,out in arithmetic_cases())
                (d/"main.c").write_text("""
#include "hp_c.h"
#include <assert.h>
struct arithmetic_case { int64_t a,b; unsigned op; int64_t value; bool overflow; };
static const struct arithmetic_case cases[] = {
""" + cases + """
};
int main(void){
    for (size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        const struct arithmetic_case c=cases[i];
        int64_t out=123;
        hp_status status=hp_entry(c.a,c.b,(c.op&2)!=0,(c.op&1)!=0,0,&out);
        assert(status==(c.overflow?HP_OVERFLOW:HP_OK));
        assert(out==(c.overflow?123:c.value));
    }
}
""")
            elif mode == "order":
                (d/"main.c").write_text("""
#include "hp_c.h"
#include <assert.h>
int main(void){
    uint64_t out=0;
    assert(hp_entry((hp_pair0){0,UINT64_MAX},true,&out)==HP_OK && out==42);
    assert(hp_entry((hp_pair0){0,UINT64_MAX},false,&out)==HP_OVERFLOW && out==42);
    assert(hp_entry((hp_pair0){1,0},false,&out)==HP_INVALID_ARGUMENT && out==42);
    assert(hp_entry((hp_pair0){0,1},false,&out)==HP_OK && out==0);
}
""")
            elif mode == "depth":
                (d/"main.c").write_text("""
#include "hp_c.h"
#include <assert.h>
int main(void){
    uint64_t out=123;
    assert(hp_entry(&out)==HP_RESOURCE_LIMIT && out==123);
}
""")
            run(cc,"-std=c11",*warnings,*sanitizer,str(d/"main.c"),"-o",str(d/"main-c"))
            run(str(d/"main-c"))
        print(f"C11: scalar, strict order, call depth, and 996 signed arithmetic oracle cases ({cc})")
    else:
        print("SKIP C native compiler unavailable")
    cxx=shutil.which(os.environ.get("CXX","c++"))
    if cxx:
        bodies={
            "scalar": """
auto x=hp_entry({V::integer(hp::Int(5)),V::integer(hp::Int(-3)),V::integer(hp::Int(1)),V::integer(hp::Int(63)),V::boolean(false)});
assert((*x.fields)[0].num==hp::Int(10));assert((*(*x.fields)[1].fields)[0].num==hp::Int(-6));
assert((*(*x.fields)[1].fields)[1].num==hp::Int("9223372036854775808"));
""",
            "data": """
auto x=hp_entry({V::data("List","Cons",{V::integer(hp::Int(7)),V::data("List","Nil",{})})});
assert(x.num==hp::Int(12));
try{hp_entry({V::data("List","Cons",{})});assert(false);}catch(const std::invalid_argument&){}
""",
            "exact": """
hp::Int n("1267650600228229401496703205376");
assert(hp_entry({V::integer(n)}).num==n*n);
try{hp_entry({V::integer(n)},1000,64);assert(false);}catch(const std::runtime_error&){}
""",
            "depth": """
try{hp_entry({});assert(false);}catch(const std::runtime_error&){}
""",
            "arith": """
assert(hp_entry({V::integer(hp::Int("-9223372036854775808")),V::integer(hp::Int(-1)),
                 V::boolean(true),V::boolean(false),V::integer(hp::Int(0))}).num
       ==hp::Int("9223372036854775808"));
"""
        }
        for mode,body in bodies.items():
            (d/"hp_cpp.hpp").write_bytes(subprocess.check_output([generator,"cpp",mode]))
            (d/"main.cpp").write_text('#include "hp_cpp.hpp"\n#include <cassert>\nusing V=hp::Value;\nint main(){'+body+'}\n')
            run(cxx,"-std=c++17",*warnings,*sanitizer,"-I",str(firestone),str(d/"main.cpp"),"-o",str(d/"main-cpp"))
            run(str(d/"main-cpp"))
        print(f"C++17: exact arithmetic, closure/fold, and call depth ({cxx})")
    else:
        print("SKIP C++ compiler unavailable")
    rustc=shutil.which("rustc")
    if rustc:
        (d/"main.rs").write_bytes(subprocess.check_output([generator,"rust","scalar"])+b"""
fn main(){
   assert_eq!(hp_entry(5,-3,1,63,false),Ok((10,(-6,1u64<<63))));
   for n in 0u64..16 {
       for i in -7i64..10 {
           for s in 0u64..70 {
               for flag in [true,false] {
                   let expect=(n*n.saturating_sub(1)/2,(if flag {-i} else {i*2},if s>=64 {0} else {3u64<<s}));
                   assert_eq!(hp_entry(n,i,3,s,flag),Ok(expect));
               }
           }
       }
   }
   assert_eq!(hp_entry(0,i64::MIN,1,63,true),Err(HpError::Overflow));
   assert_eq!(hp_entry_with_fuel(5,-3,1,63,false,0),Err(HpError::ResourceLimit));
}
""")
        run(rustc,"--edition=2021","-Dwarnings",str(d/"main.rs"),"-o",str(d/"main-rust"))
        run(str(d/"main-rust"))
        cases = ",\n".join(
            f"({a}, {b}, {op}, {f'Some({out})' if out is not None else 'None'})"
            for a,b,op,out in arithmetic_cases())
        (d/"main.rs").write_text(subprocess.check_output([generator,"rust","arith"],text=True) + """
fn main(){
    let cases: &[(i64, i64, u8, Option<i64>)] = &[
""" + cases + """
    ];
    for &(a, b, op, out) in cases {
        assert_eq!(hp_entry(a,b,op&2!=0,op&1!=0,0),out.ok_or(HpError::Overflow));
    }
}
""")
        run(rustc,"--edition=2021","-Dwarnings",str(d/"main.rs"),"-o",str(d/"main-rust"))
        run(str(d/"main-rust"))
        (d/"main.rs").write_bytes(subprocess.check_output([generator,"rust","order"])+b"""
fn main(){
    assert_eq!(hp_entry(((),u64::MAX),true),Ok(42));
    assert_eq!(hp_entry(((),u64::MAX),false),Err(HpError::Overflow));
    assert_eq!(hp_entry(((),1),false),Ok(0));
}
""")
        run(rustc,"--edition=2021","-Dwarnings",str(d/"main.rs"),"-o",str(d/"main-rust"))
        run(str(d/"main-rust"))
        (d/"main.rs").write_bytes(subprocess.check_output([generator,"rust","depth"])+b"""
fn main(){
    assert_eq!(hp_entry(),Err(HpError::ResourceLimit));
}
""")
        run(rustc,"--edition=2021","-Dwarnings",str(d/"main.rs"),"-o",str(d/"main-rust"))
        run(str(d/"main-rust"))
        print(f"Rust 2021: scalar, strict order, call depth, and 996 signed arithmetic oracle cases ({rustc})")
    else:
        print("SKIP Rust compiler unavailable")
