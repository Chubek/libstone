#!/usr/bin/env python3
"""Compile independently checked source on real C11 and C++17 compilers."""
from pathlib import Path
import tempfile
import subprocess
import sys
import shutil
import os
builder=sys.argv[1]
harness=r'''
#include <stdint.h>
#include <assert.h>
#ifdef __cplusplus
extern "C" uint64_t proofgen_entry(uint64_t,uint64_t,uint64_t);
#else
extern uint64_t proofgen_entry(uint64_t,uint64_t,uint64_t);
#endif
int main(void){
    uint64_t a=UINT64_C(0xd00df00dcafef00d), b=1;
    for(unsigned i=0;i<4096;++i){
        a=a*UINT64_C(6364136223846793005)+1;
        b=b*UINT64_C(2862933555777941757)+3037000493;
        assert(proofgen_entry(a,b,~b)==((a*b)^(a>>31)));
    }
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    subprocess.run([builder,d],check=True)
    for lang,env,default,standard in (("c","CC","cc","c11"),("cpp","CXX","c++","c++17")):
        compiler=shutil.which(os.environ.get(env,default))
        if not compiler:
            raise RuntimeError(f"missing compiler {lang}")
        main=p/f"main.{lang}";main.write_text(harness)
        exe=p/f"run-{lang}"
        subprocess.run([compiler,f"-std={standard}","-Wall","-Wextra","-Wpedantic","-Werror",
                        "-fsanitize=undefined","-fno-sanitize-recover=all",
                        str(main),str(p/f"word.{lang}"),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        print(f"checked {lang}: 4096 differential executions")
