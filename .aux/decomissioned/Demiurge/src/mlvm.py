"""demiurge.graph.v1 lowers typed dataflow to MLVM ccamr.semantic."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "SDK"))
from demiurge import LIB, native


def schedule(ir):
    if ir["isa"]:
        lines = ["local op = dispatch(-1)", "while op > 0 do"]
        for index, _ in enumerate(ir["isa"], 1):
            branch = "if" if index == 1 else "elseif"
            lines.append(f"  {branch} op == {index} then dispatch({index})")
        lines.extend(["  else error('unknown instruction') end",
                      "  op = dispatch(-1)", "end", "return 0"])
        return "\n".join(lines)
    lines = ["local r = {}"]
    for node in ir["inputs"] + ir["code"]:
        slot = node["slot"]
        operands = "".join(f", r[{i}]" for i in node["args"])
        lines.append(f"r[{slot}] = dispatch({slot}{operands})")
        for index, (check, _) in enumerate(ir["checks"]):
            if slot == check:
                lines.append(f"dispatch(-1, {index}, r[{slot}])")
    for slot in ir["outputs"]:
        lines.append(f"dispatch(-2, r[{slot}])")
    for _, _, slot in ir["buttons"]:
        lines.append(f"dispatch(-3, r[{slot}])")
    return "\n".join([*lines, "return 0"])


def module(ir):
    return native("compile", schedule(ir))


def emit_graph(ir, operation):
    print("def evaluate(state):")
    print("    values, outputs, updates = {}, [], []")
    print(f"    messages = {[msg for _, msg in ir['checks']]!r}")
    print("    def dispatch(slot, *args):")
    print("        if slot == -1:")
    print("            if not values[args[1]]: raise ValueError(messages[args[0]])")
    print("            return 0")
    print("        if slot < 0:")
    print("            (outputs if slot == -2 else updates).append(values[args[0]])")
    print("            return 0")
    for node in ir["inputs"] + ir["code"]:
        slot = node["slot"]
        refs = [f"values[args[{i}]]" for i in range(len(node["args"]))]
        expr = f"state[{slot}]" if node in ir["inputs"] else operation(node, refs)
        print(f"        if slot == {slot}:")
        print(f"            values[slot] = checked({node['type']!r}, {expr})")
        print("            return slot")
    print("        raise ValueError('unknown graph operation')")
    print("    execute_module(dispatch)")
    print("    return outputs, updates\n")
