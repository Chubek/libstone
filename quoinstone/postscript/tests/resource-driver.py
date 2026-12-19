"""Verify named resources and local VM rollback through the bundled interpreter."""
import re
import subprocess
import sys


def check(source, expected="", *, error=None):
    p = subprocess.run([sys.argv[1]], input=source, text=True,
                       capture_output=True, timeout=60)
    if error:
        assert p.returncode == 1 and not p.stdout, (source, p)
        assert re.fullmatch(rf"{error} at byte \d+\n", p.stderr), (source, p)
    else:
        assert (p.returncode, p.stdout, p.stderr) == (0, expected + "\n", ""), (source, p)


check("17 /a false /Generic defineresource (a) /Generic findresource "
      "/a /Generic resourcestatus /missing /Generic resourcestatus",
      "17 false false 0 -1 true false")
check("/r null /Generic defineresource /r /Generic findresource eq "
      "false 5 /Generic defineresource pop false /Generic findresource "
      "1.0 6 /Generic defineresource pop 1 /Generic findresource", "true 5 6")
check("/k [11 22] def k 1 1 getinterval 19 /Generic defineresource pop "
      "k 1 1 getinterval /Generic findresource [22] /Generic resourcestatus", "19 false")
check("/key (one) def key 42 /Generic defineresource pop key 0 100 put "
      "/one /Generic findresource key /Generic resourcestatus", "42 false")
check("/d << /x 1 >> def /e [2] def /d d /ProcSet defineresource d eq "
      "d wcheck /e e /Encoding defineresource dup e eq exch wcheck e wcheck",
      "true false true false true")
check("/a [1] noaccess /Generic defineresource dup rcheck exch wcheck", "false false")
check("/s save def /s s /Generic defineresource s eq "
      "/g gstate /Generic defineresource /g /Generic findresource eq s restore", "true true")
check("StandardEncoding /StandardEncoding /Encoding findresource eq "
      "ISOLatin1Encoding (ISOLatin1Encoding) /Encoding findresource eq "
      "StandardEncoding 45 get ISOLatin1Encoding 45 get ISOLatin1Encoding 255 get",
      "true true /hyphen /minus /ydieresis")
check("3 /FontType findresource 3 /FontType resourcestatus 1 /FontType resourcestatus",
      "3 0 0 true false")

# Visibility, global redefinition/removal, reinstatement by nested restore.
check("true setglobal /r 1 /Generic defineresource pop false setglobal "
      "/r 2 /Generic defineresource pop /s save def "
      "/r /Generic findresource true setglobal /r /Generic findresource "
      "/r /Generic undefineresource /r /Generic resourcestatus "
      "/r 3 /Generic defineresource pop false setglobal "
      "/r /Generic findresource s restore /r /Generic findresource "
      "/r /Generic undefineresource /r /Generic findresource currentglobal",
      "2 1 false 3 2 3 false")
check("/r 1 /Generic defineresource pop /outer save def /r 2 /Generic defineresource pop "
      "/inner save def /r /Generic undefineresource /r /Generic resourcestatus "
      "inner restore /r /Generic findresource outer restore /r /Generic findresource",
      "false 2 1")
check("/d << /a 1 >> def /s save def /r d /ProcSet defineresource pop d wcheck "
      "s restore d wcheck /r /ProcSet resourcestatus", "false true false")

# Category dictionary identity, typed Generic clones, and custom implementation
# methods dispatched with the category dictionary on the dictionary stack.
check("currentglobal true setglobal /Generic /Category findresource "
      "dup length 1 add dict copy dup /InstanceType /dicttype put "
      "/Widget exch /Category defineresource dup /Category get exch wcheck "
      "3 -1 roll setglobal /w << /id 45 >> /Widget defineresource pop "
      "(w) /Widget findresource /id get /w /Widget resourcestatus",
      "/Widget false 45 0 -1 true")

