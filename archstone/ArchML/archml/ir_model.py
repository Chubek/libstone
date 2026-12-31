"""Checked architecture-level IR descriptors, independent of binary codecs.

A descriptor may describe an encoded instruction, a virtual instruction or a
textual/intrinsic operation. It does not assert executable semantics.
"""
import re
from .diagnostics import ArchMLError

MODELS = {"register", "stack", "virtual_register", "ssa", "simt", "unknown"}
CONTROLS = {"structured", "unstructured", "mixed", "unknown"}
TYPE_SYSTEMS = {"bits", "typed", "managed", "unknown"}
SCOPES = {"global", "function", "lane", "none", "unknown"}
NUMERIC = {"bits", "uint", "sint", "register", "value_id", "type_id", "label_id", "enum", "mask", "string_index", "type_index", "field_index", "method_index", "prototype_index", "callsite_index", "method_handle_index", "branch_offset"}
TEXT = {"string", "symbol", "register_name", "type_name", "resource", "label"}
EFFECTS = {"unknown", "pure", "memory", "control", "call", "declaration", "barrier"}
IDENT = re.compile(r"[A-Za-z_][A-Za-z_0-9]*\Z")
PLACE = re.compile(r"\{([A-Za-z_][A-Za-z_0-9]*)\}")
MODEL_KEYS = {"execution", "container", "control", "type_system", "register_scope", "address_spaces"}


def bad(message):
    raise ArchMLError("invalid ArchML IR model: " + message)


def text(value, what, limit=1024):
    if not isinstance(value, str) or not value or len(value) > limit or any(ord(c) < 32 for c in value):
        bad(f"{what} must be nonempty bounded printable text")
    return value


def default_model(db):
    # No architecture identity inference. A stack is a resource, not proof
    # of a stack ISA; every standard profile supplies an explicit model.
    return {"execution": "unknown", "container": "raw-instructions",
            "control": "unknown", "type_system": "unknown",
            "register_scope": "unknown", "address_spaces": []}


def validate_model(model):
    if type(model) is not dict or set(model) != MODEL_KEYS:
        bad("ir_model must contain exactly " + ", ".join(sorted(MODEL_KEYS)))
    for key, allowed in (("execution",MODELS),("control",CONTROLS),
                         ("type_system",TYPE_SYSTEMS),("register_scope",SCOPES)):
        if not isinstance(model[key], str) or model[key] not in allowed:
            bad(f"unknown {key} {model[key]!r}")
    text(model["container"], "container")
    spaces=model["address_spaces"]
    if type(spaces) is not list or len(spaces)>64:
        bad("address_spaces must be a bounded list")
    for space in spaces:
        text(space,"address space",128)
    if len(set(spaces))!=len(spaces):
        bad("duplicate address space")


def encoded_operands(inst, db):
    result=[]
    for operand in inst["operands"]:
        k=operand["kind"]
        lo,hi=(operand.get("register_range") or [0,db["registers"]["count"]-1]) if k=="reg" else (
            [-(1<<(operand["width"]-1)),(1<<(operand["width"]-1))-1] if operand["signed"] else [0,(1<<operand["width"])-1])
        result.append({"name":operand["name"],"direction":operand.get("direction","inout" if k=="reg" else "in"),
                       "kind":"register" if k=="reg" else "sint" if operand["signed"] else "uint",
                       "width":operand["width"],"cardinality":"one","bounds":[lo,hi]})
    return result


