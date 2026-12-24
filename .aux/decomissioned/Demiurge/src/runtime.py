import ctypes


def execute_module(dispatch):
    lib = ctypes.CDLL(os.environ.get("LDEMIURGE", RUNTIME))
    lib.demiurge_error.restype = ctypes.c_char_p
    callback = ctypes.CFUNCTYPE(ctypes.c_int64, ctypes.POINTER(ctypes.c_int64), ctypes.c_size_t)
    lib.demiurge_execute.argtypes = [ctypes.c_char_p, callback]
    errors = []

    @callback
    def host(args, count):
        try:
            return dispatch(*args[:count])
        except BaseException as exc:
            errors.append(exc)
            return -1

    status = lib.demiurge_execute(MODULE.encode("ascii"), host)
    if errors:
        raise errors[0]
    if status:
        raise ValueError(lib.demiurge_error().decode())
