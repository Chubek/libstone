#include "stlc.hpp"
using namespace typus;
int main() {
    Term e("Integer",{"2"});
    Term var("Var",{"x"});
    Term id("Lambda",{"x","TInt",var});
    if (infer("Empty",Term("Apply",{id,e})).tag!="TInt") return 1;
    try { infer("Empty",Term("Plus",{e,Term("Boolean",{"True"})})); return 2; }
    catch (Failure&) { return 0; }
}
