"""Owned ctypes bindings for the ArchBFO/QMR/LibLR bridge."""
from __future__ import annotations
import ctypes as C
from pathlib import Path
import os

class Error(ValueError):
    pass

ROOT=Path(__file__).resolve().parents[1]
def native_path():
    for path in (os.environ.get("ARCHASM_NATIVE_LIBRARY"),ROOT/"build"/"libarchasm_native.so",ROOT/"libarchasm_native.so"):
        if path and Path(path).is_file(): return Path(path)
    raise Error("ArchASM native bridge not found (set ARCHASM_NATIVE_LIBRARY)")

class Buffer(C.Structure):
    _fields_=[("data",C.POINTER(C.c_uint8)),("size",C.c_size_t)]
class Define(C.Structure):
    _fields_=[("name",C.c_char_p),("text",C.c_char_p),("integer",C.c_int64),("kind",C.c_uint)]
class Section(C.Structure):
    _fields_=[("name",C.c_char_p),("data",C.POINTER(C.c_uint8)),("data_size",C.c_size_t),
              ("size",C.c_uint64),("alignment",C.c_uint64),("flags",C.c_uint64),("nobits",C.c_uint)]
class Symbol(C.Structure):
    _fields_=[("name",C.c_char_p),("section",C.c_int32),("value",C.c_uint64),("size",C.c_uint64),
              ("binding",C.c_uint),("type",C.c_uint),("visibility",C.c_uint)]
class Reloc(C.Structure):
    _fields_=[("section",C.c_uint32),("symbol",C.c_uint32),("type",C.c_uint32),("width",C.c_uint32),
              ("offset",C.c_uint64),("addend",C.c_int64)]
class Plan(C.Structure):
    _fields_=[("abi",C.c_uint),("bits",C.c_uint),("big",C.c_uint),("machine",C.c_uint),("flags",C.c_uint),
              ("sections",C.POINTER(Section)),("section_count",C.c_size_t),
              ("symbols",C.POINTER(Symbol)),("symbol_count",C.c_size_t),
              ("relocs",C.POINTER(Reloc)),("reloc_count",C.c_size_t)]
class DebugRow(C.Structure):
    _fields_=[("section",C.c_uint32),("offset",C.c_uint64),("section_size",C.c_uint64),("line",C.c_uint64),("column",C.c_uint64),("file",C.c_char_p)]
class DebugFixup(C.Structure):
    _fields_=[("section",C.c_uint32),("reserved",C.c_uint32),("offset",C.c_uint64)]
class Rule(C.Structure):
    _fields_=[("tokens",C.POINTER(C.c_char_p)),("count",C.c_size_t)]

def _cstring(s):
    if not isinstance(s,str) or "\0" in s:raise Error("invalid string")
    return s.encode("utf-8")

