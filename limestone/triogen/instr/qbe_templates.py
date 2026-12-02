"""Validate named ISA templates and print operation/template pairs in file order."""
import argparse
from pathlib import Path
import re

SELECTOR = {"rs1": "0", "rs2": "1", "rd": "="}
VIEW = {"i8": "B", "i16": "H", "i32": "W", "i64": "L",
        "f32": "S", "f64": "D", "mem": "M"}
PREFIX = {"commutative": "+", "ordered": "-"}


def lower(arch, operands, syntax, setup):
    declared = {}
    for arg in operands.split(",") if operands else []:
        role, kind = map(str.strip, arg.split(":"))
        if role not in SELECTOR or role in declared:
            raise ValueError(f"invalid or repeated operand {role}")
        declared[role] = kind
    used = set()
    prefix = ""
    if setup is not None:
        if arch != "amd64" or setup not in PREFIX:
            raise ValueError("invalid two_address mode")
        prefix = PREFIX[setup]
        used.add("rs1")

    def replace(match):
        field = match[1]
        if field == "suffix" and arch in ("amd64", "rv64"):
            return "%k"
        if field == "scratch" and arch in ("arm64", "rv64"):
            return "%?"
        role, colon, view = field.partition(":")
        if role not in declared or (colon and view not in VIEW):
            raise ValueError(f"unknown field {{{field}}}")
        if (view == "mem") != declared[role].startswith("mem("):
            raise ValueError(f"memory view mismatch for {role}")
        if (arch == "rv64" and view and view != "mem" or
                arch == "arm64" and view in ("i8", "i16")):
            raise ValueError(f"unsupported {arch} view {view}")
        used.add(role)
        return "%" + VIEW.get(view, "") + SELECTOR[role]

    if "%" in syntax or syntax.startswith(("+", "-")):
        raise ValueError("legacy template marker")
    result = re.sub(r"\{([^{}]*)\}", replace, syntax)
    if "{" in result or "}" in result:
        raise ValueError("unbalanced braces")
    if used != set(declared) or (prefix and used != set(SELECTOR)):
        raise ValueError("template and operand list disagree")
    return prefix + result


def templates(path):
    # Blocks close on a line of their own. Braces inside syntax are fields.
    source = path.read_text(encoding="utf-8")
    arch = re.search(r"^arch (\w+) \{", source, re.M)[1]
    for block in re.split(r"^op ", source, flags=re.M)[1:]:
        name = block.split()[0]
        body = block.split("\n}", 1)[0]
        try:
            operands, = re.findall(r"^ +operands += *(.*);$", body, re.M)
            syntax, = re.findall(r'^ +syntax += "(.+)";$', body, re.M)
            modes = re.findall(r"^ +two_address += (.*);$", body, re.M)
            mode, = modes or [None]
            yield name, lower(arch, operands, syntax, mode)
        except ValueError as error:
            raise ValueError(f"{path}: {name}: {error}") from error


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("isa", type=Path)
    for name, template in templates(parser.parse_args().isa):
        print(name, template, sep="\t")
