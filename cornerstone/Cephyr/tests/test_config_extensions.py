"""Cephyr.toml discovery, extension ordering, validation and permission tests."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


CEPHYR = Path(sys.argv.pop(1)).resolve()
CC = sys.argv.pop(1)
SOURCE_DIR = Path(__file__).resolve().parents[1]


class ConfigExtensions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.plugins = Path(tmp.name)
        for name, defines in (
            ("z-first.so", ["FIRST_PLUGIN"]),
            ("a-second.so", []),
            ("no-entry.so", ["NO_ENTRY"]),
            ("wrong-abi.so", ["PLUGIN_ABI=0"]),
            ("too-many-hooks.so", ["HOOK_COUNT=65"]),
        ):
            subprocess.run(
                [
                    CC, "-std=gnu11", "-shared", "-fPIC", "-I", SOURCE_DIR / "include",
                    *("-D" + define for define in defines), "-o", cls.plugins / name,
                    SOURCE_DIR / "tests/fixtures/sdk/config_plugin.c", "-ldl",
                ],
                check=True, timeout=15,
            )

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.project = self.root / "project"
        self.project.mkdir()
        self.marker = self.root / "loaded"
        self.env = dict(os.environ, CEPHYR_CONFIG_TEST_MARKER=str(self.marker),
                        PRIVATE_TEST_ENV="not granted")
        self.env.pop("CEPHYR_CONFIG", None)
        self.env.pop("CEPHYR_EXTENSION_PATH", None)

    def write_config(self, settings):
        path = self.project / "Cephyr.toml"
        path.write_text("[extensions]\n" + settings, encoding="utf-8")
        return path

    def run_cephyr(self, *args, cwd=None, source="int original;\n"):
        return subprocess.run(
            [CEPHYR, *args, "-E", "-P", "-x", "c", "-"],
            cwd=cwd or self.root, env=self.env, input=source,
            capture_output=True, text=True, timeout=8,
        )

    def use_plugin(self, name):
        shutil.copyfile(self.plugins / name, self.project / name)

    def test_config_discovery_and_precedence(self):
        unconfigured = self.root / "unconfigured"
        unconfigured.mkdir()
        cli_config = self.root / "explicit.toml"
        for path, sentinel in (
            (self.project / "Cephyr.toml", "from_cwd"),
            (self.root / "Cephyr.toml", "from_pwd"),
            (self.root / "environment.toml", "from_env"),
            (cli_config, "from_cli"),
        ):
            path.write_text(
                f'[preprocess]\ndefines = ["original={sentinel}"]\n',
                encoding="utf-8",
            )
        # PWD disagrees with the child's working directory and contains its own
        # Cephyr.toml. Neither PWD nor an ancestor is a discovery location.
        self.env["PWD"] = str(self.root)

        def check(expected, *args, cwd=self.project):
            result = self.run_cephyr(*args, cwd=cwd)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertRegex(result.stdout, rf"^\s*int\s+{expected}\s*;\s*$")

        check("from_cwd")
        self.env["CEPHYR_CONFIG"] = "../environment.toml"
        check("from_env")
        check("from_cli", "--config", cli_config)
        self.env.pop("CEPHYR_CONFIG")
        check("from_cli", f"--config={cli_config}", cwd=unconfigured)
        check("original", cwd=unconfigured)

    def test_config_names_relative_paths_and_cli_order(self):
        cfg = self.write_config(
            'search_dirs = ["scripts"]\n'
            'load = ["First", "a-second.ccamr"]\n'
        )
        scripts = self.project / "scripts"
        scripts.mkdir()
        (scripts / "not-the-canonical-file-name").write_text("""{!CephyrExtension:(v1, "First")}
            assert(not pcall(os.getenv, 'PRIVATE_TEST_ENV'))
            local count = 0
            cephyr.on('desugar', 'first', function(ctx)
                assert(ctx.text == 'int original;\\n')
                count = count + 1
                assert(count == 1)
                cephyr.report('note', 'test.order', 'configured first')
            end)
            collectgarbage('collect')
        """, encoding="utf-8")
        (self.project / "a-second.ccamr").write_text("""{!CephyrExtension:(v1, "Second")}
            cephyr.on('desugar', 'second', function(ctx)
                assert(ctx.text == 'int original;\\n')
                cephyr.report('note', 'test.order', 'configured second')
            end)
        """, encoding="utf-8")
        (self.root / "cli.ccamr").write_text("""{!CephyrExtension:(v1, "Cli")}
            cephyr.on('desugar', 'cli', function(ctx)
                assert(ctx.text == 'int original;\\n')
                cephyr.report('note', 'test.order', 'command line third')
            end)
        """, encoding="utf-8")
        self.env["CEPHYR_EXTENSION_PATH"] = "unused"
        result = self.run_cephyr("--config", cfg, "-CX=cli.ccamr")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertLess(result.stderr.index("configured first"), result.stderr.index("configured second"))
        self.assertLess(result.stderr.index("configured second"), result.stderr.index("command line third"))
        self.env["CEPHYR_CONFIG"] = str(cfg.relative_to(self.root))
        result = self.run_cephyr()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("configured second", result.stderr)
        self.assertNotIn("command line third", result.stderr)

    def test_environment_path_and_duplicate_names(self):
        scripts = self.root / "scripts"
        scripts.mkdir()
        self.env["CEPHYR_EXTENSION_PATH"] = ":missing:scripts:"
        (self.root / "local.ccamr").write_text('{!CephyrExtension:(v1, "Local")}\n')
        (scripts / "different.ccamr").write_text('{!CephyrExtension:(v1, "FromEnv")}\n')
        result = self.run_cephyr("-CX", "FromEnv")
        self.assertEqual(result.returncode, 0, result.stderr)
        result = self.run_cephyr("--extension=Local")
        self.assertIn("not found in the extension search path", result.stderr)
        result = self.run_cephyr("-CX", "FromEnv", "-CX", "./scripts/different.ccamr")
        self.assertIn("duplicate CCAMR extension name 'FromEnv'", result.stderr)
        (scripts / "duplicate").write_text('{!CephyrExtension:(v1, "FromEnv")}\n')
        result = self.run_cephyr("--extension", "FromEnv")
        self.assertIn("multiple extensions named 'FromEnv'", result.stderr)
        (scripts / "with-dot").write_text('{!CephyrExtension:(v1, "With.ccamr")}\n')
        result = self.run_cephyr("-CXWith.ccamr")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_header_required_even_for_direct_paths(self):
        script = self.root / "invalid.ccamr"
        for source in (
            "return true",
            '\n{!CephyrExtension:(v1, "Late")}',
            '-- first\n{!CephyrExtension:(v1, "Late")}',
            '{!CephyrExtension:(v2, "BadVersion")}',
            '{!CephyrExtension:(v1)}',
            '{!CephyrExtension:(v1, "")}',
            '{!CephyrExtension#target:(v1, "Targeted")}',
        ):
            with self.subTest(source=source):
                script.write_text(source)
                result = self.run_cephyr("--extension", script)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("must begin with", result.stderr)
        script.write_text('{!CephyrExtension:(v1, "Bad")}\n{!CephyrExtension:(v1, "Second")}')
        result = self.run_cephyr("--extension", script)
        self.assertIn("exactly one CephyrExtension", result.stderr)

    def test_ccamr_compiler_directive_and_callback_error(self):
        script = self.root / "directive.ccamr"
        script.write_text('''{!CephyrExtension:(v1, "Answer")}
            cephyr.directive("answer", function(ctx)
                assert(ctx.stage == "directive" and ctx.directive_name == "answer")
                local number = assert(math.tointeger(tonumber(ctx.text)), "invalid answer")
                cephyr.define_integer("cephyr_answer", number)
            end)
        ''')
        result = self.run_cephyr("--extension", script, source="#pragma cephyr answer 42\n")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("enum { cephyr_answer = 42 };", result.stdout)
        result = self.run_cephyr("--extension", script, source="#pragma cephyr answer missing\n")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cephyr.extension.callback", result.stderr)
        self.assertIn("invalid answer", result.stderr)

    def test_ccamr_serialization_and_capabilities(self):
        script = self.project / "serialize.ccamr"
        script.write_text('''{!CephyrExtension:(v1, "Serialize")}
            {!Build:(checked)}
            local directives = meta.directives()
            assert(directives[1].params[1] == "v1" and directives[1].value == "Serialize")
            assert(directives[2].name == "Build")
            local ast = meta.ast()
            local body = ast.children[2]
            local serialized = meta.serialize(ast)
            assert(serialized:find("CephyrExtension", 1, true))
            assert(meta.serialize(body):sub(1, 6) == "(block")
            assert(meta.serialize(ast, {sink="file", path="artifacts/whole.sexpr"}) == #serialized)
            local partial = meta.serialize(body, {format="json"})
            assert(meta.serialize(body, {format="json", sink="mmap",
                                        path="artifacts/part.json"}) == #partial)
        ''')
        (self.project / "artifacts").mkdir()
        result = self.run_cephyr("--extension", script, cwd=self.project)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("io capability denied", result.stderr)
        cfg = self.write_config('load = ["serialize.ccamr"]\nwrite_roots = ["artifacts"]\n')
        result = self.run_cephyr("--config", cfg, cwd=self.project)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('(value "Serialize")', (self.project / "artifacts/whole.sexpr").read_text())
        self.assertEqual(json.loads((self.project / "artifacts/part.json").read_text())[0], "block")

    def test_external_ppx_requires_permission(self):
        script = self.root / "ppx.ccamr"
        python = json.dumps(sys.executable)
        script.write_text('''{!CephyrExtension:(v1, "Transform")}
            local original = meta.serialize("return 41")
            local rewritten = ppx.rewrite(original, ''' + python + ''', "-c", [[
import sys
sys.stdout.write(sys.stdin.read().replace("(integer 41)", "(integer 42)"))
]])
            assert(meta.run_sexpr(rewritten) == 42)
        ''')
        result = self.run_cephyr("--extension", script)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("process capability denied", result.stderr)
        result = self.run_cephyr("--extension", script, "--allow-extension-ppx")
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_bad_config(self):
        for settings, message in (
            ('load = "script.ccamr"', "array of strings"),
            ("native = [12]", "only strings"),
            ('load = [""]', "must not be empty"),
            ('load = ["-"]', "not standard input"),
            ('search_dirs = ["\\u0000"]', "NUL"),
            ('lua = ["script.lua"]', "unknown configuration key"),
            ('lua_env = { VALUE = "x" }', "unknown configuration key"),
            ("allow_native_plugins = true", "unknown configuration key"),
            ("native = " + json.dumps(["plugin.so"] * 9), "too many paths"),
            ("load = " + json.dumps(["script.ccamr"] * 9), "too many entries"),
        ):
            with self.subTest(message=message):
                result = self.run_cephyr("--config", self.write_config(settings + "\n"))
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(message, result.stderr)
                self.assertEqual(result.stdout, "")

    def test_combined_extension_limit(self):
        cfg = self.write_config("load = " + json.dumps(["script.ccamr"] * 8) + "\n")
        result = self.run_cephyr("--config", cfg, "--extension", "cli.ccamr")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("too many CCAMR extensions across configuration and command line", result.stderr)

    def test_native_permission_checks_before_dlopen(self):
        self.use_plugin("z-first.so")
        cfg = self.write_config('native = ["z-first.so"]\n')
        result = self.run_cephyr(cwd=self.project)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("--allow-native-plugins", result.stderr)
        self.assertFalse(self.marker.exists(), "plugin constructor ran without permission")
        result = self.run_cephyr("--config", cfg, "--allow-native-plugins")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("int first_plugin;", result.stdout)
        self.assertTrue(self.marker.is_file())

    def test_native_registration_order_and_local_visibility(self):
        self.use_plugin("z-first.so")
        self.use_plugin("a-second.so")
        cfg = self.write_config('native = ["z-first.so", "a-second.so"]\nload = ["check.ccamr"]\n')
        (self.project / "check.ccamr").write_text("""{!CephyrExtension:(v1, "Check")}
            cephyr.on('desugar', 'check', function(ctx)
                assert(ctx.text == 'int second_plugin;\\n#pragma GCC config_native_value\\n')
                cephyr.report('note', 'test.order', 'native then CCAMR')
            end)
        """, encoding="utf-8")
        result = self.run_cephyr("--config", cfg, "--allow-native-plugins")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("int second_plugin;", result.stdout)
        self.assertIn("enum { native_value = 7 };", result.stdout)
        self.assertIn("native then CCAMR", result.stderr)

    def test_native_loader_failures_and_conflicts(self):
        for name, message in (
            ("no-entry.so", "must export cephyr_plugin_v1"),
            ("wrong-abi.so", "incompatible SDK descriptor"),
            ("too-many-hooks.so", "registration count"),
        ):
            with self.subTest(name=name):
                self.use_plugin(name)
                cfg = self.write_config(f'native = ["{name}"]\n')
                result = self.run_cephyr("--config", cfg, "--allow-native-plugins")
                self.assertNotEqual(result.returncode, 0)
                self.assertIn(message, result.stderr)
                self.assertIn(name, result.stderr)
        self.use_plugin("z-first.so")
        cfg = self.write_config('native = ["z-first.so", "z-first.so"]\n')
        result = self.run_cephyr("--config", cfg, "--allow-native-plugins")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("hook name must be unique", result.stderr)

    def test_native_does_not_search_library_paths(self):
        cfg = self.write_config('native = ["z-first.so"]\n')
        self.env["LD_LIBRARY_PATH"] = str(self.plugins)
        result = self.run_cephyr("--config", cfg, "--allow-native-plugins")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("cannot read native plugin", result.stderr)
        self.assertFalse(self.marker.exists(), "plugin was found on LD_LIBRARY_PATH")


if __name__ == "__main__":
    unittest.main()
