"""First-class, lexical TeX function values on both document backends."""
import os
import pathlib
import subprocess
import sys
import tempfile

tex, latex = (str(pathlib.Path(arg).resolve()) for arg in sys.argv[1:])

with tempfile.TemporaryDirectory() as tmp:
    env = {**os.environ, "PATH": str(pathlib.Path(tmp) / "empty")}
    for key in ("QUOINTEX_TEXLIB", "QUOINTEX_FORMAT", "TEXINPUTS", "TEXFORMATS", "TEXMFCNF"):
        env.pop(key, None)

    def run(engine, source, *args):
        return subprocess.run([engine, *args, "-"], input=source.encode(), env=env, cwd=tmp,
                              capture_output=True, timeout=30)

    program = r"""
\qdef{make}{\qfn{x}{\qfn{y}{\qconcat{\qvar{x}}{\qvar{y}}}}}
\qdef{hello}{\qcall{\qvar{make}}{\qtext{Hello }}}
\qdef{capture}{\qlet{x}{\qtext{captured}}{\qfn{ignored}{\qvar{x}}}}
\qdef{x}{\qtext{global}}
\qeval{\qcall{\qvar{capture}}{\qtext{unused}}}
\qdef{apply}{\qfn{f}{\qfn{a}{\qcall{\qvar{f}}{\qvar{a}}}}}
\qeval{\qcall{\qcall{\qvar{apply}}{\qvar{hello}}}{\qtext{world}}}
\qeval{\qlet{x}{\qtext{shadow}}{\qcall{\qvar{hello}}{\qtext{ closure}}}}
\qeval{\qadd{\qtext{40}}{\qtext{2}}}
\qeval{\qifzero{\qtext{0}}{\qtext{ correct}}{\qvar{missing}}}
\qdef{base}{\qrecord{{name}{\qtext{Ada}}{greet}{\qfn{self}{\qfn{suffix}{\qconcat{\qget{\qvar{self}}{name}}{\qvar{suffix}}}}}}}
\qdef{object}{\qprototype{\qrecord{}}{\qvar{base}}}
\qdef{alias}{\qvar{object}}
\qexec{\qset{\qvar{alias}}{name}{\qtext{Grace}}}
\qeval{\qsend{\qvar{object}}{greet}{\qtext{!}}}
\qeval{\qreceive{\qvar{object}}{self}{{name}{n}}{\qconcat{\qvar{n}}{\qget{\qvar{self}}{name}}}}
\qexec{\qset{\qvar{base}}{title}{\qtext{updated}}}
\qeval{\qget{\qvar{object}}{title}}
\qdef{choice}{\qvariant{Some}{{\qvar{hello}}{\qtext{ADT}}}}
\qeval{\qcase{\qvar{choice}}{{None}{}{\qtext{bad}}{Some}{{f}{x}}{\qcall{\qvar{f}}{\qvar{x}}}}}
\iffalse \qeval{\qvar{missing}} \fi
"""
    for engine in (tex, latex):
        result = run(engine, program, "-f", "text")
        assert result.returncode == 0, result.stderr
        assert b"Hello world" in result.stdout and b"Hello closure" in result.stdout
        assert b"42" in result.stdout and b"correct" in result.stdout, result.stdout
        assert all(text in result.stdout for text in
                   (b"captured", b"Grace!", b"GraceGrace", b"updated", b"Hello ADT")), result.stdout
        result = run(engine, r"\qeval{\qcall{\qtext{x}}{\qtext{y}}}", "-f", "text")
        assert result.returncode and b"non-function" in result.stderr, result.stderr
        result = run(engine, r"\qeval{\qvar{undefined}}", "-f", "text")
        assert result.returncode and b"undefined" in result.stderr, result.stderr
        result = run(engine, r"\qeval{\qfn{x}{\qvar{x}}}", "-f", "text")
        assert result.returncode and b"function value" in result.stderr, result.stderr
        result = run(engine, r"\qeval{\qadd{\qtext{9223372036854775807}}{\qtext{1}}}", "-f", "text")
        assert result.returncode and b"overflow" in result.stderr, result.stderr
        result = run(engine, r"\qdef{x}{\qrecord{}}\qexec{\qprototype{\qvar{x}}{\qvar{x}}}", "-f", "text")
        assert result.returncode and b"cycle" in result.stderr, result.stderr
        result = run(engine, r"\qeval{\qcase{\qvariant{Some}{{\qtext{a}}}}{{Some}{}{\qtext{bad}}}}", "-f", "text")
        assert result.returncode and b"arity" in result.stderr, result.stderr
        result = run(engine, r"\qdef{a}{\qrecord{}}\qeval{\qget{\qvar{a}}{missing}}", "-f", "text")
        assert result.returncode and b"missing field" in result.stderr, result.stderr
    result = run(tex, program)
    assert result.returncode == 0 and result.stdout.startswith(b"%PDF-"), result.stderr
    result = run(latex, program)
    assert result.returncode == 0 and result.stdout.startswith(b"%PDF-"), result.stderr
    strings = r"""
\qeval{\concat{(hé)}{(🙂)}}
\qeval{\len{(é🙂é)}},\qeval{\size{(é🙂é)}}
\qeval{\qadd{\len()}{\size(é)}}
\qeval{(literal { } % \unknown \) \\)}
\concat(ab)(cd),\len(é),\size(é)
\qdef{savedString}{(résumé)}
\len{\qvar{savedString}},\size{\qvar{savedString}}
"""
    setup = r"""
\qdef{make}{\qfn{prefix}{\qfn{suffix}{\concat{\qvar{prefix}}{\qvar{suffix}}}}}
\qdef{greet}{\qcall{\qvar{make}}{(hé )}}
\qdef{base}{\qrecord{{method}{\qfn{self}{\qvar{greet}}}}}
\qdef{obj}{\qprototype{\qrecord{}}{\qvar{base}}}
\qdef{alias}{\qvar{obj}}
\qexec{\qset{\qvar{alias}}{self}{\qvar{obj}}}
\qdef{choice}{\qvariant{Some}{{\qvar{greet}}}}
\qdef{length}{\len(é🙂)}
\def\later{\qeval{\qvar{length}}}
\dump
"""
    caller = r"""
\qexec{\qset{\qvar{alias}}{name}{(shared)}}
\qeval{\qget{\qget{\qvar{obj}}{self}}{name}}
\qeval{\qsend{\qvar{obj}}{method}{(world)}}
\qeval{\qcase{\qvar{choice}}{{Some}{{f}}{\qcall{\qvar{f}}{(there)}}}}
\later
"""
    for producer, consumer in ((tex, latex), (latex, tex)):
        text = run(producer, strings, "-f", "text")
        assert text.returncode == 0, text.stderr
        decoded = text.stdout.decode()
        assert all(text in decoded for text in ("hé🙂", "4,9", "abcd,1,2", "6,8")), decoded
        assert "literal { } % \\unknown ) \\" in decoded, decoded
        snapshot = pathlib.Path(tmp) / "closure.fmt"
        result = run(producer, setup, "-f", "fmt", "-o", str(snapshot))
        assert result.returncode == 0, result.stderr
        result = run(consumer, caller, "--tex-format", "closure", "-f", "text")
        assert result.returncode == 0, result.stderr
        assert all(text in result.stdout.decode() for text in
                   ("shared", "hé world", "hé there", "2")), result.stdout
        damaged = pathlib.Path(tmp) / "damaged.fmt"
        damaged.write_bytes(snapshot.read_bytes()[:-1])
        result = run(consumer, caller, "--tex-format", "damaged", "-f", "text")
        assert result.returncode and b"invalid Quoinstone format" in result.stderr, result.stderr
