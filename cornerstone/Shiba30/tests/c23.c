typedef unsigned long size_t;
typedef int T;
[[nodiscard("unused")]] int (*factory(int n))(int);
enum mode : unsigned char { A, B=1, C };
struct S { unsigned a:4, b:5; int :0; union { int k; }; static_assert(true); };
constexpr unsigned _BitInt(9) x = 0b1'0000uwb;
alignas(16) _Atomic(int) total;
static_assert(sizeof(typeof_unqual(x))>=1,"ok");
auto count = 0;
const void *ptr = nullptr;
int fun(T t, ...) {
  int T=0;
  struct S s = (struct S){ .a = 1, .k = 2 };
  int z[3] = { [0]=1, [1]=2, [2]=3, };
  for(int i=0;i<3;i++) if (i) T += z[i]; else continue;
  switch(t) { case 1: [[fallthrough]]; default: break; }
  while (false) ++t;
  do { t--; } while (t);
  goto next;
  next: int v = _Generic((s.k), int: 1, default: 2);
  return t? v : (int)(T+x);
  last:
}
T outside;
