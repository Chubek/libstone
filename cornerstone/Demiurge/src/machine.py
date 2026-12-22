
def verify(program):
    if not isinstance(program, list) or not program:
        raise ValueError("expected nonempty instruction array")
    types = {}
    for pc, row in enumerate(program):
        if not isinstance(row, list) or len(row) < 2:
            raise ValueError(f"instruction {pc}: expected [destination, opcode, ...]")
        dest, op, *args = row
        if not isinstance(dest, str) or not dest.isidentifier() or dest in types:
            raise ValueError(f"instruction {pc}: invalid or duplicate destination")
        if not isinstance(op, str) or op not in ISA:
            raise ValueError(f"instruction {pc}: unknown opcode {op}")
        signature, result, _ = ISA[op]
        if len(signature) != len(args):
            raise ValueError(f"instruction {pc}: wrong arity")
        for arg, expected in zip(args, signature):
            if isinstance(arg, dict) and set(arg) == {"ref"}:
                name = arg["ref"]
                if not isinstance(name, str) or types.get(name) != expected:
                    raise ValueError(f"instruction {pc}: invalid {expected} reference {name}")
            else:
                checked(expected, arg)
        types[dest] = result
    return types


def execute(program):
    verify(program)
    env = {}
    for dest, op, *args in program:
        _, result, fn = ISA[op]
        values = [env[a["ref"]] if isinstance(a, dict) and set(a) == {"ref"} else a for a in args]
        env[dest] = checked(result, fn(*values))
    return env


def main():
    parser = argparse.ArgumentParser(prog=NAME, description=DESCRIPTION)
    parser.add_argument("file", nargs="?", type=argparse.FileType("r"), default=sys.stdin)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--schema", action="store_true")
    args = parser.parse_args()
    if args.schema:
        result = {k: {"inputs": a, "result": t} for k, (a, t, _) in ISA.items()}
    else:
        result = (verify if args.check else execute)(json.load(args.file))
    print(json.dumps(result, ensure_ascii=False, allow_nan=False))
