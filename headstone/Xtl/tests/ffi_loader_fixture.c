#ifdef _WIN32
__declspec(dllexport)
#endif
int xtl_loader_fixture_add(int a, int b) {
    return a + b;
}
