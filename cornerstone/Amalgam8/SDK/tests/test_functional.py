import base64
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SDK = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SDK))
import am8sdk as sdk

EXAMPLE = SDK / 'examples/functional.amir.json'


class Functional(unittest.TestCase):
    def setUp(self):
        self.target = sdk.load_target(sdk.default_targets_dir(), 'JavaScript')
        self.unit = json.loads(EXAMPLE.read_text())

    def test_bad_programs(self):
        for expr in (['apply', ['var', 'increment'], ['bool', True]],
                     ['match', ['variant', 'MaybeInt', 'None', ['unit']], []],
                     ['var', 'missing'], ['raw', 'process.exit()'],
                     ['int', '1); bad()'], ['lambda', 'v', 'unknown', ['unit']],
                     ['if', ['bool', True], ['unit'], ['int', '1']]):
            with self.subTest(expr=expr), self.assertRaises(sdk.AmirError):
                self.unit['bindings'][-1][1] = expr
                sdk.adapt(self.unit, self.target)

    def test_profile(self):
        with self.assertRaises(sdk.AmirError):
            sdk.adapt(self.unit, sdk.load_target(sdk.default_targets_dir(), 'C'))
        js = sdk.adapt_file(str(EXAMPLE), sdk.default_targets_dir(), 'JavaScript')
        self.assertNotIn('process.', js)
        self.assertNotIn('sourceMappingURL', js)
        self.assertEqual(js, sdk.adapt(self.unit, self.target))

    def test_locations_and_ast(self):
        span = ['input.ml', 5, 8, 5, 13]
        self.unit['bindings'] = [['answer', ['loc', span,
            ['binary', '/', ['int', '1'], ['int', '0']]]]]
        self.unit['exports'] = ['answer']
        tree = sdk.functional_ast(self.unit, self.target)
        self.assertEqual((tree['type'], tree['sourceType']), ('Program', 'module'))
        value = tree['body'][0]['declarations'][0]['init']
        self.assertEqual(value['type'], 'BinaryExpression')
        self.assertEqual(value['left']['bigint'], '1')
        self.assertEqual(value['loc'], {'source': 'input.ml', 'start': {'line': 6, 'column': 8},
                                        'end': {'line': 6, 'column': 13}})
        js = sdk.adapt(self.unit, self.target)
        encoded = js.split('base64,')[1].strip()
        source_map = json.loads(base64.b64decode(encoded))
        self.assertEqual(source_map['version'], 3)
        self.assertEqual(source_map['sources'], ['input.ml'])
        self.assertTrue(source_map['mappings'])
        for invalid in ([], ['', 0, 0, 0, 0], ['x', True, 0, 0, 0], ['x', 1, 0, 0, 0]):
            with self.subTest(invalid=invalid), self.assertRaises(sdk.AmirError):
                self.unit['bindings'][0][1][1] = invalid
                sdk.functional_ast(self.unit, self.target)

    @unittest.skipUnless(shutil.which('node'), 'requires Node')
    def test_mapped_trap(self):
        self.unit['bindings'] = [['test', ['lambda', 'unused', 'unit',
            ['let*', [['other', ['loc', ['other.ml', 0, 0, 0, 1], ['int', '5']]]],
             ['loc', ['input.ml', 5, 8, 5, 13],
              ['binary', '/', ['loc', ['input.ml', 5, 8, 5, 9], ['var', 'other']],
               ['loc', ['input.ml', 5, 12, 5, 13], ['int', '0']]]]]]]]
        self.unit['exports'] = ['test']
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / 'out.mjs').write_text(sdk.adapt(self.unit, self.target))
            result = subprocess.run(['node', '--enable-source-maps', '--input-type=module',
                                     '-e', 'import {test} from "./out.mjs"; test();'],
                                    cwd=root, capture_output=True, text=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('RangeError: Division by zero', result.stderr)
            self.assertIn('input.ml:6:9', result.stderr)

    @unittest.skipUnless(shutil.which('node'), 'requires Node')
    def test_curried_tail_calls(self):
        count = ['var', 'count']
        save = ['var', 'save']
        nothing = ['unit']
        next_count = ['binary', '-', count, ['int', '1']]
        capture = ['lambda', 'unused', 'unit', count]
        saved = ['if', ['binary', '===', count, ['int', '100000']], capture, save]
        next_call = ['apply', ['apply', ['var', 'again'], ['var', 'next']], ['var', 'saved']]
        body = ['if', ['binary', '===', count, ['int', '0']], ['apply', save, nothing],
                ['let*', [['next', next_count], ['saved', saved]], next_call]]
        self.unit['bindings'] = [['keep', ['rec', 'again', [['unit', 'int'], 'int'],
            'count', 'int', ['lambda', 'save', ['unit', 'int'], body]]]]
        self.unit['exports'] = ['keep']
        js = sdk.adapt(self.unit, self.target)
        self.assertIn('while (true)', js)
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / 'out.mjs').write_text(js)
            subprocess.run(['node', '--input-type=module', '-e', '''
                import {keep} from "./out.mjs";
                const start = keep(100000n);
                if (start(() => 0n) !== 100000n || start(() => 1n) !== 100000n)
                    throw Error("the loop changed a captured binding");
            '''], cwd=root, check=True)

    @unittest.skipUnless(shutil.which('node'), 'requires Node')
    def test_curried_tail_calls_with_prefix_effects(self):
        count = ['var', 'count']
        acc = ['var', 'acc']

        def integer(n):
            return ['int', str(n)]

        def at(n):
            return ['binary', '===', count, integer(n)]

        next_count = ['if', at(100001), integer(-1),
                      ['if', at(100002), integer(-2), ['binary', '-', count, integer(1)]]]
        again = ['let*', [
            ['partial', ['apply', ['var', 'again'], next_count]],
            ['last', ['apply', ['var', 'later'], acc]],
        ], ['apply', ['var', 'partial'], ['var', 'last']]]
        body = ['if', at(0), acc, again]
        fn = ['int', 'int']
        self.unit['imports'] = [
            [name, './host.mjs', name, fn]
            for name in ('prefix', 'later', 'fallback')
        ]
        self.unit['imports'].append(['choose', './host.mjs', 'choose', ['bool', [fn, [fn, fn]]]])
        choose = ['apply', ['apply', ['apply', ['var', 'choose'], at(-2)], ['var', 'fallback']],
                  ['lambda', 'acc', 'int', body]]
        self.unit['bindings'] = [['run', ['rec', 'again', fn, 'count', 'int',
            ['let', 'checked', ['apply', ['var', 'prefix'], count], choose]]]]
        self.unit['exports'] = ['run']
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / 'out.mjs').write_text(sdk.adapt(self.unit, self.target))
            (root / 'host.mjs').write_text('''
                export const log = [];
                export const choose = test => yes => no => test ? yes : no;
                export const prefix = n => {
                    if (n <= 1n) log.push(`prefix ${n}`);
                    if (n === -1n) throw RangeError("prefix trap");
                    return n;
                };
                export const later = n => {
                    if (n === 7n) log.push("last argument");
                    return n + 1n;
                };
                export function fallback(n) {
                    if (this !== undefined) throw Error("changed call receiver");
                    return n * 2n;
                }
            ''')
            subprocess.run(['node', '--input-type=module', '-e', '''
                import assert from "node:assert/strict";
                import {run} from "./out.mjs";
                import {log} from "./host.mjs";
                assert.equal(run(100000n)(0n), 100000n);
                log.length = 0;
                const partial = run(1n);
                assert.deepEqual(log, ["prefix 1"]);
                assert.equal(partial(7n), 8n);
                assert.deepEqual(log, ["prefix 1", "prefix 0", "last argument"]);
                log.length = 0;
                assert.throws(() => run(100001n)(7n), /prefix trap/);
                assert.deepEqual(log, ["prefix -1"]);
                log.length = 0;
                assert.equal(run(-2n)(7n), 14n);
                log.length = 0;
                assert.equal(run(100002n)(7n), 16n);
                assert.deepEqual(log, ["prefix -2", "last argument"]);
            '''], cwd=root, check=True, timeout=30)

    def test_coalesced_imports(self):
        self.unit['imports'] = [['one', 'first', 'x', 'int'], ['two', 'second', 'y', 'int'],
                                ['three', 'first', 'x', 'int']]
        body = sdk.functional_ast(self.unit, self.target)['body']
        imports = [entry for entry in body if entry['type'] == 'ImportDeclaration']
        self.assertEqual([entry['source']['value'] for entry in imports], ['first', 'second'])
        self.assertEqual(len(imports[0]['specifiers']), 2)

    def test_bad_export_aliases(self):
        for entries in ([['answer']], [['missing', 'valid']], [['answer', 1]],
                        [['answer', '\ud800']], ['answer', ['increment', 'answer']]):
            with self.subTest(entries=entries), self.assertRaises(sdk.AmirError):
                self.unit['exports'] = entries
                sdk.adapt(self.unit, self.target)

    @unittest.skipUnless(shutil.which('node'), 'requires Node')
    def test_export_aliases(self):
        self.unit['exports'] = ['answer', ['answer', 'café'], ['increment', 'with-dash']]
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / 'out.mjs').write_text(sdk.adapt(self.unit, self.target))
            subprocess.run(['node', '--input-type=module', '-e', '''
                import * as result from "./out.mjs";
                if (result.answer !== 42n || result["café"] !== 42n ||
                    result["with-dash"](4n) !== 5n) throw Error("wrong exports");
            '''], cwd=root, check=True)

    @unittest.skipUnless(shutil.which('node'), 'requires Node')
    def test_runtime(self):
        u = self.unit
        u['opaque_types'] = ['Token']
        u['imports'] = [['make', './host.mjs', 'make', ['string', 'Token']]]
        n = ['var', 'n']
        fact = ['rec', 'fac', 'int', 'n', 'int',
                ['if', ['binary', '===', n, ['int', '0']], ['int', '1'],
                 ['binary', '*', n, ['apply', ['var', 'fac'],
                                     ['binary', '-', n, ['int', '1']]]]]]
        u['bindings'] += [
            ['factorial', fact],
            ['token', ['apply', ['var', 'make'], ['string', '</script>']]],
            ['shadow', ['let', 'increment', ['int', '8'], ['var', 'increment']]]]
        u['exports'] += ['factorial', 'token', 'shadow']
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            (root / 'host.mjs').write_text('export const make = s => ({s});')
            (root / 'unit.json').write_text(json.dumps(u))
            for target in ('JavaScript', 'Node'):
                subprocess.run([sys.executable, '-m', 'am8sdk', 'adapt', '-t', target,
                                '--semantics', 'functional-v1', str(root / 'unit.json'),
                                '-o', str(root / 'out.mjs')], cwd=SDK, check=True)
                subprocess.run(['node', '--input-type=module', '-e', """
                    import {answer, increment, factorial, token, shadow} from './out.mjs';
                    if (answer !== 42n || increment(4n) !== 5n || factorial(6n) !== 720n
                        || token.s !== '</script>' || shadow !== 8n) throw Error('bad output');
                """], cwd=root, check=True)
