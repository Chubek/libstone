"""Check access operators and shared dictionary attributes through quoin-ps."""

import re
import subprocess
import sys


def check(source, expected=None, *, error=None):
    p = subprocess.run([sys.argv[1]], input=source, text=True, capture_output=True, timeout=60)
    if error:
        assert p.returncode == 1 and not p.stdout, (source, p)
        assert re.fullmatch(rf"{error} at byte \d+\n", p.stderr), (source, p)
    else:
        assert (p.returncode, p.stdout, p.stderr) == (0, expected + "\n", ""), (source, p)


check("/a [0 1] def /view a 1 1 getinterval readonly def "
      "a 1 9 put a wcheck view wcheck view 0 get", "true false 9")
check("/s (abc) def /view s 1 1 getinterval readonly def "
      "s 1 120 put s wcheck view wcheck view 0 get", "true false 120")
check("true setpacking {13} executeonly dup rcheck exch exec", "false 13")
check("{11} executeonly dup rcheck exch dup xcheck exch exec", "false true 11")
check("(12) executeonly cvx exec", "12")
check("(313420>) /ASCIIHexDecode filter executeonly cvx exec", "14")
check("true {15} executeonly if [16] {} executeonly forall", "15 16")
check("1 {17} executeonly repeat 18 1 18 {} executeonly for",
      "17 18")
check("0 dict dup cvx readonly pop wcheck", "false")
check("0 dict dup readonly exch cvx cvlit wcheck exch rcheck", "false true")
check("0 dict dup cvx noaccess pop dup rcheck exch wcheck", "false false")
check("<< /key 19 >> dup begin //noaccess //pop key /key //load //end", "19 19")
check("{(hidden)} noaccess", "--nostringval--")
check("[] noaccess stopped", "--nostringval-- true")

for source in (
    "[] readonly 0 3 put", "(abc) noaccess 0 get",
    "{11} executeonly length", "(12) executeonly token",
    "(313420>) /ASCIIHexDecode filter executeonly token",
    "[] noaccess executeonly", "[] executeonly readonly",
    "[] noaccess exec", "{11} noaccess exec", "(12) noaccess cvx exec",
    "false {} noaccess if", "false {} noaccess {} ifelse", "0 {} noaccess repeat",
    "0 dict readonly noaccess", "systemdict noaccess",
    "0 dict dup cvx noaccess pop length",
    "0 dict dup cvx noaccess pop maxlength",
    "0 dict dup cvx noaccess pop /x known",
    "0 dict dup cvx noaccess pop /x get",
    "0 dict dup cvx noaccess pop /x undef",
    "0 dict dup cvx readonly pop /x 1 put",
    "0 dict dup cvx noaccess pop begin",
    "0 dict dup begin //noaccess //pop /add //where",
    "0 dict dup begin //readonly //pop /x 1 //def",
    "0 dict dup begin //noaccess //pop /x 1 //store",
):
    check(source, error="invalidaccess")

check("0 dict executeonly", error="typecheck")
check("false readonly", error="typecheck")
check("noaccess", error="stackunderflow")
print("access driver passed")
