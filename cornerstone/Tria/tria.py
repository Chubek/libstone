"""Derive a reusable Tria parser from Python 3.10+ dataclasses."""
import ctypes as C
from dataclasses import fields, is_dataclass
from pathlib import Path
from types import UnionType, NoneType
from typing import Literal, Union, get_args, get_origin, get_type_hints, Generic, TypeVar
from weakref import finalize

N, S, P = C.c_size_t, C.c_char_p, C.c_void_p

class Error(C.Structure):
    _fields_ = [('offset', N), ('line', N), ('column', N), ('message', C.c_char*160)]

    def exception(self):
        return ValueError(f"{self.line}:{self.column} {self.message.decode(errors='replace')}")

class Node(C.Structure):
    _fields_ = [('name', S), ('begin', N), ('end', N), ('next', N)]

class Tree(C.Structure):
    _fields_ = [('nodes', C.POINTER(Node)), ('count', N)]

_lib = C.CDLL(str(Path(__file__).with_name('libtria.so').resolve()))

def bind(name, result, *args):
    f = getattr(_lib, 'tr_' + name)
    f.restype, f.argtypes = result, args
    return f

_new = bind('new', P)
_free = bind('free', None, P)
_lit = bind('lit', P, P, S)
_set = bind('set', P, P, S)
_ref = bind('ref', P, P, S)
_seq = bind('seq', P, P, P, P)
_alt = bind('alt', P, P, P, P)
_many = bind('many', P, P, P)
_some = bind('some', P, P, P)
_opt = bind('opt', P, P, P)
_rule = bind('rule', C.c_int, P, S, P)
_finish = bind('finish', C.c_int, P, C.POINTER(Error))
_parse = bind('parse', C.c_int, P, S, S, C.POINTER(Tree), C.POINTER(Error))
_drop = bind('drop', None, C.POINTER(Tree))

def encode(s):
    if '\0' in s:
        raise ValueError('NUL is unsupported')
    return s.encode()

def _type_key(tp):
    origin, args = get_origin(tp), get_args(tp)
    if origin is Literal:
        if not args or any(not isinstance(arg, str) for arg in args):
            raise TypeError("Literal requires one or more strings")
        return origin, args
    if origin is list and len(args) != 1:
        raise TypeError("list requires exactly one item type")
    if origin in (list, Union, UnionType):
        # Union equality ignores order, even inside another annotation.
        return origin, tuple(_type_key(arg) for arg in args)
    return tp

T = TypeVar('T')

class Parser(Generic[T]):
    def __init__(self, model: type[T]):
        self.g = _new()
        if not self.g:
            raise MemoryError
        self._release = finalize(self, _free, self.g)
        self.names = {}
        self.types = {}
        try:
            self._build(model)
            error = Error()
            if not _finish(self.g, error):
                raise error.exception()
        except BaseException:
            self._release()
            raise

    def _build(self, tp):
        # Reserve a name before descending so recursive annotations can refer back.
        g = self.g
        key = _type_key(tp)
        if key in self.names:
            return _ref(g, self.names[key])
        name = f"R{len(self.names)}".encode()
        self.names[key] = name
        self.types[name] = tp
        origin, args = get_origin(tp), get_args(tp)
        if tp is int:
            body = _seq(g, _opt(g, _lit(g, b'-')), _some(g, _set(g, b'0-9')))
        elif tp is str:
            body = _seq(g, _set(g, b'A-Za-z_'), _many(g, _set(g, b'A-Za-z_0-9')))
        elif tp is NoneType:
            body = _lit(g, b'')
        elif origin is list:
            body = _many(g, self._build(args[0]))
        elif origin in (Union, UnionType, Literal):
            body = None
            for arg in args:
                if origin is Literal:
                    part = _lit(g, encode(arg))
                else:
                    part = self._build(arg)
                body = part if body is None else _alt(g, body, part)
        elif isinstance(tp, type) and is_dataclass(tp):
            hints = get_type_hints(tp)
            body = _lit(g, b'')
            for field in fields(tp):
                if field.init:
                    body = _seq(g, body, self._build(hints[field.name]))
        else:
            raise TypeError(f"unsupported parser type {tp!r}")
        _rule(g, name, body)
        return _ref(g, name)

    def parse(self, text: str) -> T:
        data, tree, error = encode(text), Tree(), Error()
        if not _parse(self.g, b'R0', data, tree, error):
            raise error.exception()

        def read(i):
            node = tree.nodes[i]
            tp = self.types[node.name]
            origin = get_origin(tp)
            if tp is NoneType:
                return None
            if tp in (str, int) or origin is Literal:
                return tp(data[node.begin:node.end]) if tp is int else data[node.begin:node.end].decode()
            values = []
            j = i + 1
            while j < node.next:
                values.append(read(j))
                j = tree.nodes[j].next
            if origin is list:
                return values
            if origin in (Union, UnionType):
                return values[0]
            keys = (f.name for f in fields(tp) if f.init)
            return tp(**dict(zip(keys, values, strict=True)))

        try:
            return read(0)
        finally:
            _drop(C.byref(tree))
