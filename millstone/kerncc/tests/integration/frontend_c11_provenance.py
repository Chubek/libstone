#!/usr/bin/env python3
"""C11 preprocessing/provenance regression; requires GCC, Clang and KernCC."""
import argparse
import hashlib
import json
import pathlib
import subprocess
import tempfile


def run(*args):
    subprocess.run([str(x) for x in args], check=True, capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kerncc", required=True, type=lambda s: pathlib.Path(s).resolve())
    parser.add_argument("--kernir", required=True, type=lambda s: pathlib.Path(s).resolve())
    args = parser.parse_args()
    checks = 0
    with tempfile.TemporaryDirectory(prefix="kerncc-c11-") as tmp:
        root = pathlib.Path(tmp)
        inc = root / "include"
        inc.mkdir()
        src = root / "main.c"
        header = inc / "config.h"
        nested = inc / "nested.h"
        nested.write_text("#define JOIN_(a,b) a##b\n#define JOIN(a,b) JOIN_(a,b)\n")
        # A header must not acquire main-file status by spoofing its logical name.
        header.write_text(
            '#ifndef CONFIG_H\n#define CONFIG_H\n#include "nested.h"\n'
            f'#line 8 "{src}"\nint header_only(int);\n#endif\n'
        )
        src.write_text(
            '#include "config.h"\n#include "config.h"\n'
            '#line 100 "generated.c"\n'
            '#if LEVEL == 2\n'
            'int JOIN(run,_selected)(int x) { return x + LEVEL; }\n'
            '#else\nint JOIN(run,_other)(int x) { return x - LEVEL; }\n#endif\n'
        )
        for level, name, expected in [(2, "run_selected", 9), (3, "run_other", 4)]:
            output = root / f"{level}.json"
            run(args.kerncc, "--analysis", "-I", inc, f"-DLEVEL={level}", src, "-o", output)
            run(args.kernir, "verify", output)
            data = json.loads(output.read_text())
            assert [e["name"] for e in data["exports"]] == [name]
            assert data["nodes"][data["exports"][0]["node"]]["origin"]["file"] == "generated.c"
            assert set(data["dependencies"]) == {str(header), str(nested)}
            digests = data["evidence"]["observed_dependency_sha256"]
            for path in (header, nested):
                assert digests[str(path)] == hashlib.sha256(path.read_bytes()).hexdigest()
            assert "generated.c" not in data["dependencies"]
            checks += 1
            prepared = root / f"prepared{level}.c"
            prepared.write_text(data["prepared"])
            driver = root / f"driver{level}.c"
            driver.write_text(f"int {name}(int);\nint main(void) {{ return {name}(7) != {expected}; }}\n")
            for cc in ("gcc", "clang"):
                for source in (src, prepared):
                    exe = root / f"{cc}-{level}-{source.stem}"
                    run(cc, "-std=c11", "-pedantic-errors", "-I", inc,
                        f"-DLEVEL={level}", source, driver, "-o", exe)
                    run(exe)
                    checks += 1
        # Explicit exports can select an included declaration, but not a missing name.
        selected = root / "selected.json"
        run(args.kerncc, "-I", inc, "-DLEVEL=2", "--export", "header_only", src, "-o", selected)
        assert [e["name"] for e in json.loads(selected.read_text())["exports"]] == ["header_only"]
        missing = subprocess.run([str(args.kerncc), "-I", str(inc), "-DLEVEL=2",
                                  "--export", "absent", str(src), "-o", str(selected)],
                                 capture_output=True, text=True)
        assert missing.returncode != 0 and "requested function export not found" in missing.stderr
        checks += 2
        qualifier = root / "qualifier.c"
        qualifier.write_text(
            "int qualified(const int *const *p, int *const q, const int r[static 3]) "
            "{ return **p + *q + r[0]; }\n"
        )
        output = root / "qualifier.json"
        run(args.kerncc, qualifier, "-o", output)
        run(args.kernir, "verify", output)
        data = json.loads(output.read_text())
        params = data["exports"][0]["parameters"]
        assert [(p["name"], p["type"]["pointers"], p["type"]["readonly"]) for p in params] == [
            ("p", 2, False), ("q", 1, True), ("r", 1, False)]
        assert "const" in params[0]["declaration"] and "static" in params[2]["declaration"]
        prepared = root / "qualifier-prepared.c"
        prepared.write_text(data["prepared"])
        driver = root / "qualifier-driver.c"
        driver.write_text(
            "int qualified(const int *const *, int *, const int *);\n"
            "int main(void) { int x=2, y=3, a[3]={4,0,0}; const int *p=&x; "
            "return qualified(&p,&y,a)!=9; }\n"
        )
        for cc in ("gcc", "clang"):
            for source in (qualifier, prepared):
                exe = root / f"{cc}-{source.stem}"
                run(cc, "-std=c11", "-pedantic-errors", source, driver, "-o", exe)
                run(exe)
                checks += 1
        checks += 1
        for directive in ("elifdef", "elifndef"):
            extension = root / f"{directive}.c"
            extension.write_text(
                f"#if 0\n#{directive} FEATURE\n#endif\nint extension(void) {{ return 1; }}\n"
            )
            result = subprocess.run(
                [str(args.kerncc), str(extension), "-o", str(output)],
                capture_output=True, text=True,
            )
            assert result.returncode != 0
            assert f"#{directive} is not supported in C11 mode" in result.stderr
            checks += 1
    print(f"frontend C11 provenance: {checks} checks passed")


if __name__ == "__main__":
    main()
