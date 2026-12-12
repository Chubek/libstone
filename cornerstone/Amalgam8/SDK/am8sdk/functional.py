"""Checked functional-v1 AMIR profile for ES modules. No source-text escapes."""
import json
import re
from .amir import AmirError


IDENTIFIER = re.compile(r'[A-Za-z_][A-Za-z_0-9]*')


def require(ok, message):
    if not ok:
        raise AmirError(message)


def name(value):
    require(isinstance(value, str) and IDENTIFIER.fullmatch(value),
            'expected an identifier')
    return value


def quoted(value):
    require(isinstance(value, str), 'expected string')
    return json.dumps(value, ensure_ascii=True).replace('<', r'\u003c')


def export_name(value):
    require(isinstance(value, str) and not any(0xD800 <= ord(c) <= 0xDFFF for c in value),
            'expected a Unicode scalar export name')
    return value if IDENTIFIER.fullmatch(value) else quoted(value)


def sequence(value):
    require(isinstance(value, list), 'expected array')
    return value


class Compiler:
    def __init__(self):
        self.types = {'int', 'bool', 'string', 'unit'}
        self.sums = {}
        self.serial = 0

    def fresh(self):
        self.serial += 1
        return '$v' + str(self.serial)

    def check_type(self, ty):
        if isinstance(ty, str):
            require(ty in self.types, 'unknown type ' + ty)
        else:
            require(len(sequence(ty)) == 2, 'expected [argument, result] type')
            for part in ty:
                self.check_type(part)
        return ty

    def expr(self, node, env):
        require(sequence(node) and isinstance(node[0], str), 'expected expression')
        op, *args = node
        arity = {'int': 1, 'bool': 1, 'string': 1, 'unit': 0, 'var': 1,
                 'lambda': 3, 'apply': 2, 'let': 3, 'if': 3, 'binary': 3,
                 'variant': 3, 'match': 2, 'rec': 5}
        require(arity.get(op) == len(args), 'unknown form or wrong arity: ' + op)

        def checked(e, expected):
            ty, js = self.expr(e, env)
            require(ty == expected, f'{op}: expected {expected}, got {ty}')
            return js

        if op == 'unit':
            return op, '(void 0)'
        a = args[0]
        if op == 'int':
            require(isinstance(a, str) and re.fullmatch(r'-?(0|[1-9][0-9]*)', a),
                    'expected canonical decimal')
            return op, '(' + a + 'n)'
        if op == 'bool':
            require(type(a) is bool, 'expected boolean')
            return op, json.dumps(a)
        if op == 'string':
            return op, quoted(a)
        if op == 'var':
            require(name(a) in env, 'unbound name ' + a)
            return env[a]
        if op == 'let':
            ty, value = self.expr(args[1], env)
            local = self.fresh()
            result, body = self.expr(args[2], {**env, name(a): (ty, local)})
            return result, f'(({local}) => {body})({value})'
        if op in ('lambda', 'rec'):
            result = None
            param, ty = args[-3], self.check_type(args[-2])
            local = self.fresh()
            scope = dict(env)
            fn = ''
            if op == 'rec':
                result = self.check_type(args[1])
                require(a != param, 'recursive name shadows parameter')
                fn = self.fresh()
                scope[name(a)] = ([ty, result], fn)
            scope[name(param)] = (ty, local)
            actual, body = self.expr(args[-1], scope)
            require(not fn or actual == result, 'recursive result type mismatch')
            return [ty, actual], f'(function {fn}({local}) {{ return {body}; }})'
        if op == 'apply':
            ty, fn = self.expr(a, env)
            require(isinstance(ty, list), 'apply requires a function')
            return ty[1], f'({fn})({checked(args[1], ty[0])})'
        if op == 'if':
            test = checked(a, 'bool')
            ty, yes = self.expr(args[1], env)
            return ty, f'({test} ? {yes} : {checked(args[2], ty)})'
        if op == 'binary':
            require(a in ('+', '-', '*', '/', '%', '<', '<=', '>', '>=', '===', '&&', '||'),
                    'unknown binary operator')
            operand = 'bool' if a in ('&&', '||') else 'int'
            ret = 'int' if a in ('+', '-', '*', '/', '%') else 'bool'
            return ret, f'({checked(args[1], operand)} {a} {checked(args[2], operand)})'
        if op == 'variant':
            tag = name(args[1])
            require(tag in self.sums.get(name(a), {}), 'unknown constructor ' + tag)
            value = checked(args[2], self.sums[a][tag])
            return a, f'([{quoted(tag)}, {value}])'

        ty, subject = self.expr(a, env)
        require(isinstance(ty, str) and ty in self.sums, 'expected variant')
        pending = dict(self.sums[ty])
        tmp = self.fresh()
        cases = []
        result = None
        for arm in sequence(args[1]):
            require(len(sequence(arm)) == 3, 'expected [tag, binder, body]')
            tag, binder, body = arm
            require(name(tag) in pending, 'duplicate or unknown case ' + tag)
            scope = {**env, name(binder): (pending.pop(tag), tmp + '[1]')}
            actual, js = self.expr(body, scope)
            require(result is None or actual == result, 'case result type mismatch')
            result = actual
            cases.append(f'case {quoted(tag)}: return {js};')
        require(not pending, 'missing cases: ' + ', '.join(pending))
        return result, ('((' + tmp + ') => { switch (' + tmp + '[0]) { ' +
                        ' '.join(cases) + ' default: throw new TypeError("invalid tag"); } })(' +
                        subject + ')')

    def emit(self, unit):
        require(isinstance(unit, dict) and unit.get('source_semantics') == 'functional-v1',
                'expected functional-v1')
        require(not set(unit) - {'source_semantics', 'opaque_types', 'variants', 'imports',
                                'bindings', 'exports'}, 'unknown functional unit field')
        self.sums = unit.get('variants', {})
        require(isinstance(self.sums, dict), 'expected variant map')
        for ty in sequence(unit.get('opaque_types', [])) + list(self.sums):
            require(name(ty) not in self.types, 'duplicate type ' + ty)
            self.types.add(ty)
        for tags in self.sums.values():
            require(isinstance(tags, dict) and tags, 'empty or invalid variant')
            for tag, payload in tags.items():
                name(tag)
                self.check_type(payload)
        env, lines = {}, []
        for item in sequence(unit.get('imports', [])):
            require(len(sequence(item)) == 4, 'expected [local, module, export, type]')
            key, module, symbol, ty = item
            require(name(key) not in env and module, 'duplicate import or empty module')
            local = self.fresh()
            env[key] = (self.check_type(ty), local)
            lines.append(f'import {{ {name(symbol)} as {local} }} from {quoted(module)};')
        for item in sequence(unit.get('bindings')):
            require(len(sequence(item)) == 2, 'expected [binding, expression]')
            key, expr = item
            require(name(key) not in env, 'duplicate binding ' + key)
            try:
                ty, value = self.expr(expr, env)
            except AmirError as exc:
                raise AmirError(f'{key}: {exc}') from exc
            local = self.fresh()
            env[key] = (ty, local)
            lines.append(f'const {local} = {value};')
        exports = {}
        for entry in sequence(unit.get('exports')):
            if isinstance(entry, str):
                key, public = entry, entry
            else:
                require(len(sequence(entry)) == 2, 'expected export name or [local, public]')
                key, public = entry
            rendered = export_name(public)
            require(name(key) in env and public not in exports,
                    'unknown or duplicate export ' + rendered)
            exports[public] = env[key][1] + ' as ' + rendered
        lines.append('export { ' + ', '.join(exports.values()) + ' };')
        return '\n'.join(lines) + '\n'


def emit_functional(unit, target):
    """Emit a checked, strict functional unit for a supported ES target."""
    require(target.id in ('JavaScript', 'Node') and
            'functional-v1' in target.data.get('semantic_profiles', []),
            'target lacks functional-v1 support')
    try:
        return Compiler().emit(unit)
    except RecursionError as exc:
        raise AmirError('functional unit exceeds nesting limit') from exc
