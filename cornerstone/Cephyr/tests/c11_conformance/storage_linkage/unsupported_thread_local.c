/* C11 6.7.1p1 and 6.2.4p4: _Thread_local objects have thread storage duration.
 * Cephyr documents this as unsupported; the driver must reject it explicitly
 * rather than miscompile. */
_Thread_local int t;

int main(void) {
    return t;
}
