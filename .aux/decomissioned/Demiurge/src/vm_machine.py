def execute(program):
    verify(program)
    env = {}
    codes = {name: index for index, name in enumerate(ISA, 1)}
    pc = 0

    def dispatch(code):
        nonlocal pc
        if code == -1:
            return codes[program[pc][1]] if pc < len(program) else 0
        dest, op, *args = program[pc]
        if code != codes[op]:
            raise ValueError("instruction mismatch")
        _, result, fn = ISA[op]
        values = [env[a["ref"]] if isinstance(a, dict) and set(a) == {"ref"} else a for a in args]
        env[dest] = checked(result, fn(*values))
        pc += 1
        return 0

    execute_module(dispatch)
    return env
