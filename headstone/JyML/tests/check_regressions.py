"""Compiler and runtime regressions found during the Stage 8 audit."""
from pathlib import Path
import re
import subprocess
import tempfile

from browser import engine_names, run_browsers
from check_backend import BUILD, COMPILER, compile_program


def check_diagnostics(directory):
    source = directory / 'invalid.jyml'
    output = directory / 'existing.mjs'
    output.write_bytes(b'prior output\n')
    (directory / 'directory.jyml').mkdir()
    for text, message in (
        ('import "directory.jyml" as Broken;;', 'import is not a regular file'),
        ("module Bad : sig type 'a t = int end = struct type 'a t = 'a end;;",
         'signature type variable is not polymorphic'),
        ("module Bad : sig val f : 'a -> 'b end = struct let f x = x end;;",
         'signature type variables were forced to be equal'),
        ("module Bad : sig type 'a t;; val make : 'a -> 'a t end = struct "
         "type 'a t = 'a;; let make (n : int) = n end;;",
         'signature type variable is not polymorphic'),
        ('module Raw = struct type t = int;; let n = 42 end;; '
         'module type S = sig type t;; val n : t end;; '
         'module A : S = Raw;; module B : S = Raw;; let wrong : A.t = B.n;;',
         'annotation mismatch'),
        ('module Raw = struct type t = int end;; '
         'module Hidden : sig type t;; type u = t end = struct type t = int;; type u = bool end;;',
         'annotation mismatch'),
        ('let bad = css { p:nth-child(n-2147483649xyz) };;', 'invalid CSS nth formula'),
        ('let bad = html {<button><span tabindex="0">x</span></button>};;',
         'tabindex is not allowed'),
        ('let bad = html {<a><span ...${{tabindex = 0}}>x</span></a>};;',
         'tabindex is not allowed'),
        ('let bad = html {<dl><dt><div><h1>Heading</h1></div></dt></dl>};;',
         'invalid markup nesting'),
        ('let bad = html {<header><div><footer>Footer</footer></div></header>};;',
         'invalid markup nesting'),
        ('let bad = html {<table><caption><table></table></caption></table>};;',
         'invalid markup nesting'),
    ):
        source.write_text(text + '\n', encoding='utf-8')
        result = subprocess.run([COMPILER, source.name, '-o', output.name], cwd=directory,
                                capture_output=True, timeout=30)
        assert result.returncode == 1 and not result.stdout, result
        assert re.search(rf'^invalid\.jyml:1:\d+: {message}', result.stderr.decode()), result
        assert output.read_bytes() == b'prior output\n'


def check_execution(directory):
    (directory / 'program.jyml').write_text('''\
type 'a phantom = int;;
module Phantom : sig
  val number : 'a phantom
  type 'a erased = int
end = struct
  let number = 23
  type 'a erased = int
end;;
let manifest : bool Phantom.erased = 19;;
let answer = Phantom.number + manifest;;
let ledger = ref 0;;
let rec loop (Some saved) n more =
  if n = 0 then saved + more ()
  else loop (Some (saved + 1)) (n - 1) (if n = 100_000 then fun () -> saved else more);;
let deep () =
  let partial = loop (Some 9) in
  partial 100_000 (fun () -> 0) + partial 0 (fun () -> 1);;
let rec early (Some x) (Some n) rest =
  if n = 0 then x
  else early (Some x) (if n = 1 then None else Some (n - 1)) (ledger := !ledger + 1; rest);;
let trap () = early (Some 9) (Some 3) ();;
let read_ledger () = !ledger;;
let rec branching (Some n) = match n with
  | 0 -> (fun total -> total)
  | 1 -> (fun total -> branching (Some (n - 1)) (total + 1))
  | _ -> (fun total -> branching (Some (n - 1)) (total + 1));;
let branch_deep () = branching (Some 100_000) 0;;
external host_reject : unit -> string Promise = "./host.mjs" "reject";;
external host_callable : unit -> unit -> int = "./host.mjs" "callable";;
let rejection () = Promise.catch (fun reason -> "[" ^ reason ^ "]") (host_reject ());;
let mapped_callable () =
  let nested = Promise.then host_callable (Promise.resolve ()) in
  Promise.then (fun f -> f ()) nested;;
''', encoding='utf-8')
    (directory / 'host.mjs').write_text('''\
export const reject = () => {
    let reads = 0;
    return Promise.reject({get message() { return ++reads === 1 ? "one read" : 42; }});
};
export const callable = () => Object.assign(() => 37n, {
    then() { throw Error("the native queue adopted a JyML callable as a promise"); }
});
''', encoding='utf-8')
    compile_program(directory, 'plain')
    compile_program(directory, 'optimized', '-O2')
    subprocess.run(['node', '--enable-source-maps', '--input-type=module', '-e', '''
        import assert from "node:assert/strict";
        for (const name of ["plain", "optimized"]) {
            const program = await import(`./${name}.mjs`);
            assert.equal(program.answer, 42n);
            assert.equal(program.deep(), 100028n);
            assert.equal(program.branch_deep(), 100000n);
            assert.throws(program.trap, error => error instanceof TypeError &&
                error.message === "JyML pattern did not match" &&
                error.stack.includes("program.jyml:18:25"));
            assert.equal(program.read_ledger(), 2n);
            assert.equal(await program.rejection(), "[one read]");
            assert.equal(await program.mapped_callable(), 37n);
        }
    '''], cwd=directory, check=True, timeout=30)


