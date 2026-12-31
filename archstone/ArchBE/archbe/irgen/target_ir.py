"""Lossless target instruction IR for encoded, word-record and textual ISAs."""
import hashlib
import json
import re
from archml import api as archml_api
from archml.api import ArchMLError
from archml.api import Target

NAME="target-ir"
ALIASES=("architecture-ir","instruction-ir","tir")
STANDALONE=True
MAX_RECORDS=100000
MAX_STREAM=16*1024*1024
MAX_REPEAT=65530
SYMBOL=re.compile(r"[A-Za-z_%.$][A-Za-z0-9_%.$]*\Z")
REGISTER=re.compile(r"%[A-Za-z_][A-Za-z0-9_.$]*\Z")


def error(msg):
    raise ArchMLError("target IR: "+msg)


def _json(value):
    return json.dumps(value,sort_keys=True,ensure_ascii=True,separators=(",",":"),allow_nan=False)


def _fingerprint(db):
    return hashlib.sha256(_json(db).encode("ascii")).hexdigest()


def _value(arg,value):
    kind=arg["kind"]
    if kind in archml_api.NUMERIC_OPERAND_KINDS:
        if type(value) is not int or not arg["bounds"][0]<=value<=arg["bounds"][1]:
            error(f"operand {arg['name']} outside {kind} bounds")
    else:
        if not isinstance(value,str) or "\0" in value:error(f"invalid text operand {arg['name']}")
        try:size=len(value.encode("utf-8"))
        except UnicodeError:error(f"invalid Unicode operand {arg['name']}")
        if size>65535:error(f"text operand {arg['name']} exceeds limit")
    if kind not in archml_api.NUMERIC_OPERAND_KINDS and kind!="string":
        regex=REGISTER if kind=="register_name" else SYMBOL
        if not regex.fullmatch(value):error(f"invalid symbolic operand {arg['name']}")
    return value


