#!/usr/bin/env python3
"""Exercise emitted source with native language implementations, not the emitter."""
import pathlib
import shutil
import subprocess
import sys
import tempfile

generator = pathlib.Path(sys.argv[1]).resolve()
firestone = pathlib.Path(sys.argv[2]).resolve()

def run(*args, **opts):
    subprocess.run(args, check=True, **opts)

with tempfile.TemporaryDirectory(prefix="henpeck-proofgen-") as directory:
    d = pathlib.Path(directory)
    for mode in ("scalar", "data", "exact"):
        p = d / ("hp_" + mode + ".py")
        p.write_bytes(subprocess.check_output([generator, "python", mode]))
    run(sys.executable, "-c", """
import hp_scalar as s, hp_data as d, hp_exact as e
for n in range(16):
    for i in (-7,0,9):
        for sh in (0,1,63,64,100):
            for flag in (False,True):
                assert s.hp_entry(n,i,3,sh,flag)==(n*(n-1)//2,(-i if flag else i*2,(3<<sh)&((1<<64)-1) if sh<64 else 0))
assert d.hp_entry(("List","Cons",(7,("List","Cons",(8,("List","Nil",()))))))==20
assert e.hp_entry(1<<200)==1<<400
try: s.hp_entry(0,0,0,0,False,fuel=0)
except s.HPResourceLimit: pass
else: raise AssertionError("fuel exhausted without failure")
try: e.hp_entry(-1)
except ValueError: pass
else: raise AssertionError("invalid input accepted")
""", cwd=d)
    cc = shutil.which("cc") or shutil.which("gcc")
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
        run(cc,"-std=c11","-Wall","-Wextra","-Wpedantic","-Werror","-fsanitize=undefined",str(d/"main.c"),"-o",str(d/"main-c"))
        run(str(d/"main-c"))
    else:
        print("SKIP C native compiler unavailable")
    cxx=shutil.which("c++") or shutil.which("g++")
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
"""
        }
        for mode,body in bodies.items():
            (d/"hp_cpp.hpp").write_bytes(subprocess.check_output([generator,"cpp",mode]))
            (d/"main.cpp").write_text('#include "hp_cpp.hpp"\n#include <cassert>\nint main(){using V=hp::Value;'+body+'}\n')
            run(cxx,"-std=c++17","-Wall","-Wextra","-Wpedantic","-Werror","-I",str(firestone),str(d/"main.cpp"),"-o",str(d/"main-cpp"))
            run(str(d/"main-cpp"))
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
        run(rustc,"--edition=2021",str(d/"main.rs"),"-o",str(d/"main-rust"))
        run(str(d/"main-rust"))
    else:
        print("SKIP Rust compiler unavailable")
