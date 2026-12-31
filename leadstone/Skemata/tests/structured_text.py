import argparse
import os
from pathlib import Path
import subprocess


CASES = {
    "json": (
        [
            b' \r\n{"text":"\\uD834\\uDD1E","values":[true,null,0],"text":"\\u0000"} \t',
            b'"caf\xc3\xa9"',
            b"1e9999",
        ],
        [
            b"",
            b"\xef\xbb\xbf{}",
            b'"\xc0\x80"',
            b'"\\uD800"',
            b'"\0"',
            b"{}{}",
            b"{}# comment",
            b"01",
            b"NaN",
            b"[1,]",
        ],
    ),
    "yaml": (
        [
            b"\xef\xbb\xbf---\r\nitem: &x [1, caf\xc3\xa9]\r\nsame: *x\r\n...\r\n# trailing\r\n",
            b"---\n",
            b"&node [*node]\n",
            b"? [foo, bar]\n: !custom |\n  block scalar\n",
        ],
        [
            b"# no document\n",
            b"---\na: 1\n---\na: 2\n",
            b"---\na: 1\n...\na: 2\n",
            b"a: *missing\n",
            b"x: &a 1\ny: &a 2\n",
            b"a: [1, 2\n",
            b"a: \xff\n",
            b"a: \0\n",
            b"\xff\xfea\x00",
        ],
    ),
    "toml": (
        [
            b"",
            b"\xef\xbb\xbf# comment\r\nv = 1_000\r\nstamp = 2024-02-29T23:59:59Z\r\n",
            b'[[entries]]\nlocal.value = [1, "caf\xc3\xa9", true]\n[[entries]]\nlocal.value = []\n',
            b'empty = "\\u0000"\n',
        ],
        [
            b"x = 1\nx = 2\n",
            b"x = 1\n[x]\ny = 2\n",
            b"x = 1 trailing",
            b"x = 1\n---\ny = 2\n",
            b"x = 2024-02-30",
            b"x = 1_",
            b"x = 1 # NUL\0",
            b"x = 1 # Invalid UTF-8 \xed\xa0\x80",
        ],
    ),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("cli", type=Path)
    parser.add_argument("formats", nargs="+", choices=CASES)
    args = parser.parse_args()

    env = os.environ.copy()
    for key in ("SKML_STD_PATH", "SKEMATA_SPECS_PATH", "SKEMATA_EXTN1_PATH", "SKEMATA_PLUGINS_PATH"):
        env.pop(key, None)

    for name in args.formats:
        valid, invalid = CASES[name]
        for action in ("serialize", "deserialize", "validate"):
            for data in valid:
                result = subprocess.run(
                    [args.cli, action, name], input=data, capture_output=True, env=env
                )
                expected = b"" if action == "validate" else data
                assert result.returncode == 0 and result.stdout == expected, (
                    action, name, data, result
                )
            for data in invalid:
                result = subprocess.run(
                    [args.cli, action, name], input=data, capture_output=True, env=env
                )
                assert result.returncode == 1 and not result.stdout and result.stderr, (
                    action, name, data, result
                )


if __name__ == "__main__":
    main()