class Native:
    def __init__(self,path=None):
        self.lib=C.CDLL(str(Path(path or native_path()).resolve(strict=True)))
        for n,r,a in [
            ("aa_native_abi_version",C.c_uint,[]),("aa_native_error",C.c_char_p,[]),
            ("aa_buffer_free",None,[C.POINTER(Buffer)]),
            ("aa_preprocess",C.c_int,[C.c_char_p,C.c_size_t,C.c_char_p,C.c_char_p,C.POINTER(Define),C.c_size_t,C.POINTER(Buffer)]),
            ("aa_relocation_type",C.c_int,[C.c_char_p,C.c_uint,C.c_uint,C.c_int,C.c_int,C.POINTER(C.c_uint)]),
            ("aa_relocate_word",C.c_int,[C.c_char_p,C.c_uint,C.c_uint,C.c_uint,C.c_uint64,C.c_uint64,C.c_int64,C.c_uint64,C.POINTER(C.c_uint64)]),
            ("aa_emit_elf",C.c_int,[C.c_char_p,C.POINTER(Plan),C.POINTER(Buffer)]),
            ("aa_emit_coff",C.c_int,[C.c_char_p,C.POINTER(Plan),C.POINTER(Buffer)]),
            ("aa_emit_macho",C.c_int,[C.c_char_p,C.POINTER(Plan),C.POINTER(Buffer)]),
            ("aa_verify_object",C.c_int,[C.c_char_p,C.POINTER(C.c_uint8),C.c_size_t]),
            ("aa_debug_line",C.c_int,[C.POINTER(DebugRow),C.c_size_t,C.c_uint,C.c_int,C.POINTER(Buffer),C.POINTER(Buffer)]),
            ("aa_syntax_compile",C.c_void_p,[C.POINTER(Rule),C.c_size_t]),
            ("aa_syntax_free",None,[C.c_void_p]),
            ("aa_syntax_match",C.c_int,[C.c_void_p,C.POINTER(C.c_char_p),C.c_size_t,C.POINTER(C.c_size_t)]),
        ]:
            f=getattr(self.lib,n);f.restype=r;f.argtypes=a
        if self.lib.aa_native_abi_version()!=1:raise Error("native bridge ABI mismatch")
    def check(self,rc):
        if rc:raise Error((self.lib.aa_native_error() or b"native bridge error").decode("utf-8","replace"))
    def _output(self,fn,*args):
        buf=Buffer()
        try:
            self.check(fn(*args,C.byref(buf)))
            return C.string_at(buf.data,buf.size)
        finally:self.lib.aa_buffer_free(C.byref(buf))
    def preprocess(self,source,name,defines,include_root=None):
        rows=[]
        for key,value in defines.items():
            name_bytes=_cstring(key)
            if type(value) is bool:rows.append(Define(name_bytes,None,int(value),2))
            elif type(value) is int and -(1<<63)<=value<1<<63:rows.append(Define(name_bytes,None,value,1))
            elif isinstance(value,str):rows.append(Define(name_bytes,_cstring(value),0,0))
            else:raise Error("QMR definitions require string, i64 or bool")
        raw=source.encode("utf-8")
        return self._output(self.lib.aa_preprocess,raw,len(raw),_cstring(name),
            _cstring(str(Path(include_root).resolve(strict=True))) if include_root else None,
            (Define*len(rows))(*rows),len(rows)).decode("utf-8")
    def relocation_type(self,descriptor,machine,width,relative,sign):
        result=C.c_uint()
        self.check(self.lib.aa_relocation_type(_cstring(str(descriptor)),machine,width,relative,sign,C.byref(result)))
        return result.value
    def relocate_word(self,descriptor,machine,typ,word,symbol,addend,place,paired_type=0):
        if not (0<=word<1<<64 and 0<=symbol<1<<64 and -(1<<63)<=addend<1<<63 and 0<=place<1<<64):
            raise Error("instruction relocation value overflow")
        result=C.c_uint64()
        self.check(self.lib.aa_relocate_word(_cstring(str(descriptor)),machine,typ,paired_type,word,symbol,addend,place,C.byref(result)))
        return result.value
    def object(self,kind,descriptor,bits,big,machine,flags,sections,symbols,relocs):
        keep=[]
        for s in sections:
            raw=(C.c_uint8*len(s.data)).from_buffer_copy(s.data);keep.append(raw)
        srows=(Section*len(sections))(*(Section(_cstring(s.name),keep[i],len(s.data),s.size,s.alignment,s.flags,int(s.nobits)) for i,s in enumerate(sections)))
        names={s.name:i for i,s in enumerate(sections)}
        symnames={s.name:i for i,s in enumerate(symbols)}
        syrows=(Symbol*len(symbols))(*(Symbol(_cstring(s.name),names[s.section] if s.section in names else -2 if s.section=="ABS" else -1,
             s.value,s.size,s.binding,s.type,s.visibility) for s in symbols))
        rrows=(Reloc*len(relocs))(*(Reloc(names[r.section],symnames[r.symbol],r.type,r.width,r.offset,r.addend) for r in relocs))
        plan=Plan(1,bits,int(big),machine,flags,srows,len(srows),syrows,len(syrows),rrows,len(rrows))
        return self._output(getattr(self.lib,"aa_emit_"+kind),_cstring(str(descriptor)),C.byref(plan))
    def verify(self,descriptor,data):
        raw=(C.c_uint8*len(data)).from_buffer_copy(data)
        self.check(self.lib.aa_verify_object(_cstring(str(descriptor)),raw,len(data)))
    def debug_line(self,rows,address_bytes,big):
        array=(DebugRow*len(rows))(*(DebugRow(s,o,z,l,c,_cstring(f)) for s,o,z,l,c,f in rows))
        data=Buffer();fixups=Buffer()
        try:
            self.check(self.lib.aa_debug_line(array,len(rows),address_bytes,int(big),C.byref(data),C.byref(fixups)))
            if fixups.size%C.sizeof(DebugFixup):raise Error("invalid DWARF fixup transport")
            f=C.cast(fixups.data,C.POINTER(DebugFixup))
            return C.string_at(data.data,data.size),[(f[i].section,f[i].offset) for i in range(fixups.size//C.sizeof(DebugFixup))]
        finally:self.lib.aa_buffer_free(C.byref(data));self.lib.aa_buffer_free(C.byref(fixups))
    def syntax(self,forms):
        return SyntaxTable(self,forms)

class SyntaxTable:
    def __init__(self,native,forms):
        self.native=native
        self.handle=None
        arrays=[(C.c_char_p*len(f))(*[_cstring(t) for t in f]) for f in forms]
        rows=(Rule*len(arrays))(*(Rule(a,len(a)) for a in arrays))
        self.handle=native.lib.aa_syntax_compile(rows,len(rows))
        if not self.handle:native.check(1)
    def close(self):
        if self.handle:self.native.lib.aa_syntax_free(self.handle);self.handle=None
    def __del__(self):self.close()
    def match(self,tokens):
        if not self.handle:raise Error("closed syntax profile")
        result=C.c_size_t()
        rows=(C.c_char_p*len(tokens))(*[_cstring(t) for t in tokens])
        status=self.native.lib.aa_syntax_match(self.handle,rows,len(rows),C.byref(result))
        if status==1:return None
        self.native.check(status)
        return result.value
