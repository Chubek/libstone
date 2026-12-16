#include <cstdio>
#include <cstring>

extern "C" {
void *Xtl_DynaloOpen(const char *, char *, unsigned long);
void *Xtl_DynaloSymbol(void *, const char *, char *, unsigned long);
void Xtl_DynaloClose(void *);
}

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #expr); return 1; \
} } while (0)

int main(int argc, char **argv) {
    CHECK(argc == 2);
    char err[512] = {};
    CHECK(!Xtl_DynaloOpen("", err, sizeof(err)));
    CHECK(err[0]);
    err[0] = '\0';
    CHECK(!Xtl_DynaloOpen("/xtl-no-such-loader-test/library", err, sizeof(err)));
    CHECK(err[0]);
    char tiny[2] = {'x', 'x'};
    CHECK(!Xtl_DynaloOpen("/xtl-no-such-loader-test/library", tiny, sizeof(tiny)));
    CHECK(tiny[1] == '\0');
    CHECK(!Xtl_DynaloSymbol(nullptr, "anything", err, sizeof(err)));
    Xtl_DynaloClose(nullptr);

    void *first = Xtl_DynaloOpen(argv[1], err, sizeof(err));
    void *second = Xtl_DynaloOpen(argv[1], err, sizeof(err));
    CHECK(first && second);
    CHECK(!Xtl_DynaloSymbol(first, nullptr, err, sizeof(err)));
    err[0] = '\0';
    CHECK(!Xtl_DynaloSymbol(first, "xtl_missing_symbol_123456", err, sizeof(err)));
    CHECK(err[0]);
    auto add = reinterpret_cast<int (*)(int, int)>(
        Xtl_DynaloSymbol(first, "xtl_loader_fixture_add", err, sizeof(err)));
    CHECK(add && add(19, 23) == 42);
    Xtl_DynaloClose(first);
    add = reinterpret_cast<int (*)(int, int)>(
        Xtl_DynaloSymbol(second, "xtl_loader_fixture_add", err, sizeof(err)));
    CHECK(add && add(2, 3) == 5);
    Xtl_DynaloClose(second);
    void *again = Xtl_DynaloOpen(argv[1], err, sizeof(err));
    CHECK(again);
    CHECK(Xtl_DynaloSymbol(again, "xtl_loader_fixture_add", err, sizeof(err)));
    Xtl_DynaloClose(again);
    return 0;
}