def check_signatures(directory):
    (directory / 'program.jyml').write_text('''\
module type Shape = sig
  type 'a t
  type 'a callback = 'a t -> 'a t
  type 'a wrapped = End of 'a t | Next of 'a wrapped
  module type Getter = sig val id : 'a callback end
  module Ops : Getter
  val pack : 'a -> 'a t
  val unpack : 'a t -> 'a
  val seed : int wrapped
end;;
module Raw = struct
  type 'a t = 'a
  type 'a callback = 'a -> 'a
  type 'a wrapped = End of 'a | Next of 'a wrapped
  module Ops = struct let id x = x end
  let pack x = x
  let unpack x = x
  let seed = Next (End 42)
end;;
module Sealed : Shape = Raw;;
module Alias = Sealed;;
module Resealed : Shape = Sealed;;
let rec read value = match value with
  | Resealed.End x -> Resealed.unpack x
  | Resealed.Next next -> read next;;
let answer = read Resealed.seed;;
let packed : int Sealed.t = Alias.pack 42;;
let alias_answer = Sealed.unpack packed;;
let fn = Sealed.unpack (Sealed.Ops.id (Sealed.pack (fun n -> n + 1)));;
let call_answer = fn 41;;
let bool_answer = read (Resealed.End (Resealed.pack true));;
''', encoding='utf-8')
    compile_program(directory, 'plain')
    compile_program(directory, 'optimized', '-O2')
    subprocess.run(['node', '--input-type=module', '-e', '''
        import assert from "node:assert/strict";
        for (const name of ["plain", "optimized"]) {
            const program = await import(`./${name}.mjs`);
            assert.equal(program.answer, 42n);
            assert.equal(program.alias_answer, 42n);
            assert.equal(program.call_answer, 42n);
            assert.equal(program.bool_answer, true);
        }
    '''], cwd=directory, check=True, timeout=30)


def check_lifecycle(directory):
    (directory / 'program.jyml').write_text('''\
let text () = DOM.create (Node.text "keep");;
let replacement () = DOM.of_handle (dom {<main>next</main>});;
let mount context node = DOM.mount context node;;
let replace_root context next =
  match DOM.evaluate context xpath { /* } with
  | first :: _ -> DOM.replace first next
  | [] -> ();;
let remove dom = DOM.remove dom;;
let select context = DOM.selectAll context css { p:nth-child(n-2147483649) };;
let tabbed = html {<span tabindex="0">Focus</span>};;
let tabbed_node = Node.of_element tabbed;;
let button () = DOM.of_handle (dom {<button tabindex="0">Button</button>});;
let tabbed_dom () = DOM.create (Node.of_element tabbed);;
let wrap (child : Node) = html {<button>${child}</button>};;
let title = html {<div><h1>Heading</h1></div>};;
let term_with (child : Node) = html {<dl><dt>${child}</dt></dl>};;
let bad_term () = term_with (Node.of_element title);;
let term () = DOM.of_handle (dom {<dt></dt>});;
let live_title () = DOM.of_handle (DOM.create_element title);;
''', encoding='utf-8')
    compile_program(directory, 'plain')
    compile_program(directory, 'optimized', '-O2')
    run_browsers(directory, '''
        for (const name of ["plain", "optimized"]) {
            const program = await import(`./${name}.mjs`);
            const text = program.text();
            program.mount(document)(text);
            const root = document.documentElement;
            let failure;
            try { program.replace_root(document)(text); } catch (error) { failure = error; }
            if (!failure || text.nodes[0].parentNode !== document.body ||
                document.documentElement !== root) {
                throw Error("failed replacement changed the live document");
            }
            program.remove(text);

            const xml = new DOMParser().parseFromString("<old/>", "application/xml");
            const next = program.replacement();
            program.replace_root(xml)(next);
             if (xml.documentElement !== next.nodes[0]) throw Error("valid replacement failed");

            for (const action of [
                () => program.wrap(program.tabbed_node),
                () => program.mount(program.button())(program.tabbed_dom()),
            ]) {
                let error;
                try { action(); } catch (failure) { error = failure; }
                if (!/invalid nesting/.test(error?.message)) {
                    throw Error("a descendant tabindex was accepted inside a button");
                }
            }

            const term = program.term();
            const title = program.live_title();
            for (const invalid of [program.bad_term, () => program.mount(term)(title)]) {
                let message;
                try { invalid(); } catch (error) { message = error.message; }
                if (!message?.includes("invalid nesting")) {
                    throw Error("invalid heading inside definition term was accepted");
                }
            }

            const context = document.createElement("section");
            context.append(document.createElement("p"), document.createElement("p"));
            let expected, nativeFailure, items, queryFailure;
            try { expected = [...context.querySelectorAll("p:nth-child(n-2147483649)")]; }
            catch (error) { nativeFailure = error.name; }
            try { items = program.select(context); }
            catch (error) { queryFailure = error.name; }
            if (queryFailure !== nativeFailure) throw Error("changed native CSS query error");
            if (!nativeFailure) {
                const actual = [];
                for (; items !== null; items = items.tail) actual.push(items.head.nodes[0]);
                if (actual.length !== expected.length || actual.some((node, i) => node !== expected[i])) {
                    throw Error("wide CSS nth offset differed from the browser");
                }
            }
        }
    ''')


def main():
    with tempfile.TemporaryDirectory(dir=BUILD, prefix='regressions-') as tmp:
        directory = Path(tmp)
        check_diagnostics(directory)
        check_execution(directory)
        signatures = directory / 'signatures'
        signatures.mkdir()
        check_signatures(signatures)
        browser = directory / 'browser'
        browser.mkdir()
        check_lifecycle(browser)
    print(f'JyML Stage 8 regressions passed (Node and {engine_names()})')


if __name__ == '__main__':
    main()
