"""Printer for the ECMAScript AST subset emitted by the functional backend."""

import base64
import json


def node(type_, **fields):
    return {'type': type_, **fields}


def identifier(name):
    return node('Identifier', name=name)


def quoted(value):
    return json.dumps(value, ensure_ascii=True).replace('<', r'\u003c')


def literal(value):
    return node('Literal', value=value, raw=quoted(value))


_BASE64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'


def vlq(number):
    value = -2 * number + 1 if number < 0 else 2 * number
    digits = []
    while value >= 32:
        digits.append(_BASE64[(value & 31) | 32])
        value >>= 5
    digits.append(_BASE64[value])
    return ''.join(digits)


class Printer:
    def __init__(self):
        self.parts = []
        self.rows = [{}]
        self.column = 0
        self.origin = None

    def write(self, text):
        self.parts.append(text)
        # All renderings are ASCII so bytes, characters and UTF-16 units agree.
        lines = text.split('\n')
        if len(lines) == 1:
            self.column += len(text)
        else:
            self.rows.extend({} for _ in lines[1:])
            self.column = len(lines[-1])

    def mark(self):
        self.rows[-1][self.column] = self.origin

    def visit(self, ast):
        previous = self.origin
        if 'loc' in ast:
            loc = ast['loc']
            self.origin = (loc['source'], loc['start']['line'] - 1, loc['start']['column'])
            self.mark()
        getattr(self, ast['type'])(ast)
        if self.origin != previous:
            self.origin = previous
            self.mark()

    def items(self, nodes, separator):
        for index, ast in enumerate(nodes):
            if index:
                self.write(separator)
            self.visit(ast)

    def Program(self, ast):
        self.items(ast['body'], '\n')
        self.write('\n')

    def ImportDeclaration(self, ast):
        self.write('import { ')
        self.items(ast['specifiers'], ', ')
        self.write(' } from ')
        self.visit(ast['source'])
        self.write(';')

    def ExportNamedDeclaration(self, ast):
        self.write('export { ')
        self.items(ast['specifiers'], ', ')
        self.write(' };')

    def ImportSpecifier(self, ast):
        self.visit(ast['imported'])
        self.write(' as ')
        self.visit(ast['local'])

    def ExportSpecifier(self, ast):
        self.visit(ast['local'])
        self.write(' as ')
        self.visit(ast['exported'])

    def Identifier(self, ast):
        self.write(ast['name'])

    def Literal(self, ast):
        if 'bigint' in ast:
            self.write('(' + ast['raw'] + ')')
        else:
            self.write(ast['raw'])

    def VariableDeclaration(self, ast):
        self.write(ast['kind'] + ' ')
        self.items(ast['declarations'], ', ')
        self.write(';')

    def VariableDeclarator(self, ast):
        self.visit(ast['id'])
        self.write(' = ')
        self.visit(ast['init'])

    def UnaryExpression(self, ast):
        if ast['operator'] == '-':
            self.write('(-' + ast['argument']['raw'] + ')')
            return
        self.write('(void ')
        self.visit(ast['argument'])
        self.write(')')

    def BinaryExpression(self, ast):
        self.write('(')
        self.visit(ast['left'])
        self.write(' ')
        self.mark()
        self.write(ast['operator'] + ' ')
        self.visit(ast['right'])
        self.write(')')

    LogicalExpression = BinaryExpression

    def ConditionalExpression(self, ast):
        self.write('(')
        self.visit(ast['test'])
        self.write(' ? ')
        self.visit(ast['consequent'])
        self.write(' : ')
        self.visit(ast['alternate'])
        self.write(')')

    def CallExpression(self, ast):
        self.write('(')
        self.visit(ast['callee'])
        self.mark()
        self.write(')(')
        self.items(ast['arguments'], ', ')
        self.write(')')

    def FunctionExpression(self, ast):
        self.write('(function ')
        if ast['id'] is not None:
            self.visit(ast['id'])
        self.write('(')
        self.items(ast['params'], ', ')
        self.write(') ')
        self.visit(ast['body'])
        self.write(')')

    def ArrowFunctionExpression(self, ast):
        self.write('(')
        self.items(ast['params'], ', ')
        self.write(') => ')
        self.visit(ast['body'])

    def BlockStatement(self, ast):
        self.write('{ ')
        self.items(ast['body'], ' ')
        self.write(' }')

    def IfStatement(self, ast):
        self.write('if (')
        self.visit(ast['test'])
        self.write(') ')
        self.visit(ast['consequent'])
        self.write(' else ')
        self.visit(ast['alternate'])

    def WhileStatement(self, ast):
        self.write('while (')
        self.visit(ast['test'])
        self.write(') ')
        self.visit(ast['body'])

    def ReturnStatement(self, ast):
        self.write('return ')
        self.visit(ast['argument'])
        self.write(';')

    def ContinueStatement(self, ast):
        self.write('continue;')

    def ExpressionStatement(self, ast):
        self.visit(ast['expression'])
        self.write(';')

    def AssignmentExpression(self, ast):
        self.visit(ast['left'])
        self.write(' = ')
        self.visit(ast['right'])

    def ArrayExpression(self, ast):
        self.write('([')
        self.items(ast['elements'], ', ')
        self.write('])')

    def MemberExpression(self, ast):
        self.visit(ast['object'])
        self.write('[')
        self.visit(ast['property'])
        self.write(']')

    def SwitchStatement(self, ast):
        self.write('switch (')
        self.visit(ast['discriminant'])
        self.write(') { ')
        self.items(ast['cases'], ' ')
        self.write(' }')

    def SwitchCase(self, ast):
        if ast['test'] is None:
            self.write('default: ')
        else:
            self.write('case ')
            self.visit(ast['test'])
            self.write(': ')
        self.items(ast['consequent'], ' ')

    def ThrowStatement(self, ast):
        self.write('throw ')
        self.visit(ast['argument'])
        self.write(';')

    def NewExpression(self, ast):
        self.write('new ')
        self.visit(ast['callee'])
        self.write('(')
        self.items(ast['arguments'], ', ')
        self.write(')')

    def source_map(self):
        sources = {}
        rows = []
        previous_source = previous_line = previous_column = 0
        for row in self.rows:
            segments = []
            previous_generated = 0
            previous_origin = None
            for generated, origin in row.items():
                if origin == previous_origin:
                    continue
                segment = vlq(generated - previous_generated)
                previous_generated = generated
                previous_origin = origin
                if origin is not None:
                    path, line, column = origin
                    source = sources.setdefault(path, len(sources))
                    segment += vlq(source - previous_source)
                    segment += vlq(line - previous_line) + vlq(column - previous_column)
                    previous_source, previous_line, previous_column = source, line, column
                segments.append(segment)
            rows.append(','.join(segments))
        if not sources:
            return ''
        data = {'version': 3, 'sources': list(sources), 'names': [], 'mappings': ';'.join(rows)}
        encoded = base64.b64encode(json.dumps(data, separators=(',', ':')).encode('ascii')).decode('ascii')
        return '//# sourceMappingURL=data:application/json;base64,' + encoded + '\n'


def render(ast):
    printer = Printer()
    printer.visit(ast)
    return ''.join(printer.parts) + printer.source_map()