def validate_operations(db, operations):
    if type(operations) is not list or len(operations)>8192:
        bad("ir_operations must be a bounded list")
    instructions={i["name"]:i for i in db["instructions"]}
    seen=set(); wire_codes=set()
    for op in operations:
        if type(op) is not dict or set(op)!={"name","encoding","mnemonic","effect","opcode","assembly","operands","wire"}:
            bad("invalid operation descriptor members")
        name=op["name"]
        if not isinstance(name,str) or not IDENT.fullmatch(name) or name in seen:
            bad(f"invalid or duplicate operation name {name!r}")
        seen.add(name)
        text(op["mnemonic"],"mnemonic",256)
        if not isinstance(op["effect"],str) or op["effect"] not in EFFECTS:
            bad(f"invalid effect for {name}")
        code=op["opcode"]
        if code is not None and (type(code) is not int or not 0<=code<2**32):
            bad(f"invalid operation identifier for {name}")
        enc=op["encoding"]
        if enc is not None and (not isinstance(enc,str) or enc not in instructions):
            bad(f"unknown encoding for {name}")
        if name in instructions and enc!=name:
            bad(f"operation {name} shadows an encoded instruction")
        operands=op["operands"]
        if type(operands) is not list or len(operands)>128:
            bad(f"invalid operand list for {name}")
        names=set()
        for arg in operands:
            if type(arg) is not dict or set(arg)!={"name","direction","kind","width","cardinality","bounds"}:
                bad(f"invalid operand descriptor for {name}")
            key=arg["name"]; kind=arg["kind"]; width=arg["width"]
            if not isinstance(key,str) or not IDENT.fullmatch(key) or key in names:
                bad(f"invalid or duplicate operand name for {name}")
            names.add(key)
            if arg["direction"] not in ("in","out","inout") or arg["cardinality"] not in ("one","optional","many","some"):
                bad(f"invalid direction/cardinality for {name}.{key}")
            if not isinstance(kind,str) or kind not in NUMERIC|TEXT:
                bad(f"unknown operand kind {kind!r}")
            if kind in NUMERIC:
                if type(width) is not int or not 1<=width<=4096:
                    bad(f"invalid operand width for {name}.{key}")
                low=-(1<<(width-1)) if kind in {"sint","branch_offset"} else 0
                high=(1<<(width-1))-1 if kind in {"sint","branch_offset"} else (1<<width)-1
                bounds=arg["bounds"]
                if type(bounds) is not list or len(bounds)!=2 or any(type(x) is not int for x in bounds) or not low<=bounds[0]<=bounds[1]<=high:
                    bad(f"invalid operand bounds for {name}.{key}")
            elif width is not None or arg["bounds"] is not None:
                bad(f"text operand {name}.{key} cannot have numeric bounds")
        if enc is not None:
            base=encoded_operands(instructions[enc],db)
            if [x["name"] for x in operands]!=[x["name"] for x in base]:
                bad(f"encoded operation {name} must preserve operand order and names")
            for arg,orig in zip(operands,base):
                if arg["cardinality"]!="one" or arg["width"]!=orig["width"] or arg["kind"] not in NUMERIC or arg["bounds"][0]<orig["bounds"][0] or arg["bounds"][1]>orig["bounds"][1]:
                    bad(f"encoded operand {name}.{arg['name']} conflicts with codec")
                if orig["kind"]=="register" and arg["kind"]!="register":
                    bad(f"encoded register {name}.{arg['name']} must remain a register")
        wire=op["wire"]
        if wire is not None:
            if wire!="wordcount16_opcode16" or enc is not None or db["endian"]!="little" or type(code) is not int or not 0<=code<65536:
                bad(f"invalid word record encoding for {name}")
            if code in wire_codes:bad(f"duplicate word record opcode for {name}")
            wire_codes.add(code)
            for i,arg in enumerate(operands):
                if arg["kind"] not in NUMERIC|{"string"} or (arg["kind"] in NUMERIC and arg["width"]!=32):
                    bad(f"word record operand {name}.{arg['name']} must be a word or string")
                if arg["cardinality"]!="one" and i!=len(operands)-1:
                    bad(f"only final word record operand may be optional or variadic")
        asm=op["assembly"]
        if asm is not None:
            text(asm,"assembly",4096)
            rest=PLACE.sub("",asm)
            if "{" in rest or "}" in rest or set(PLACE.findall(asm))!=names:
                bad(f"assembly placeholders for {name} must match operands")
            if any(arg["cardinality"]!="one" or arg["kind"]=="string" for arg in operands):
                bad(f"variadic/optional/string operation {name} needs structured rendering")

    if wire_codes:
        for i in instructions.values():
            if i["width"]%32 or i["mask"]&0xffffffff!=0xffffffff or (i["value"]>>16)&65535!=i["width"]//32:
                bad("word-record profile contains incompatible fixed encoding "+i["name"])


def elaborate(db, model_decl, declarations):
    if model_decl:
        if len(model_decl)!=1:bad("only one ir_model may be declared")
        model=next(iter(model_decl.values()))["properties"]
        validate_model(model)
        db["ir_model"]=model
    if declarations:
        operations=[]
        instructions={i["name"]:i for i in db["instructions"]}
        for name,node in declarations.items():
            properties=node["properties"]
            enc=properties.get("encoding")
            args=[]
            for a in node["operands"]:
                a=dict(a);kind=a["kind"];width=a["width"]
                if kind in NUMERIC and type(width) is int and 1<=width<=4096:
                    low=-(1<<(width-1)) if kind in {"sint","branch_offset"} else 0
                    high=(1<<(width-1))-1 if kind in {"sint","branch_offset"} else (1<<width)-1
                    if a["bounds"] is None:a["bounds"]=[low,high]
                args.append(a)
            if enc in instructions:
                prev={a["name"]:a for a in encoded_operands(instructions[enc],db)}
                for a in args:
                    if a["name"] in prev and a["bounds"] is not None:
                        p=prev[a["name"]]["bounds"]
                        a["bounds"]=[max(a["bounds"][0],p[0]),min(a["bounds"][1],p[1])]
            operations.append({"name":name,"encoding":enc,"mnemonic":properties.get("mnemonic",name),
                               "effect":properties.get("effect","unknown"),"opcode":properties.get("opcode"),
                               "assembly":properties.get("assembly"),"operands":args,"wire":properties.get("wire")})
        validate_operations(db,operations)
        db["ir_operations"]=operations


def descriptors(db):
    model=db.get("ir_model",default_model(db))
    operations={x["name"]:x for x in db.get("ir_operations",[])}
    for inst in db["instructions"]:
        if inst["name"] not in operations:
            operations[inst["name"]]={"name":inst["name"],"encoding":inst["name"],
                "mnemonic":inst["assembly"].split()[0],"effect":"unknown","opcode":None,
                "assembly":None,"operands":encoded_operands(inst,db),"wire":None}
    return model,[operations[k] for k in sorted(operations)]
