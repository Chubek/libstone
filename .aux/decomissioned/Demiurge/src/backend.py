"""Lower scheduled Demiurge instructions to standalone Python source."""
import ast
import json
from pathlib import Path
import sys

ROOT = Path(__file__).parent


def fragment(name):
    return (ROOT / (name + ".py")).read_text(encoding="utf8")


def expression(node, args):
    expr = node["expr"]
    tree = ast.parse(expr, mode="eval")
    for term in ast.walk(tree):
        if isinstance(term, ast.Name) and term.id.startswith("a") and term.id[1:].isdigit():
            if term.id not in args:
                raise ValueError(f"unbound operand {term.id} in {expr}")
    return f"(lambda {', '.join(args)}: ({expr}))"


def machine(ir, vm):
    print("ISA = {")
    for op in ir["isa"]:
        args = [f"a{i}" for i in range(len(op["inputs"]))]
        fn = expression(op, args)
        print(f"    {op['name']!r}: ({op['inputs']!r}, {op['type']!r}, {fn}),")
    print("}")
    print(fragment("machine"))
    if vm:
        print(fragment("vm_machine"))
    else:
        print(fragment("py_machine"))


def operation(n, refs):
    if n["kind"] == "const":
        value = repr(n["value"])
    elif n["kind"] == "derive":
        value = refs[0]
        for step in n["chain"]:
            fn = expression(step, ["a0"])
            value = f"checked({step['type']!r}, {fn}({value}))"
    else:
        args = [f"a{i}" for i in range(len(n["args"]))]
        slots = ", ".join(refs)
        fn = expression(n, args)
        if n["kind"] in ("map", "filter", "fold"):
            # Check every application, including predicates and intermediate
            # accumulator values, not just the enclosing collection.
            result = n["op_result"]
            fn = f"(lambda {', '.join(args)}: checked({result!r}, {fn}({', '.join(args)})))"
        if n["kind"] in ("map", "filter"):
            value = f"list({n['kind']}({fn}, {slots}))"
        elif n["kind"] == "fold":
            value = f"functools.reduce({fn}, {slots})"
        else:
            value = f"{fn}({slots})"
    return value


def python_graph(ir):
    print("def evaluate(state):")
    def contracts(slot):
        for index, message in ir["checks"]:
            if index == slot:
                print(f"    if not v{slot}: raise ValueError({message!r})")

    for n in ir["inputs"]:
        print(f"    v{n['slot']} = checked({n['type']!r}, state[{n['slot']}])")
        contracts(n["slot"])
    for n in ir["code"]:
        value = operation(n, [f"v{i}" for i in n["args"]])
        print(f"    v{n['slot']} = checked({n['type']!r}, {value})")
        contracts(n["slot"])
    result = ", ".join(f"v{i}" for i in ir["outputs"])
    updates = ", ".join(f"v{i}" for _, _, i in ir["buttons"])
    print(f"    return [{result}], [{updates}]\n")


