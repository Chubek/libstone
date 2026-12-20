#!/usr/bin/env python3
"""Convert Typus JSON exports to a name-indexed synthesis type map."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys


ABI_TARGETS = ('c', 'lua', 'python', 'ruby')
_HERE = Path(__file__).resolve().parent
XBIND_TYPEDEFS = _HERE.parent / 'share/typus/xbind'
if not XBIND_TYPEDEFS.is_dir():
    XBIND_TYPEDEFS = _HERE.parent / 'xbind'
if not XBIND_TYPEDEFS.is_dir():
    XBIND_TYPEDEFS = _HERE.parent.parent / 'tourchstone/xbind/typedefs'
_FLOAT_FORMATS = {32: ('float', 23, 8), 64: ('double', 52, 11)}
_BUILTIN_ABI = {
    'Bool': {'c': '_Bool'},
    'Float64': {'c': 'double', 'repr': 'float', 'bits': 64, 'endian': 'native',
                'fraction': 52, 'exponent': 11},
    'String': {'c': 'const char *', 'ownership': 'borrowed'},
    'Unit': {'c': 'void', 'direction': 'return'},
}
_LAYOUT_KEYS = {'repr', 'bits', 'align', 'endian', 'fraction', 'exponent'}
_SEXPR_TOKEN = re.compile(r';[^\n]*|"(?:[^"\\]|\\.)*"|[a-z][a-z0-9-]*|[()]|\S')
_XBIND_NATIVE = {
    'lua': ('boolean', 'number', 'string', 'nil', 'integer'),
    'python': ('bool', 'float', 'str', 'None', 'int'),
    'ruby': ('true_or_false', 'Float', 'String', 'nil', 'Integer'),
}


def _xbind_types(directory, target):
    """Read the shallow XBind typedef format; reject malformed or ambiguous maps."""
    name = target.capitalize()
    path = directory / f'{name}-Default.sexpr'
    tokens = iter(token for token in _SEXPR_TOKEN.findall(path.read_text(encoding='utf-8'))
                  if not token.startswith(';'))

    def expect(value):
        if next(tokens, None) != value:
            raise ValueError(f'expected {value!r}')

    def string():
        token = next(tokens, '')
        if not token.startswith('"'):
            raise ValueError('expected a quoted value')
        return json.loads(token)

    try:
        expect('(')
        expect('xbind-typedefs')
        maps = {}
        metadata = {}
        while (token := next(tokens, None)) == '(':
            tag = next(tokens, None)
            if tag in ('target', 'version', 'description') and tag not in metadata:
                metadata[tag] = string()
                expect(')')
                continue
            if tag != 'map':
                raise ValueError(f'invalid typedef entry: {tag}')
            fields = {}
            while (token := next(tokens, None)) == '(':
                key = next(tokens, '')
                if not re.fullmatch(r'[a-z][a-z0-9-]*', key) or key in fields:
                    raise ValueError(f'invalid or duplicate typedef field: {key}')
                fields[key] = string()
                expect(')')
            if token != ')' or not fields.get('c') or not fields.get('native'):
                raise ValueError('incomplete typedef map')
            if fields['c'] in maps:
                raise ValueError(f'duplicate typedef: {fields["c"]}')
            maps[fields['c']] = fields
        if token != ')' or next(tokens, None) is not None or metadata.get('target') != name:
            raise ValueError(f'expected a complete {name} typedef file')
        return maps
    except ValueError as error:
        raise ValueError(f'{path}: {error}') from error


def _primitive_abi(name, declaration):
    attributes = declaration.get('attributes', {})

    def invalid(message):
        return ValueError(f'primitive {name}: {message}')

    if not isinstance(attributes, dict):
        raise invalid('attributes must be an object')
    if not _LAYOUT_KEYS.intersection(attributes):
        return None
    if declaration['type'] != 'Type':
        raise invalid('ABI attributes require a closed primitive declared as Type')
    representation = attributes.get('repr')
    if representation not in ('signed', 'unsigned', 'float'):
        raise invalid('repr must be signed, unsigned, or float')
    allowed = {'repr', 'bits', 'align', 'endian'}
    if representation == 'float':
        allowed.update(('fraction', 'exponent'))
    unknown = attributes.keys() - allowed
    if unknown:
        raise invalid('unsupported ABI attributes: ' + ', '.join(sorted(unknown)))

    def positive(key):
        value = attributes.get(key)
        if not isinstance(value, str) or not re.fullmatch(r'[0-9]+', value):
            raise invalid(f'{key} must be a positive decimal attribute')
        number = int(value)
        if not number:
            raise invalid(f'{key} must be a positive decimal attribute')
        return number

    bits = positive('bits')
    endian = attributes.get('endian', 'native')
    if endian not in ('native', 'little', 'big'):
        raise invalid('endian must be native, little, or big')
    entry = {'repr': representation, 'bits': bits, 'endian': endian}
    if 'align' in attributes:
        align = positive('align')
        if align & (align - 1):
            raise invalid('align must be a power of two')
        entry['align'] = align
    if representation == 'float':
        if bits not in _FLOAT_FORMATS:
            raise invalid('float bits must be 32 or 64')
        c_type, fraction, exponent = _FLOAT_FORMATS[bits]
        for key, expected in (('fraction', fraction), ('exponent', exponent)):
            if key in attributes and positive(key) != expected:
                raise invalid(f'{key} must be {expected} for binary{bits}')
            entry[key] = expected
        entry['c'] = c_type
    else:
        if bits not in (8, 16, 32, 64):
            raise invalid('integer bits must be 8, 16, 32, or 64')
        prefix = 'int' if representation == 'signed' else 'uint'
        entry.update(c=f'{prefix}{bits}_t', header='stdint.h')
    if entry.get('align', 1) > bits // 8:
        raise invalid('align exceeds the size of the scalar C representation')
    # A language target does not identify a machine's byte order.
    return entry if endian == 'native' else None


def _abi_map(symbols, target, xbind_typedefs):
    if target not in ABI_TARGETS:
        raise ValueError(f'unknown ABI target: {target}')
    types = {name: dict(entry) for name, entry in _BUILTIN_ABI.items()}
    aliases = {}
    for name, declaration in symbols.items():
        # A supplied export can omit prelude declarations, but cannot redefine them.
        if name in _BUILTIN_ABI:
            raise ValueError(f'declaration redefines prelude type: {name}')
        if declaration['kind'] == 'primitive':
            entry = _primitive_abi(name, declaration)
            if entry is not None:
                types[name] = entry
        if declaration['kind'] == 'alias' and declaration['type'] == 'Type':
            body = declaration.get('body')
            if isinstance(body, str):
                aliases[name] = body

    if target != 'c':
        directory = Path(xbind_typedefs) if xbind_typedefs is not None else XBIND_TYPEDEFS
        defaults = _xbind_types(directory, target)
        boolean, floating, string, unit, integer = _XBIND_NATIVE[target]
        converters = {'_Bool': boolean, 'float': floating, 'double': floating,
                      'const char *': string, 'void': unit}
        for entry in types.values():
            c_type = entry['c']
            mapped = defaults.get(c_type)
            if mapped is None and entry.get('repr') in ('signed', 'unsigned'):
                # XBind's integral converters are templated on the exact C type.
                # Reuse the native integer category, never substitute C int.
                base = defaults.get('int')
                if base is not None:
                    mapped = {'native': base['native']}
                    entry['xbind_typedef_required'] = True
            if mapped is None:
                raise ValueError(f'missing XBind {target} typedef for {c_type}')
            if mapped['native'] != converters.get(c_type, integer):
                raise ValueError(f'incompatible XBind {target} converter for {c_type}')
            if mapped.get('direction', entry.get('direction')) != entry.get('direction'):
                raise ValueError(f'incompatible XBind {target} direction for {c_type}')
            if c_type == 'const char *' and mapped.get('ownership') != 'borrowed':
                raise ValueError(f'XBind {target} const char * must be borrowed')
            for key, value in mapped.items():
                if key in entry and entry[key] != value:
                    raise ValueError(f'conflicting XBind {target} {key} for {c_type}')
                entry[key] = value

    resolved = set(types)
    for name in aliases:
        trail = {}
        base = name
        while base in aliases and base not in resolved:
            if base in trail:
                raise ValueError(f'cyclic type alias: {base}')
            trail[base] = None
            base = aliases[base]
        if base in types:
            for alias in reversed(trail):
                types[alias] = dict(types[base], alias_of=aliases[alias])
        resolved.update(trail)
    return {'target': target, 'types': types}


def make_typemap(export, target=None, *, xbind_typedefs=None):
    """Index all exported declarations without changing their type expressions."""
    if not isinstance(export, dict):
        raise ValueError('export must be a JSON object')
    if not isinstance(export.get('module'), str):
        raise ValueError('export module must be a string')
    declarations = export.get('declarations')
    if not isinstance(declarations, list):
        raise ValueError('export declarations must be an array')
    symbols = {}
    for declaration in declarations:
        if not isinstance(declaration, dict):
            raise ValueError('each declaration must be an object')
        name = declaration.get('name')
        if not isinstance(name, str) or not name:
            raise ValueError('each declaration must have a nonempty string name')
        if name in symbols:
            raise ValueError(f'duplicate declaration: {name}')
        if not isinstance(declaration.get('kind'), str) or 'type' not in declaration:
            raise ValueError(f'declaration {name} must have kind and type')
        symbols[name] = {key: value for key, value in declaration.items() if key != 'name'}
    mapping = {
        'format': 'typus-typemap',
        'version': 1,
        'module': export['module'],
        'symbols': symbols,
        'metadata': {key: value for key, value in export.items()
                     if key not in ('module', 'declarations')},
    }
    if xbind_typedefs is not None and (target is None or target == 'c'):
        raise ValueError('XBind typedefs require a Lua, Python, or Ruby target')
    if target is not None:
        mapping['abi'] = _abi_map(symbols, target, xbind_typedefs)
    return mapping


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument('--book', help='check and export a Typus book')
    source.add_argument('--export', help='read an existing emit JSON file (default: stdin)')
    parser.add_argument('--target', choices=ABI_TARGETS, help='include ABI mappings for this target')
    parser.add_argument('--xbind-typedefs', type=Path,
                        help='directory containing XBind default typedef files')
    args = parser.parse_args(argv)
    try:
        if args.book:
            executable = Path(__file__).resolve().with_name('typus')
            result = subprocess.run([sys.executable, str(executable), 'emit', args.book],
                                    text=True, capture_output=True, check=False)
            if result.returncode:
                raise ValueError('typus emit failed: ' + result.stderr.strip())
            export = json.loads(result.stdout)
        elif args.export:
            with open(args.export, encoding='utf-8') as stream:
                export = json.load(stream)
        else:
            export = json.load(sys.stdin)
        mapping = make_typemap(export, args.target, xbind_typedefs=args.xbind_typedefs)
        json.dump(mapping, sys.stdout, indent=2, ensure_ascii=False)
        sys.stdout.write('\n')
    except (OSError, ValueError) as error:
        print(f'typus_typemap: {error}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
