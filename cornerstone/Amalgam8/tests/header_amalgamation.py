"""Compile C/C++ consumers of the original tree and the standalone header."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def run(argv, **kwargs):
    p = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, **kwargs)
    assert p.returncode == 0, (argv, p.stderr.decode(errors="replace"))
    return p.stdout


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content if isinstance(content, bytes) else content.encode())


def check(driver, cc, cxx):
    with tempfile.TemporaryDirectory(prefix="am8-headers-") as directory:
        root = Path(directory)
        src = root / "src"
        inc = root / "include"
        entry = src / "entry.h"
        write(entry, r'''/* License: preserve this marker. */
#ifndef ENTRY_H
#define ENTRY_H
#include <stddef.h>
#include "kept.h"
#include <root.h>
#define GENERATE(name) enum { name = 20 };
#include \
    /* inline license */ "sub/repeat.h"
#undef GENERATE
#define GENERATE(name) enum { name##_again = 22 };
#include /* multiline
           comment */ "sub/repeat.h"
#undef GENERATE
#if MODE
#include "sub/once.h"
#endif
#include "sub/once_alias.h" /* external comment
                                spanning lines */
#if MODE
#include "sub/other.h"
#else
#include "sub/other-b.h"
#endif
/* #include "fake.h" */
static const char *literal = "#include \"fake.h\"";
#endif
''')
        write(inc / "root.h", "enum { root_value = 7 };\n")
        write(inc / "kept.h", "enum { external_value = 8 };\n")
        write(src / "sub/repeat.h", b"GENERATE(entry)\r\n")
        write(src / "sub/once.h", "/* another license */\n#pragma once\n"
                                 '#include "once_alias.h"\n'
                                 "enum { once_value = 9 };")  # no final newline
        write(src / "sub/once_alias.h", '#include "once.h"\n')
        write(src / "sub/other.h", "enum { mode_value = 11 };\n")
        write(src / "sub/other-b.h", "enum { mode_value = 12 };\n")

        args = [driver, entry, inc]
        body = run(args)
        assert run(args) == body
        for expected in [b"inline license", b"multiline", b"License: preserve",
                         b"external comment", b'#include "kept.h"', b"#include <stddef.h>",
                         b"AMALGAM8_ONCE_"]:
            assert expected in body, expected
        assert body.count(b"GENERATE(entry)") == 2
        assert b'#include "sub/' not in body and b"#include <root.h>" not in body
        standalone = root / "dist" / "entry.h"
        write(standalone, body)
        for mode in [0, 1]:
            for compiler, lang, standard in [(cc, "c", "c11"), (cxx, "c++", "c++20")]:
                results = []
                for folder in [src, standalone.parent]:
                    probe = root / "probe.c"
                    write(probe, b'#include <stdio.h>\n#include "entry.h"\n#include "entry.h"\n'
                                 b'int main(void) { printf("%d %d %d %d %d %d %c\\n", entry, '
                                 b'entry_again, once_value, root_value, external_value, '
                                 b'mode_value, literal[0]); return 0; }\n')
                    exe = root / "probe"
                    run([compiler, "-x", lang, f"-std={standard}", "-Wall", "-Wextra", "-Werror",
                         f"-DMODE={mode}", "-I", folder, "-I", inc, probe, "-o", exe])
                    results.append(run([exe]))
                assert results == [f"20 22 9 7 8 {11 if mode else 12} #\n".encode()] * 2

        raw_entry = src / "raw.hpp"
        write(raw_entry, 'static auto raw = R"RAW(before\n#include "fake.hpp"\nafter)RAW";\n'
                         'static auto many = 1\'000;\n#include <root.h>\n')
        raw_out = root / "raw.hpp"
        write(raw_out, run([driver, raw_entry, inc]))
        run([cxx, "-x", "c++", "-std=c++20", "-fsyntax-only", raw_out])

        write(src / "cycle.h", '#include "cycle.h"\n')
        write(root / "outside.h", "enum { external_file = 14 };\n")
        (src / "link.h").symlink_to(root / "outside.h")
        for code, expected in [
            ("#include WHICH\n", "macro-computed"),
            ("#include_next <kept.h>\n", "include_next"),
            ('#include "does-not-exist.h"\n', "quoted include not found"),
            ('#include "../outside.h"\n', "escapes"),
            ('#include "link.h"\n', "symlinked"),
            ('#include "cycle.h"\n', "include cycle"),
            ("#if FLAG\n#pragma once\n#endif\n", "first directive"),
            ("#pragma once junk\n", "extra tokens"),
            ("#pragma GCC system_header\n", "source-file-sensitive"),
            ("int x = __INCLUDE_LEVEL__;\n", "source-sensitive"),
            ("#if FLAG\nint z;\n", "unterminated preprocessor conditional"),
        ]:
            bad = src / "bad.h"
            write(bad, code)
            proc = subprocess.run([driver, bad, inc], capture_output=True)
            assert proc.returncode == 1 and not proc.stdout
            assert expected.encode() in proc.stderr, proc.stderr
            assert b".h:" in proc.stderr, proc.stderr


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("driver")
    parser.add_argument("cc")
    parser.add_argument("cxx")
    args = parser.parse_args()
    check(args.driver, args.cc, args.cxx)