class TargetIR:
    """Validated records independent of physical-register allocation.

    Fixed records round-trip the original ArchDB codec. Word records use the
    explicit 16-bit word-count/opcode contract; textual ops have no binary.
    Neither an SSA verifier nor a full VM/module verifier is implied.
    """
    def __init__(self,db):
        self.db=archml_api.parse_database(archml_api.dump_database(db))
        self.model,rows=archml_api.instruction_descriptors(self.db)
        self.operations={op["name"]:op for op in rows}
        self.architecture=self.db["architecture"]
        self.fingerprint=_fingerprint(self.db)
        self.codec=Target(self.db)
        self.wire={op["opcode"]:op for op in rows if op["wire"] is not None}
        self.fixed={op["encoding"]:op["name"] for op in rows if op["encoding"]==op["name"]}
        self.fixed.update((i["name"],i["name"]) for i in self.db["instructions"] if i["name"] not in self.fixed)

    def descriptor(self):
        insts={i["name"]:i for i in self.db["instructions"]}
        operations=[]
        for op in self.operations.values():
            i=insts.get(op["encoding"])
            operations.append({**op,
                "encoding_spec":None if i is None else {k:i[k] for k in ("width","mask","value","fields")},
                "semantics":None if i is None else i["semantics"]})
        return {"architecture":self.architecture,"fingerprint":self.fingerprint,
                "model":self.model,"address_width":self.db["address_width"],"endian":self.db["endian"],
                "registers":self.db["registers"],"state":self.db.get("state"),
                "types":self.db.get("types",{}),"features":self.db["features"],
                "abi_facts":self.db.get("abi_facts_v2",self.db.get("abi_facts")),
                "operations":operations}

    def record(self,name,operands):
        if not isinstance(name,str) or name not in self.operations:error(f"unknown operation {name!r}")
        if type(operands) is not dict:error("operands must be an object")
        op=self.operations[name]
        if operands.keys()-{a["name"] for a in op["operands"]}:error("unknown operand")
        out={}
        for arg in op["operands"]:
            key=arg["name"];card=arg["cardinality"]
            if key not in operands:
                if card=="optional":continue
                if card=="many":out[key]=[];continue
                error(f"missing operand {key}")
            v=operands[key]
            if card in ("many","some"):
                if not isinstance(v,(list,tuple)) or len(v)>MAX_REPEAT or card=="some" and not v:error(f"invalid repeated operand {key}")
                out[key]=[_value(arg,x) for x in v]
            else:out[key]=_value(arg,v)
        if op["encoding"] is not None:self.codec.encode(op["encoding"],out)
        return {"op":name,"operands":out}

    def program(self,records):
        result=[]
        for r in records:
            if len(result)>=MAX_RECORDS:error("record count exceeded")
            if type(r) is not dict or set(r)!={"op","operands"}:error("malformed record")
            result.append(self.record(r["op"],r["operands"]))
        return {"schema_version":1,"architecture":self.architecture,"target_sha256":self.fingerprint,"records":result}

    def validate(self,program):
        if type(program) is not dict or set(program)!={"schema_version","architecture","target_sha256","records"} or type(program["schema_version"]) is not int or program["schema_version"]!=1 or program["architecture"]!=self.architecture or program["target_sha256"]!=self.fingerprint or type(program["records"]) is not list:
            error("program architecture, version or fingerprint mismatch")
        return self.program(program["records"])

    def from_assembly(self,source):
        if not isinstance(source,str) or len(source.encode("utf-8"))>MAX_STREAM:error("assembly source limit")
        return self.lift(self.codec.assemble_program(source))

    def _word_encode(self,op,args):
        body=bytearray()
        for arg in op["operands"]:
            key=arg["name"]
            if key not in args:continue
            values=args[key] if arg["cardinality"] in ("many","some") else [args[key]]
            for v in values:
                if arg["kind"]=="string":
                    b=v.encode("utf-8")+b"\0";body.extend(b+b"\0"*((-len(b))%4))
                else:body.extend((v&0xffffffff).to_bytes(4,"little"))
                if len(body)>65534*4:error("word record too long")
        return ((len(body)//4+1)<<16|op["opcode"]).to_bytes(4,"little")+body

    def _word_decode(self,op,raw):
        offset=4;args={}
        def one(arg):
            nonlocal offset
            if arg["kind"]=="string":
                end=raw.find(b"\0",offset)
                if end<0:error("unterminated word-record string")
                stop=(end+4)&~3
                if stop>len(raw) or any(raw[end:stop]):error("invalid word-record padding")
                try:v=raw[offset:end].decode("utf-8")
                except UnicodeError:error("invalid UTF-8 in word-record string")
                offset=stop;return v
            if offset+4>len(raw):error("truncated word operand")
            v=int.from_bytes(raw[offset:offset+4],"little",signed=arg["kind"] in {"sint","branch_offset"})
            offset+=4;return v
        for arg in op["operands"]:
            card=arg["cardinality"]
            if card in ("many","some"):
                vals=[]
                while offset<len(raw):vals.append(one(arg))
                args[arg["name"]]=vals
            elif card!="optional" or offset<len(raw):args[arg["name"]]=one(arg)
        if offset!=len(raw):error("unexpected trailing word operands")
        return self.record(op["name"],args)

    def lift(self,data):
        if not isinstance(data,bytes) or len(data)>MAX_STREAM:error("binary stream limit")
        records=[]
        if self.wire:
            # Explicit word-record framing is the architecture's declared
            # format, including its legacy fixed-size records.
            offset=0
            while offset<len(data):
                if len(data)-offset<4:error("truncated word header")
                head=int.from_bytes(data[offset:offset+4],"little")
                width=(head>>16)*4
                if width<4 or offset+width>len(data):error("invalid word count")
                chunk=data[offset:offset+width];offset+=width
                try:name,args=self.codec.decode(chunk)
                except ArchMLError:
                    op=self.wire.get(head&65535)
                    if op is None:error(f"unsupported word opcode {head&65535}")
                    rec=self._word_decode(op,chunk)
                else:rec=self.record(self.fixed[name],args)
                records.append(rec)
                if len(records)>MAX_RECORDS:error("record count exceeded")
        else:
            for _,chunk in self.codec._program_chunks(data,0):
                name,args=self.codec.decode(chunk)
                records.append(self.record(self.fixed[name],args))
                if len(records)>MAX_RECORDS:error("record count exceeded")
        return self.program(records)

    def encode(self,program):
        data=bytearray()
        for r in self.validate(program)["records"]:
            op=self.operations[r["op"]];args=r["operands"]
            if op["encoding"] is not None:chunk=self.codec.encode(op["encoding"],args)
            elif op["wire"] is not None:chunk=self._word_encode(op,args)
            else:error(f"{op['name']} is textual/semantic, not a binary encoding")
            data.extend(chunk)
            if len(data)>MAX_STREAM:error("binary stream limit")
        return bytes(data)

    def render(self,program):
        lines=[]
        for r in self.validate(program)["records"]:
            op=self.operations[r["op"]];args=r["operands"]
            if op["assembly"] is not None:lines.append(op["assembly"].format_map(args))
            elif op["encoding"] is not None:
                lines.append(self.codec.disassemble(self.codec.encode(op["encoding"],args)))
            else:lines.append(_json(r))
        return "\n".join(lines)+("\n" if lines else "")


def target_ir_catalogue(architectures):
    return {"schema_version":1,"architectures":[TargetIR(db).descriptor() for db in sorted(architectures,key=lambda d:d["architecture"])]}


def emit_ir(context):
    from .target_ir_c import emit_c
    catalogue=target_ir_catalogue(context["architectures"])
    return {**emit_c(catalogue),"TargetIR.json":json.dumps(catalogue,indent=2,sort_keys=True)+"\n"}

# JSON-compatible entry points also work through the existing C++ embedding
# dispatcher, unlike the stateful Python convenience class.
def target_ir_program(db, records):
    return TargetIR(db).program(records)


def target_ir_lift(db, hex_bytes):
    if not isinstance(hex_bytes,str) or len(hex_bytes)>2*MAX_STREAM:
        error("invalid hexadecimal input")
    try:data=bytes.fromhex(hex_bytes)
    except ValueError as exc:error(str(exc))
    return TargetIR(db).lift(data)


def target_ir_encode(db, program):
    return TargetIR(db).encode(program).hex()


def target_ir_render(db, program):
    return TargetIR(db).render(program)
