#include <stdio.h>
_Thread_local int stone_fixture_tls=37;
int stone_fixture(int x) { return x+stone_fixture_tls; }
int (*stone_fixture_pointer)(int)=stone_fixture;
int stone_fixture_print(void) { return puts("fixture"); }
