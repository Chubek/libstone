def execute(program):
    verify(program)
    env = {}
    for dest, op, *args in program:
        _, result, fn = ISA[op]
        values = [env[a["ref"]] if isinstance(a, dict) and set(a) == {"ref"} else a for a in args]
        env[dest] = checked(result, fn(*values))
    return env
