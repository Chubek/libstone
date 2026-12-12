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
        self.assertEqual(js, sdk.adapt(self.unit, self.target))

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