def app(ir, vm):
    caps = ir["capabilities"]
    if vm:
        vm.emit_graph(ir, operation)
    else:
        python_graph(ir)
    if "library" in caps:
        print("def run(**inputs):")
        print("    state = {}")
        for n in ir["inputs"]:
            default = n.get("value", False if n["kind"] == "flag" else None)
            print(f"    state[{n['slot']}] = inputs.pop({n['name']!r}, {default!r})")
        print("    if inputs: raise ValueError(f'unknown inputs {sorted(inputs)}')")
        print("    return evaluate(state)[0]\n")
    print("def main():")
    print("    p = argparse.ArgumentParser(prog=NAME, description=DESCRIPTION, allow_abbrev=False)")
    fields = {}
    reserved = {"--batch", "--press", "--ui"} if "ui" in caps else set()
    for n in ir["inputs"]:
        slot, kind, name = n["slot"], n["kind"], n["name"]
        dest = f"v{slot}"
        if kind == "field":
            fields[slot] = (n["help"], n["type"])
        if kind == "arg":
            args = f"{dest!r}, metavar={name!r}"
            if n["type"] in ("Lines", "Ints"):
                args += ", nargs='+'"
        else:
            long = n.get("long", "--" + name)
            if long in reserved:
                raise ValueError(f"reserved or duplicate option {long}")
            reserved.add(long)
            args = f"{long!r}, dest={dest!r}"
            if kind == "flag":
                args = f"{n['short']!r}, {args}, action='store_true'"
            else:
                args += f", default={n['value']!r}"
        if n["type"] in ("Int", "Ints"):
            args += ", type=int"
        print(f"    p.add_argument({args}, help={n['help'].replace('%','%%')!r})")
    if "ui" in caps:
        modes = [x for x in ("gui", "tui") if x in caps]
        print(f"    p.add_argument('--ui', choices={modes!r}, default={modes[0]!r})")
        print("    p.add_argument('--batch', action='store_true')")
        print("    p.add_argument('--press', action='append', default=[])")
    print("    opts = p.parse_args()")
    print("    state = {" + ", ".join(f"{n['slot']}: opts.v{n['slot']}" for n in ir["inputs"]) + "}")
    if "ui" in caps:
        print(f"    fields = {fields!r}")
        print(f"    buttons = {ir['buttons']!r}")
        print("    for label in opts.press:\n        press(state, buttons, label)")
        for mode in modes:
            print(f"    if not opts.batch and opts.ui == '{mode}':")
            print(f"        return {mode}(state, fields, buttons)")
    print("    for item in evaluate(state)[0]:\n        output(item)")
    if "ui" in caps:
        print(fragment("events"))
    for mode in ("gui", "tui"):
        if mode in caps:
            print(fragment(mode))


def operator_support(ir):
    """Resolve the transitive helper dependencies of live expressions."""
    def references(tree):
        return {n.id for n in ast.walk(tree) if isinstance(n, ast.Name)}

    support = {}
    for node in ast.parse(fragment("operators")).body:
        if isinstance(node, ast.FunctionDef):
            support[node.name] = node
        elif isinstance(node, (ast.Import, ast.ImportFrom)):
            for alias in node.names:
                support[alias.asname or alias.name.split(".")[0]] = node

    pending = set()
    for op in ir.get("code", []) + ir["isa"]:
        for step in op.get("chain", [op]):
            if "expr" in step:
                pending.update(references(ast.parse(step["expr"], mode="eval")))
    if "ccamr_call" in pending:
        from mlvm import LIB
        print(f"RUNTIME = {LIB!r}")
        print(fragment("scalar"))
    needed = set()
    while pending:
        name = pending.pop()
        if name in support and name not in needed:
            needed.add(name)
            pending.update(references(support[name]))
    for name, node in support.items():
        if name in needed:
            print(ast.unparse(node))


def generate(ir, target):
    vm = None
    if target != "python":
        import mlvm as vm
        if target == "schedule":
            print(vm.schedule(ir))
            return
        if target == "semantic":
            print(json.dumps({"format": "ccamr-ir", "encoding": "hex", "bytes": vm.module(ir)}))
            return
    print(fragment("prelude"))
    operator_support(ir)
    print(f"NAME = {ir['name']!r}\nDESCRIPTION = {ir['description']!r}\n")
    if vm:
        print(f"DIALECT = 'demiurge.graph.v1'\nRUNTIME = {vm.LIB!r}\nMODULE = {vm.module(ir)!r}")
        print(fragment("runtime"))
    (machine if ir["isa"] else app)(ir, vm)
    print(fragment("entry"))


if __name__ == "__main__":
    from contextlib import redirect_stdout
    from io import StringIO
    target = sys.argv[1]
    buf = StringIO()
    with redirect_stdout(buf):
        generate(json.load(sys.stdin), target)
    source = buf.getvalue()
    if target in ("mlvm", "python"):
        compile(source, "<demiurge>", "exec")
    sys.stdout.buffer.write(source.encode("utf8"))