custom = (
    "true setglobal /Temp << /bonus 21 "
    "/DefineResource {exch pop bonus add} /FindResource {bonus add} "
    "/ResourceStatus {pop 90 -1 true} /UndefineResource {pop} "
    "/ResourceForAll {end pop exch pop (ok) exch exec /Temp /Category findresource begin} "
    ">> /Category defineresource pop false setglobal "
)
check(custom + "1 2 /Temp defineresource 3 /Temp findresource "
      "4 /Temp resourcestatus 5 /Temp undefineresource "
      "(*) {length} 12 string /Temp resourceforall", "23 24 90 -1 true 2")
check("true setglobal /Bad << /DefineResource {exch pop pop} /FindResource {pop 1 0 div} "
      "/ResourceStatus {pop false} /UndefineResource {pop} /ResourceForAll {pop pop pop} "
      ">> /Category defineresource pop false setglobal "
      "countdictstack 311 /x /Bad {findresource} stopped countdictstack",
      "2 311 /x /Bad true 2")
check("true setglobal /Generic /Category findresource dup length dict copy "
      "/Cat exch /Category defineresource pop /Cat /Category undefineresource "
      "/Cat /Category resourcestatus", "false")

check("/aa 1 /Generic defineresource pop /b 2 /Generic defineresource pop "
      "/a* 3 /Generic defineresource pop (a?) {length} 10 string /Generic resourceforall "
      r"(a\\*) {cvn} 10 string /Generic resourceforall "
      "(*) {pop 77 exit} 10 string /Generic resourceforall", "2 2 /a* 77")
check("false 8 /Generic defineresource pop (*) {} 10 string /Generic resourceforall", "false")
check("/body {pop 1 count 1 eq {s restore} if} def /scratch 10 string def "
      "/s save def [1] 10 /Generic defineresource pop [2] 20 /Generic defineresource pop "
      "(*) /body load scratch /Generic resourceforall", "1")
check("true setglobal /r 1 /Generic defineresource pop false setglobal "
      "/r 2 /Generic defineresource pop (*) {pop 1} 10 string /Generic resourceforall", "1")

font = ("<< /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 1 1] "
        "/Encoding [] /BuildChar {pop pop 1 0 setcharwidth} >>")
check(f"/F {font} def /s save def /Temp F /Font defineresource dup /Temp findfont eq "
      "exch pop /Temp /Font resourcestatus s restore F /FID known F wcheck "
      "/Temp /Font resourcestatus", "true 0 -1 true false true false")
check(f"/Temp {font} definefont /Temp /Font findresource eq "
      "/Temp /Font undefineresource /Temp /Font resourcestatus", "true false")

for source, error in [
    ("defineresource", "stackunderflow"), ("/x findresource", "stackunderflow"),
    ("undefineresource", "stackunderflow"), ("/x resourcestatus", "stackunderflow"),
    ("(*) {} resourceforall", "stackunderflow"), ("/x (ProcSet) resourcestatus", "typecheck"),
    ("/x 2 /ProcSet defineresource", "typecheck"), ("/x 1 /Procset defineresource", "undefined"),
    ("/x /fake findresource", "undefined"), ("/x /fake resourcestatus", "undefined"),
    ("/x /fake undefineresource", "undefined"), ("/x /Generic findresource", "undefinedresource"),
    ("(x) noaccess /Generic resourcestatus", "invalidaccess"),
    ("/x [] true setglobal /Generic defineresource", "invalidaccess"),
    ("/x 0 dict /Category defineresource", "invalidaccess"),
    ("true setglobal /x 0 dict /Category defineresource", "typecheck"),
    ("/x 3 /FontType defineresource", "invalidaccess"),
    ("3 /FontType undefineresource", "invalidaccess"),
    ("/x << >> /Font defineresource", "invalidfont"),
    ("/abc 1 /Generic defineresource pop (*) {} 1 string /Generic resourceforall", "rangecheck"),
]:
    check(source, error=error)

print("named resource driver passed")
