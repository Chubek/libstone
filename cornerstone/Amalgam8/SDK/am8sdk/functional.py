"""Checked functional-v1 AMIR profile for ES modules. No source-text escapes."""
import re
from .amir import AmirError
from .ecmascript import identifier, literal, node, render


IDENTIFIER = re.compile(r'[A-Za-z_][A-Za-z_0-9]*')


def require(ok, message):
    if not ok:
        raise AmirError(message)


def name(value):
    require(isinstance(value, str) and IDENTIFIER.fullmatch(value),
            'expected an identifier')
    return value


def export_name(value):
    require(isinstance(value, str) and not any(0xD800 <= ord(c) <= 0xDFFF for c in value),
            'expected a Unicode scalar export name')
    return identifier(value) if IDENTIFIER.fullmatch(value) else literal(value)


def sequence(value):
    require(isinstance(value, list), 'expected array')
    return value


def located(ast, original):
    return {**ast, 'loc': original['loc']} if 'loc' in original else ast


def location(value):
    require(len(sequence(value)) == 5, 'expected [source, line, column, endLine, endColumn]')
    source, *coordinates = value
    require(isinstance(source, str) and source, 'expected a nonempty source path')
    require(all(type(n) is int and 0 <= n < 2**31 for n in coordinates),
            'expected nonnegative source coordinates')
    line, column, end_line, end_column = coordinates
    require((line, column) <= (end_line, end_column), 'inverted source span')
    return {'source': source, 'start': {'line': line + 1, 'column': column},
            'end': {'line': end_line + 1, 'column': end_column}}


def block(statements):
    return node('BlockStatement', body=statements)


def returns(value):
    return node('ReturnStatement', argument=value)


def bind(local, value, kind='const'):
    return node('VariableDeclaration', kind=kind,
                declarations=[node('VariableDeclarator', id=local, init=value)])


def invoke(callee, *arguments):
    return node('CallExpression', callee=callee, arguments=list(arguments), optional=False)


def arrow(params, body, expression=True):
    return node('ArrowFunctionExpression', id=None, params=params, body=body,
                expression=expression, generator=False, **{'async': False})


def function(fn, param, body):
    return node('FunctionExpression', id=fn, params=[param], body=block([returns(body)]),
                expression=False, generator=False, **{'async': False})


def subscript(value, index):
    return node('MemberExpression', object=value, property=literal(index),
                computed=True, optional=False)


def array(*items):
    return node('ArrayExpression', elements=list(items))


def property_of(value, key):
    return node('MemberExpression', object=value, property=literal(key),
                computed=True, optional=False)


