"""Tests for the standalone Typus type-map adapter."""
import json
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from typus_typemap import make_typemap


class TestTypeMap(unittest.TestCase):
    def run_tool(self, *args, input=None):
        return sp.run([sys.executable, ROOT / 'typus_typemap.py', *args],
                      cwd=ROOT, input=input, text=True, capture_output=True)

    def test_book(self):
        result = self.run_tool('--book', 'examples/Types.typ')
        self.assertEqual(result.returncode, 0, result.stderr)
        data = json.loads(result.stdout)
        self.assertEqual((data['format'], data['version'], data['module']),
                         ('typus-typemap', 1, 'Types'))
        self.assertEqual(data['symbols']['Text']['body'], 'String')
        self.assertEqual(data['symbols']['Int32']['attributes']['bits'], '32')
        self.assertEqual(data['symbols']['MkUserId']['type'], ['pi', '_', 'Int', 'UserId'])
        self.assertIn(['UInt8', 'UInt16'], data['metadata']['subtypes'])
        self.assertIn('Range', data['metadata']['refinements'])
        self.assertEqual(data['symbols']['Some']['kind'], 'constructor')

    def test_preserves_export(self):
        result = sp.run([sys.executable, 'typus', 'emit', 'examples/Peano.typ'],
                        cwd=ROOT, text=True, capture_output=True, check=True)
        original = json.loads(result.stdout)
        converted = self.run_tool(input=result.stdout)
        self.assertEqual(converted.returncode, 0, converted.stderr)
        data = json.loads(converted.stdout)
        recovered = dict(data['metadata'], module=data['module'],
                         declarations=[dict(value, name=name)
                                       for name, value in data['symbols'].items()])
        self.assertEqual(recovered, original)

    def test_invalid_export(self):
        for value in ([], {}, {'module': 'M', 'declarations': [{}]},
                      {'module': 'M', 'declarations': [
                          {'name': 'x', 'kind': 'def', 'type': 'Int'},
                          {'name': 'x', 'kind': 'def', 'type': 'Bool'}]}):
            with self.subTest(value=value):
                with self.assertRaises(ValueError):
                    make_typemap(value)
                result = self.run_tool(input=json.dumps(value))
                self.assertNotEqual(result.returncode, 0)
                self.assertNotIn('Traceback', result.stderr)
                self.assertEqual(result.stdout, '')

    def test_invalid_book(self):
        result = self.run_tool('--book', 'missing.typ')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('typus emit failed', result.stderr)
        self.assertEqual(result.stdout, '')

    def test_target_abis_preserve_the_base_map(self):
        baseline = json.loads(self.run_tool('--book', 'examples/Types.typ').stdout)
        for target, boolean, string, integer, unit in (
                ('c', None, None, None, None),
                ('lua', 'boolean', 'string', 'integer', 'nil'),
                ('python', 'bool', 'str', 'int', 'None'),
                ('ruby', 'true_or_false', 'String', 'Integer', 'nil')):
            with self.subTest(target=target):
                result = self.run_tool('--book', 'examples/Types.typ', '--target', target)
                self.assertEqual(result.returncode, 0, result.stderr)
                data = json.loads(result.stdout)
                abi = data.pop('abi')
                self.assertEqual(data, baseline)
                self.assertEqual(abi['target'], target)
                types = abi['types']
                self.assertEqual(types['Bool']['c'], '_Bool')
                self.assertEqual(types['Bool'].get('native'), boolean)
                self.assertEqual(types['Float64']['c'], 'double')
                self.assertEqual(types['Text']['alias_of'], 'String')
                self.assertEqual(types['Text']['ownership'], 'borrowed')
                self.assertEqual(types['Text'].get('native'), string)
                self.assertEqual(types['Unit']['direction'], 'return')
                self.assertEqual(types['Unit'].get('native'), unit)
                self.assertEqual(types['Int32']['c'], 'int32_t')
                self.assertEqual(types['Int32']['align'], 4)
                self.assertEqual(types['Int32'].get('native'), integer)
                self.assertEqual(types['Int32'].get('xbind_typedef_required', False),
                                 target != 'c')
                self.assertTrue({'Int', 'Char', 'UInt8', 'UInt16', 'FileHandle',
                                 'Coordinate', 'UserId', 'Month', 'Some', 'Point2D'}
                                .isdisjoint(types))

    def test_explicit_scalar_formats_and_alias_chains(self):
        export = {'module': 'Scalar', 'declarations': [
            {'name': 'Alias2', 'kind': 'alias', 'type': 'Type', 'body': 'Alias1'},
            {'name': 'Alias1', 'kind': 'alias', 'type': 'Type', 'body': 'Word'},
            {'name': 'Word', 'kind': 'primitive', 'type': 'Type',
             'attributes': {'repr': 'unsigned', 'bits': '64'}},
            {'name': 'BigEndian', 'kind': 'primitive', 'type': 'Type',
             'attributes': {'repr': 'unsigned', 'bits': '16', 'endian': 'big'}},
            {'name': 'Binary32', 'kind': 'primitive', 'type': 'Type',
             'attributes': {'repr': 'float', 'bits': '32', 'fraction': '23',
                            'exponent': '8'}},
        ]}
        types = make_typemap(export, 'python')['abi']['types']
        self.assertEqual(types['Alias2']['alias_of'], 'Alias1')
        self.assertEqual(types['Alias2']['c'], 'uint64_t')
        self.assertNotIn('BigEndian', types)
        self.assertEqual(types['Binary32']['c'], 'float')
        self.assertEqual(types['Binary32']['native'], 'float')

    def test_invalid_abi_declarations(self):
        for attributes in ([], {'bits': '16'}, {'repr': 'signed'},
                           {'repr': 'signed', 'bits': '24'},
                           {'repr': 'signed', 'bits': '8', 'align': '3'},
                           {'repr': 'signed', 'bits': '8', 'align': '2'},
                           {'repr': 'unsigned', 'bits': '8', 'endian': 'network'},
                           {'repr': 'float', 'bits': '32', 'fraction': '24'},
                           {'repr': 'unsigned', 'bits': '8', 'exponent': '3'}):
            with self.subTest(attributes=attributes):
                export = {'module': 'M', 'declarations': [
                    {'name': 'Invalid', 'kind': 'primitive', 'type': 'Type',
                     'attributes': attributes},
                ]}
                self.assertNotIn('abi', make_typemap(export))
                result = self.run_tool('--target', 'c', input=json.dumps(export))
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('primitive Invalid:', result.stderr)
                self.assertEqual(result.stdout, '')
        export = {'module': 'M', 'declarations': [
            {'name': 'A', 'kind': 'alias', 'type': 'Type', 'body': 'B'},
            {'name': 'B', 'kind': 'alias', 'type': 'Type', 'body': 'A'},
        ]}
        with self.assertRaisesRegex(ValueError, 'cyclic type alias'):
            make_typemap(export, 'c')

    def test_xbind_typedef_override_is_validated(self):
        export = {'module': 'M', 'declarations': []}
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'Python-Default.sexpr'
            path.write_text('(xbind-typedefs (target "Ruby"))', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'complete Python typedef file'):
                make_typemap(export, 'python', xbind_typedefs=directory)
            path.write_text('(xbind-typedefs (target "Python") '
                            '(map (c "_Bool") (native "float")))', encoding='utf-8')
            with self.assertRaisesRegex(ValueError, 'incompatible XBind python converter'):
                make_typemap(export, 'python', xbind_typedefs=directory)


if __name__ == '__main__':
    unittest.main()
