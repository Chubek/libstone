"""Compile real std: imports, then execute both normal and optimized bundles."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CLI = Path(os.environ.get("JYML_TEST_COMPILER", ROOT / "build/jymlc")).resolve()
CASES = {
    "Option": "M.value 0 (M.map (fun x -> x + 1) (Some 41)) = 42 && M.is_none None",
    "Result": "M.value 0 (M.bind (fun x -> Ok (x * 2)) (Ok 21)) = 42 && M.is_ok (Ok 1)",
    "Pair": "M.first (M.swap (true,42)) = 42 && M.uncurry (fun a b -> a + b) (40,2) = 42",
    "Func": "M.iterate 3 (fun x -> x * 2) 5 = 40 && M.on (fun a b -> a + b) (fun x -> x + 1) 20 20 = 42",
    "Predicate": "M.both (M.between 1 4) (M.negate (fun n -> n = 3)) 2",
    "Stack": "match M.pop (M.push 42 (M.empty ())) with Some (x,s) -> x = 42 && M.is_empty s | None -> false",
    "Queue": "match M.dequeue (M.enqueue 2 (M.enqueue 1 (M.empty ()))) with Some (x,q) -> x = 1 && M.size q = 1 | None -> false",
    "Range": "match M.by (-2) 6 0 with Ok xs -> List.length xs = 3 | Error _ -> false",
    "Lists": "match M.nth 1 (M.take 2 [3;42;5]) with Some x -> x = 42 | None -> false",
    "Assoc": 'match M.find "k" (M.put "k" 42 [("k",1)]) with Some x -> x = 42 | None -> false',
    "IntSet": "M.contains 3 (M.intersect [1;3;3] [2;3]) && List.length (M.union [1;2] [2;3]) = 3",
    "IntMath": "M.gcd (-84) 30 = 6 && M.lcm 14 6 = 42 && (match M.pow 2 10 with Some n -> n = 1024 | None -> false)",
    "Rational": "match M.add (1,3) (1,6) with Some (n,d) -> n = 1 && d = 2 | None -> false",
    "Interval": "match M.intersect (M.make 9 2) (4,12) with Some x -> M.width x = 5 | None -> false",
    "Combinatorics": "match M.choose 30 15 with Some n -> n = 155117520 | None -> false",
    "Base64": 'match M.decode (M.encode b"abc") with Ok b -> String.equal (M.encode_url b) "YWJj" | Error _ -> false',
    "Hex": 'match M.decode "aB00" with Ok b -> String.equal (M.upper b) "AB00" | Error _ -> false',
    "Radix": 'match M.parse 16 "20000000000001" with Ok x -> x = 9007199254740993 | Error _ -> false',
    "CSV": 'match M.parse_row (M.format_row [|"a,b";"c"|]) with Ok a -> String.equal (Array.get a 0) "a,b" | Error _ -> false',
    "Lines": r'M.count "a\r\nb\rc" = 3 && String.equal (M.join (M.split "a\rb")) "a\nb"',
    "StringExt": 'String.equal (M.reverse "a🙂") "🙂a" && M.ends_with "b" "ab"',
    "CodePoint": 'match M.to_string (M.of_string "سلام🙂") with Ok s -> String.equal s "سلام🙂" | Error _ -> false',
    "Glob": 'M.matches "a*?.txt" "a🙂.txt" && M.matches (M.escape "*") "*"',
    "Path": 'String.equal (M.normalize "/a/../b//./c") "/b/c" && String.equal (M.extension ".env") ""',
    "QueryString": 'match M.get "x" (M.set "x" "سلام + ?" "") with Some s -> String.equal s "سلام + ?" | None -> false',
    "DateTime": 'match M.parse "1970-01-01" with Ok n -> n = 0 && M.leap_year 2000 | Error _ -> false',
    "Duration": "match M.parse (M.format (-123456789)) with Ok n -> n = -123456789 | Error _ -> false",
    "Statistics": "match M.median [|9.0;1.0;3.0|] with Some x -> int_of_float x = 3 | None -> false",
    "Vector": "match M.dot [|2.0;4.0|] [|1.0;10.0|] with Ok x -> int_of_float x = 42 | Error _ -> false",
    "Matrix": "match M.multiply 1 2 1 [|2.0;4.0|] [|1.0;10.0|] with Ok a -> int_of_float (Array.get a 0) = 42 | Error _ -> false",
}

def main():
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        source = work / "test.jyml"
        output = work / "test.mjs"
        names = list(CASES)
        for start in range(0, len(names), 5):
            group = names[start:start+5]
            imports = [f'import "std:{name}" as Lib{name};;' for name in group]
            values = [f'let check{name} = ' + CASES[name].replace("M.", f"Lib{name}.") + ";;" for name in group]
            source.write_text("\n".join(imports + values), encoding="utf-8")
            for flags in ([], ["-O2"]):
                subprocess.run([CLI, *flags, source, "-o", output], check=True, cwd=work)
                script = 'import * as results from "./test.mjs"; import assert from "node:assert/strict";'
                script += "".join(f'assert.equal(results.check{n},true,"{n}");' for n in group)
                subprocess.run(["node", "--input-type=module", "-e", script], check=True, cwd=work)
            print("Passed", *group, flush=True)
        for invalid in (
            'import "std:Hex";; let bad = Hex.decode 42;;',
            'import "std:Queue";; let q = Queue.enqueue 42 (Queue.empty ());; let bad = Queue.enqueue true q;;',
        ):
            source.write_text(invalid)
            bad = subprocess.run([CLI, "--check", source], capture_output=True, cwd=work)
            assert bad.returncode and b"argument type mismatch" in bad.stderr, bad.stderr
        source.write_text('import "std:Hex";; let encoded = Hex.encode b"ABC";;')
        page = work / "test.html"
        subprocess.run([CLI, "--html", source, "-o", page], check=True, cwd=work)
        assert "data:text/javascript;base64," in page.read_text() and "portable.mjs" not in page.read_text()

if __name__ == "__main__":
    main()