class Compiler:
    def __init__(self):
        self.types = {'int', 'bool', 'string', 'unit'}
        self.sums = {}
        self.serial = 0
        self.rec_lambdas = []
        self.local_initializers = {}

    def fresh(self):
        self.serial += 1
        return identifier('$v' + str(self.serial))

    def check_type(self, ty):
        if isinstance(ty, str):
            require(ty in self.types, 'unknown type ' + ty)
        else:
            require(len(sequence(ty)) == 2, 'expected [argument, result] type')
            for part in ty:
                self.check_type(part)
        return ty

    def expr(self, node, env):
        origin = None
        while sequence(node) and node[0] == 'loc':
            require(len(node) == 3, 'wrong arity: loc')
            origin = location(node[1])
            node = node[2]
        ty, ast = self.expression(node, env)
        if origin is not None:
            ast = {**ast, 'loc': origin}
        if self.rec_lambdas and node[0] == 'lambda':
            self.rec_lambdas[-1].append(ast)
        return ty, ast

    def expression(self, expression, env):
        require(sequence(expression) and isinstance(expression[0], str), 'expected expression')
        op, *args = expression
        arity = {'int': 1, 'bool': 1, 'string': 1, 'unit': 0, 'var': 1,
                 'lambda': 3, 'apply': 2, 'let': 3, 'let*': 2, 'if': 3, 'binary': 3,
                 'variant': 3, 'match': 2, 'rec': 5}
        require(arity.get(op) == len(args), 'unknown form or wrong arity: ' + op)

        def checked(e, expected):
            ty, js = self.expr(e, env)
            require(ty == expected, f'{op}: expected {expected}, got {ty}')
            return js

        if op == 'unit':
            return op, node('UnaryExpression', operator='void', prefix=True, argument=literal(0))
        a = args[0]
        if op == 'int':
            require(isinstance(a, str) and re.fullmatch(r'-?(0|[1-9][0-9]*)', a),
                    'expected canonical decimal')
            negative = a.startswith('-')
            digits = a[1:] if negative else a
            value = node('Literal', value=None, bigint=digits, raw=digits + 'n')
            if negative:
                value = node('UnaryExpression', operator='-', prefix=True, argument=value)
            return op, value
        if op == 'bool':
            require(type(a) is bool, 'expected boolean')
            return op, literal(a)
        if op == 'string':
            require(isinstance(a, str), 'expected string')
            return op, literal(a)
        if op == 'var':
            require(name(a) in env, 'unbound name ' + a)
            return env[a]
        if op == 'let':
            ty, value = self.expr(args[1], env)
            local = self.fresh()
            self.local_initializers[local['name']] = value
            result, body = self.expr(args[2], {**env, name(a): (ty, local)})
            return result, invoke(arrow([local], body), value)
        if op == 'let*':
            scope = dict(env)
            statements = []
            for binding in sequence(a):
                require(len(sequence(binding)) == 2, 'expected [binding, expression]')
                key, value = binding
                ty, init = self.expr(value, scope)
                local = self.fresh()
                self.local_initializers[local['name']] = init
                scope[name(key)] = (ty, local)
                statements.append(bind(local, init))
            result, body = self.expr(args[1], scope)
            if not statements:
                return result, body
            closure = arrow([], block(statements + [returns(body)]), expression=False)
            return result, node('CallExpression', callee=closure, arguments=[], optional=False)
        if op in ('lambda', 'rec'):
            result = None
            param, ty = args[-3], self.check_type(args[-2])
            local = self.fresh()
            scope = dict(env)
            fn = None
            if op == 'rec':
                result = self.check_type(args[1])
                require(a != param, 'recursive name shadows parameter')
                fn = self.fresh()
                scope[name(a)] = ([ty, result], fn)
            scope[name(param)] = (ty, local)
            if fn is None:
                actual, body = self.expr(args[-1], scope)
                return [ty, actual], function(None, local, body)
            self.rec_lambdas.append([])
            try:
                actual, body = self.expr(args[-1], scope)
            finally:
                candidates = self.rec_lambdas.pop()
            require(actual == result, 'recursive result type mismatch')
            ast = function(fn, local, body)
            loop = self.tail_loop(ast)
            return [ty, actual], self.tail_trampoline(ast, candidates, loop)
        if op == 'apply':
            ty, fn = self.expr(a, env)
            require(isinstance(ty, list), 'apply requires a function')
            return ty[1], invoke(fn, checked(args[1], ty[0]))
        if op == 'if':
            test = checked(a, 'bool')
            ty, yes = self.expr(args[1], env)
            return ty, node('ConditionalExpression', test=test, consequent=yes,
                            alternate=checked(args[2], ty))
        if op == 'binary':
            require(a in ('+', '-', '*', '/', '%', '<', '<=', '>', '>=', '===', '&&', '||'),
                    'unknown binary operator')
            operand = 'bool' if a in ('&&', '||') else 'int'
            ret = 'int' if a in ('+', '-', '*', '/', '%') else 'bool'
            kind = 'LogicalExpression' if a in ('&&', '||') else 'BinaryExpression'
            return ret, node(kind, operator=a, left=checked(args[1], operand),
                             right=checked(args[2], operand))
        if op == 'variant':
            tag = name(args[1])
            require(tag in self.sums.get(name(a), {}), 'unknown constructor ' + tag)
            value = checked(args[2], self.sums[a][tag])
            return a, node('ArrayExpression', elements=[literal(tag), value])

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
            scope = {**env, name(binder): (pending.pop(tag), subscript(tmp, 1))}
            actual, js = self.expr(body, scope)
            require(result is None or actual == result, 'case result type mismatch')
            result = actual
            cases.append(node('SwitchCase', test=literal(tag), consequent=[returns(js)]))
        require(not pending, 'missing cases: ' + ', '.join(pending))
        bad_tag = node('NewExpression', callee=identifier('TypeError'),
                       arguments=[literal('invalid tag')])
        cases.append(node('SwitchCase', test=None,
                          consequent=[node('ThrowStatement', argument=bad_tag)]))
        dispatch = node('SwitchStatement', discriminant=subscript(tmp, 0), cases=cases)
        return result, invoke(arrow([tmp], block([dispatch]), expression=False), subject)

    def tail_loop(self, ast):
        """Loop only for saturated calls to this exact lexical self binding."""
        self_name = ast['id']['name']
        functions = [ast]
        body = ast['body']['body'][0]['argument']
        # A leading chain of lambdas has no computation between arguments.
        # Keep the original curried interface and put the loop inside its last layer.
        while body['type'] == 'FunctionExpression' and body['id'] is None:
            functions.append(body)
            body = body['body']['body'][0]['argument']
        params = [fn['params'][0] for fn in functions]
        slots = [self.fresh() for _ in params]

        def restart(call):
            args = self.tail_arguments(call, self_name, {})
            if args is not None and len(args) == len(slots):
                return self.tail_advance(call, args, slots)
            return None

        tail = self.tail_statements(body, restart, returns)
        if tail is None:
            self.serial -= len(slots)
            return None
        loop_body = [bind(param, slot) for param, slot in zip(params, slots)] + tail
        loop = node('WhileStatement', test=literal(True), body=block(loop_body))
        # A fresh const per iteration preserves captures, even when a closure
        # created in one iteration is passed to the next iteration.
        functions[-1]['body'] = block([bind(slot, param, 'let')
                                       for slot, param in zip(slots, params)] + [loop])
        return functions[-1]

    def tail_trampoline(self, ast, candidates, loop):
        if not candidates:
            return ast
        serial = self.serial
        steps = self.fresh()
        self_name = ast['id']['name']

        def finish(value):
            return returns(array(value))

        def restart(call):
            args = self.tail_arguments(call, self_name, self.local_initializers)
            if args is None or len(args) < 2:
                return None
            # Evaluate the real curried prefix before the last operand. It
            # can compute, trap, or return an ordinary foreign function. ANF
            # may already have evaluated it; never replay its initializer.
            callee, argument, step = (self.fresh() for _ in range(3))
            found = invoke(property_of(steps, 'get'), callee)
            result = node('ConditionalExpression', test=step,
                          consequent=array(step, argument),
                          alternate=array(invoke(callee, argument)))
            return [located(block([
                bind(callee, call['callee']), bind(argument, call['arguments'][0]),
                bind(step, found), returns(result),
            ]), call)]

        changed = False
        for closure in candidates:
            if closure is loop:
                continue
            body = closure['body']['body'][0]['argument']
            tail = self.tail_statements(body, restart, finish)
            if tail is not None:
                self.wrap_tail_step(closure, tail, steps)
                changed = True
        if not changed:
            self.serial = serial
            return ast
        initialize = node('NewExpression', callee=identifier('WeakMap'), arguments=[])
        return invoke(arrow([], block([bind(steps, initialize), returns(ast)]), expression=False))

    def wrap_tail_step(self, closure, tail, steps):
        # Each accepted prefix produces a new closure carrying its own
        # captured values. A private map associates it with one loop step.
        param = closure['params'][0]
        step, public, progress, next_step = (self.fresh() for _ in range(4))
        advance = node('AssignmentExpression', operator='=', left=progress,
                       right=invoke(next_step, subscript(progress, 1)))
        loop = node('WhileStatement', test=node(
            'BinaryExpression', operator='===', left=property_of(progress, 'length'),
            right=literal(2)),
            body=block([bind(next_step, subscript(progress, 0)),
                        node('ExpressionStatement', expression=advance)]))
        wrapper = function(None, param, subscript(progress, 0))
        wrapper['body']['body'][:0] = [bind(progress, invoke(step, param), 'let'), loop]
        factory = arrow([], block([
            bind(step, arrow([param], block(tail), expression=False)),
            bind(public, wrapper),
            node('ExpressionStatement', expression=invoke(property_of(steps, 'set'), public, step)),
            returns(public),
        ]), expression=False)
        # Creating the closure registers its step without consuming an argument.
        replacement = located(invoke(factory), closure)
        closure.clear()
        closure.update(replacement)

    def tail_statements(self, ast, restart, finish):
        """Turn tail contexts containing a self call into statements."""
        kind = ast['type']
        if kind == 'ConditionalExpression':
            yes = self.tail_statements(ast['consequent'], restart, finish)
            no = self.tail_statements(ast['alternate'], restart, finish)
            if yes is not None or no is not None:
                branch = node('IfStatement', test=ast['test'],
                              consequent=block(yes or [finish(ast['consequent'])]),
                              alternate=block(no or [finish(ast['alternate'])]))
                return [located(branch, ast)]
        if kind == 'LogicalExpression':
            rhs = self.tail_statements(ast['right'], restart, finish)
            if rhs is not None:
                if ast['operator'] == '&&':
                    yes, no = rhs, [finish(literal(False))]
                else:
                    yes, no = [finish(literal(True))], rhs
                branch = node('IfStatement', test=ast['left'],
                              consequent=block(yes), alternate=block(no))
                return [located(branch, ast)]
        if kind != 'CallExpression':
            return None

        callee = ast['callee']
        if callee['type'] == 'ArrowFunctionExpression':
            # Only the compiler's binding and match IIFEs use arrows. They contain
            # no user-visible function boundary, so they can be opened in tail position.
            tail = self.tail_iife(callee, restart, finish)
            if tail is not None:
                bindings = [bind(param, arg) for param, arg in zip(callee['params'], ast['arguments'])]
                return [located(block(bindings + tail), ast)]
            return None

        return restart(ast)

    def tail_arguments(self, call, self_name, initializers):
        """Find a self application through immutable lexical initializers."""
        args = []
        cursor = call
        while True:
            if cursor['type'] == 'CallExpression' and len(cursor['arguments']) == 1:
                args.append(cursor['arguments'][0])
                cursor = cursor['callee']
            elif cursor['type'] == 'Identifier':
                key = cursor['name']
                if key == self_name:
                    return list(reversed(args))
                if key not in initializers:
                    return None
                cursor = initializers[key]
            else:
                return None

    def tail_advance(self, ast, args, slots):
        # Evaluate all arguments against the previous iteration's immutable
        # bindings, then replace the mutable loop state.
        temporaries = [self.fresh() for _ in args]
        evaluate = [bind(temp, arg) for temp, arg in zip(temporaries, args)]
        advance = [node('ExpressionStatement', expression=node('AssignmentExpression',
                        operator='=', left=slot, right=temp))
                   for slot, temp in zip(slots, temporaries)]
        return [located(block(evaluate + advance + [node('ContinueStatement', label=None)]), ast)]

    def tail_iife(self, closure, restart, finish):
        body = closure['body']
        if closure['expression']:
            return self.tail_statements(body, restart, finish)
        statements = body['body']
        last = statements[-1]
        if last['type'] == 'ReturnStatement':
            tail = self.tail_statements(last['argument'], restart, finish)
            return statements[:-1] + tail if tail is not None else None

        cases = []
        changed = False
        for case in last['cases']:
            stmt = case['consequent'][0]
            branch = None
            if stmt['type'] == 'ReturnStatement':
                branch = self.tail_statements(stmt['argument'], restart, finish)
                if branch is None:
                    stmt = finish(stmt['argument'])
            changed |= branch is not None
            cases.append({**case, 'consequent': [block(branch)] if branch else [stmt]})
        return [{**last, 'cases': cases}] if changed else None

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
        env, body = {}, []
        imports = {}
        for item in sequence(unit.get('imports', [])):
            require(len(sequence(item)) == 4, 'expected [local, module, export, type]')
            key, module, symbol, ty = item
            require(name(key) not in env and module, 'duplicate import or empty module')
            local = self.fresh()
            env[key] = (self.check_type(ty), local)
            require(isinstance(module, str), 'expected string module specifier')
            specifier = node('ImportSpecifier', imported=identifier(name(symbol)), local=local)
            imports.setdefault(module, []).append(specifier)
        for module, specifiers in imports.items():
            body.append(node('ImportDeclaration', specifiers=specifiers, source=literal(module)))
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
            body.append(bind(local, value))
        exports = {}
        for entry in sequence(unit.get('exports')):
            if isinstance(entry, str):
                key, public = entry, entry
            else:
                require(len(sequence(entry)) == 2, 'expected export name or [local, public]')
                key, public = entry
            rendered = export_name(public)
            require(name(key) in env and public not in exports,
                    'unknown or duplicate export ' + public)
            exports[public] = node('ExportSpecifier', local=env[key][1], exported=rendered)
        body.append(node('ExportNamedDeclaration', declaration=None, source=None,
                         specifiers=list(exports.values())))
        return node('Program', sourceType='module', body=body)


def functional_ast(unit, target):
    """Build a checked ECMAScript AST for a strict functional unit."""
    require(target.id in ('JavaScript', 'Node') and
            'functional-v1' in target.data.get('semantic_profiles', []),
            'target lacks functional-v1 support')
    try:
        return Compiler().emit(unit)
    except RecursionError as exc:
        raise AmirError('functional unit exceeds nesting limit') from exc


def emit_functional(unit, target):
    """Emit a checked, strict functional unit for a supported ES target."""
    try:
        return render(functional_ast(unit, target))
    except RecursionError as exc:
        raise AmirError('functional unit exceeds nesting limit') from exc
