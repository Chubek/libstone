"""Generate native REPLGen *source* for the full Amalgam8 compiler.

This SDK helper deliberately does not pretend the subset AMIR parser can
execute native forms. Hand the returned source to the registered C++ plugin.
"""
from dataclasses import dataclass
from typing import Optional
import argparse
import re

_IDENT = r"[A-Za-z_][A-Za-z0-9_]*"
_QUALIFIED = re.compile(_IDENT + r"(?:::" + _IDENT + r")*\Z")
_HEADER = re.compile(r"[A-Za-z0-9_/.-]+\Z")


def _quoted(text: str) -> str:
    return ('"' + text.replace("\\", "\\\\").replace('"', '\\"')
            .replace("\n", "\\n").replace("\r", "\\r").replace("\t", "\\t") + '"')


@dataclass(frozen=True)
class ReplSpec:
    library: str
    namespace: str
    header: str
    factory: str
    prompt: str = "repl> "
    continuation: str = "... "
    configure: Optional[str] = None
    directive_prefix: str = "@"

    def source(self) -> str:
        for name in (self.library, self.namespace):
            if not re.fullmatch(_IDENT, name):
                raise ValueError("invalid C++ identifier")
        if not _HEADER.fullmatch(self.header) or self.header.startswith("/") or ".." in self.header:
            raise ValueError("invalid adapter header")
        if not _QUALIFIED.fullmatch(self.factory) or (self.configure is not None and
                                                       not _QUALIFIED.fullmatch(self.configure)):
            raise ValueError("invalid qualified factory/configure name")
        if any(len(x.encode("utf-8")) > 128 or "\x00" in x
               for x in (self.prompt, self.continuation)):
            raise ValueError("invalid prompt")
        if (not self.directive_prefix or len(self.directive_prefix)>8 or
                any(not 33<=ord(c)<=126 or c.isalnum() or c=="_" for c in self.directive_prefix)):
            raise ValueError("invalid directive prefix")
        if self.directive_prefix!="@" and not self.configure:
            raise ValueError("a custom directive prefix requires a configure callback")
        optional = f" {self.configure}" if self.configure else ""
        if self.directive_prefix!="@":
            optional += " " + _quoted(self.directive_prefix)
        return (f"(library {self.library}\n  (native replgen)\n"
                f"  (replgen {self.namespace} {_quoted(self.header)} {self.factory} "
                f"{_quoted(self.prompt)} {_quoted(self.continuation)}{optional})\n"
                f"  (cli {_quoted(f'return {self.namespace}::run(argc, argv);')}))\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library")
    parser.add_argument("namespace")
    parser.add_argument("header")
    parser.add_argument("factory")
    parser.add_argument("--prompt", default="repl> ")
    parser.add_argument("--continuation", default="... ")
    parser.add_argument("--configure")
    parser.add_argument("--directive-prefix",default="@")
    a = parser.parse_args()
    try:
        print(ReplSpec(**vars(a)).source(), end="")
    except ValueError as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
