import ctypes


def ccamr_call(expression, kind, arguments):
    def literal(x):
        if type(x) is str:
            return '"' + ''.join(f'\\{b:03}' for b in x.encode()) + '"'
        if type(x) is int and not -(1 << 63) <= x < (1 << 63):
            raise OverflowError("CCAMR integer outside int64")
        return json.dumps(x)

    bindings = [f"local a{i} = {literal(x)}" for i, x in enumerate(arguments)]
    checks = {"Int": "math.type(result)=='integer'", "Bool": "type(result)=='boolean'",
              "Text": "type(result)=='string'"}
    source = "\n".join([*bindings, f"local result = ({expression})",
                        f"assert({checks[kind]},'expected {kind}')", "return tostring(result)"])
    lib = ctypes.CDLL(os.environ.get("LDEMIURGE", RUNTIME))
    lib.demiurge_error.restype = ctypes.c_char_p
    lib.demiurge_script.argtypes = [ctypes.c_char_p]
    lib.demiurge_script.restype = ctypes.c_void_p
    lib.demiurge_free.argtypes = [ctypes.c_void_p]
    lib.demiurge_free.restype = None
    ptr = lib.demiurge_script(source.encode())
    if not ptr:
        raise ValueError(lib.demiurge_error().decode())
    try:
        text = ctypes.string_at(ptr).decode()
        return text if kind == "Text" else json.loads(text)
    finally:
        lib.demiurge_free(ptr)
