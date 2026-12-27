#include "shiba30.h"
#include "shiba30_semantic.h"
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("c23_firestone line ") + std::to_string(__LINE__) + ": " #x); } while (false)
static bool compile(sh_context *context,const char *source) {return sh_compile(context,source,std::strlen(source),"test.c",nullptr);}
int main() {
    auto *context = sh_new();
    try {
        CHECK(context);
        CHECK(sh_set_semantic_analysis(context,1));
        CHECK(compile(context,"enum E { first=2, second=first+1 }; constexpr int value=second; static_assert(value==3);"));
        CHECK(!compile(context,"enum E { first=2, second=first+1 }; constexpr int value=second; static_assert(value==4);"));
        CHECK(!compile(context,"int runtime; int constant=runtime;"));
        CHECK(compile(context,"int runtime; int *address=&runtime;"));
        CHECK(!compile(context,"int runtime; int array[runtime];"));
        CHECK(compile(context,"void f(int n) { int array[n]; }"));
        CHECK(compile(context,"static_assert(((unsigned _BitInt(65))1 << 64) != 0);"));
        CHECK(!compile(context,"static_assert(((unsigned _BitInt(65))1 << 64) == 0);"));
        CHECK(!compile(context,"constexpr unsigned _BitInt(65) big = ((unsigned _BitInt(65))1 << 64); static_assert(big==0);"));
        CHECK(!compile(context,"struct Only { int flexible[]; };"));
        CHECK(!compile(context,"struct NotLast { int first; int flexible[]; int last; };"));
        CHECK(compile(context,"struct Good { int count; int flexible[]; };"));
        CHECK(!compile(context,"struct Oversize { unsigned int member:999; };"));
        CHECK(!compile(context,"void *f(void *p) { return p + 1; }"));
        CHECK(!compile(context,"int scalar = {1,2};"));
        CHECK(!compile(context,"enum E { Negative=-1 }; int array[Negative];"));
        CHECK(!compile(context,"int n; alignas(n) int object;"));
        const char* invalid[] = {
            "struct S { int x; int x; };",
            "enum E { A=1, A=2 };",
            "struct S { int a; }; struct S { int b; };",
            "_Alignas(1) int x;",
            "int f(int *p){return p==42;}",
            "void f(int n){static int a[n];}",
            "struct S{float x:3;};",
            "int f(int *p){return p==1+1;}",
            "enum E { A=0 }; enum E { A=1 };",
            "void f(int n){typedef int A[n]; static A a;}"
        };
        for (auto source : invalid) {
            CHECK(!compile(context, source));
            CHECK(sh_semantic_status(context) == SH_SEMANTIC_INVALID);
        }
        const char* valid[] = {
            "struct S { int a; }; struct S { int a; };",
            "enum E { A=0,B=1 }; enum E { B=1,A=0 };",
            "_Alignas(1) _Alignas(16) int x;",
            "int f(int *p){return p==1-1;}",
            "void f(int n){static int (*p)[n];}",
            "void f(int n){static int (*p[3])[n];}"
        };
        for (auto source : valid) {
            CHECK(compile(context, source));
            CHECK(sh_semantic_status(context) == SH_SEMANTIC_CHECKED);
        }
        sh_semantic_target profile{8,16,16,32,64,32,1};
        CHECK(sh_semantic_set_target(context,&profile));
        CHECK(compile(context,"static_assert(sizeof(int)==2); static_assert(sizeof(long)==4);"));
        CHECK(!compile(context,"static_assert(sizeof(int)==4);"));
        CHECK(compile(context,"alignas(1) int x;"));
        CHECK(sh_semantic_status(context) == SH_SEMANTIC_INCOMPLETE);
        sh_semantic_alignments alignments{};
        alignments.int_alignment = 2;
        CHECK(sh_semantic_set_alignments(context,&alignments));
        CHECK(!compile(context,"alignas(1) int x;"));
        CHECK(compile(context,"alignas(2) int x;"));
        CHECK(sh_semantic_status(context)==SH_SEMANTIC_CHECKED);
        CHECK(sh_semantic_get_alignments(context,&alignments) && alignments.int_alignment==2);

        CHECK(!compile(context,"enum E { A=1 }; void f(void) { int A=1; static_assert(A); }"));
        sh_free(context);
    } catch (const std::exception &error) {std::cerr << error.what() << ": " << (context ? sh_error(context) : "no context") << '\n'; if(context) sh_free(context); return 1;}
}
