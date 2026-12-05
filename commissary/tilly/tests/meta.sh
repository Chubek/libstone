#!/bin/sh
set -eu
case "$1" in /*) tilly=$1 ;; *) tilly=$PWD/$1 ;; esac
case "$2" in /*) root=$2 ;; *) root=$PWD/$2 ;; esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"
cat >demo.tly <<'TLY'
-- Leading declarations must not prevent CLI manifest parsing.
%{$Literal="a } b"}
%{$Pipe=`printf '%s\n\n' stdout`}
%{$Fd=`printf '%s' fd >&6`, sink=FD[6]}; # optional semicolon
%{$File=`printf '%s' 'a } b' > capture.out`, sink=Path[capture.out]}
%{$Escaped=`printf '%s' 'a\`b'`, sink=STDOUT}
G:Declare(Program, type: CLI, specs: YAML) {
  $schema: "CLISpecs.schema.json@v1"
  name: "MetaFixture"
};
Meta:Literal;
Meta:Pipe;
Meta:Fd;
Meta:File;
Meta:Escaped;
Meta:ExitStat;
G:System{exit 3};
Meta:ExitStat;
%{$Late=`printf '%s' startup; exit 7`}
Meta:Late;
Proc:Define(name: arg) {
  Proc:Param(name: input, type: String);
  Proc:Returns(type: String);
  Proc:Return { Meta:ARGV(index: 1); };
};
TLY
"$tilly" check demo.tly > out
[ ! -e capture.out ]
"$tilly" inspect demo.tly > inspect
[ ! -e capture.out ]
grep -F 'MetaFixture' inspect >/dev/null
"$tilly" run demo.tly arg 'user arg' > out
cat > expected <<'OUT'
a } b
stdout
fd
a } b
a`b
7
3
3
startup
user arg
OUT
cmp expected out
[ "$(cat capture.out)" = 'a } b' ]
"$tilly" run "$root/examples/MetaVariables.tly" read_os > out
printf 'bar\nfrom-stdout\nfrom-fd\n%s\n' "$(uname -s)" > expected
cmp expected out

cat >builtins.tly <<'TLY'
G:Declare(Program, type: CLI, specs: YAML) {
  $schema: "CLISpecs.schema.json@v1"
  name: "Builtins"
};
Meta:OS; Meta:Arch; Meta:UID; Meta:GID;
Meta:UUID; Meta:UUID; Meta:ExitStat;
Meta:PWD; Meta:ARGV; Meta:ARGC;
Meta:Env(name: "TILLY_META_KEY"); Meta:Env;
Meta:Shell; Meta:Home; Meta:CPUID; Meta:FD;
Meta:FileName; Meta:DirName; Meta:Time;
TLY
env -i PATH=/usr/bin:/bin HOME="$tmp" TILLY_META_KEY=visible \
  "$tilly" run "$tmp/builtins.tly" > out
python3 - "$tmp" <<'PY'
import json, os, re, sys, time
from pathlib import Path
lines = Path('out').read_text().splitlines()
assert len(lines) == 19, lines
assert lines[:4] == [os.uname().sysname, os.uname().machine, str(os.getuid()), str(os.getgid())]
assert re.fullmatch(r"[a-f0-9]{8}-[a-f0-9]{4}-4[a-f0-9]{3}-[89ab][a-f0-9]{3}-[a-f0-9]{12}", lines[4])
assert lines[4] == lines[5]
assert lines[6:11] == ['0', str(Path.cwd()), '[]', '0', 'visible']
assert json.loads(lines[11])['TILLY_META_KEY'] == 'visible'
assert lines[12:14] == ['/bin/sh', sys.argv[1]]
assert int(lines[14]) >= -1
assert lines[15:18] == ['1', 'builtins.tly', sys.argv[1]]
assert abs(int(lines[18]) - time.time()) < 30
PY

reject() {
    diagnostic=$1
    shift
    if "$tilly" "$@" > out 2> error; then
        echo "unexpected success: $*" >&2
        exit 1
    fi
    grep -F "$diagnostic" error >/dev/null || { cat error >&2; exit 1; }
}
head -n 4 builtins.tly > base
{ printf '%%{$A=`touch never`}\n'; cat base; printf 'Meta:Unknown;\n'; } > bad.tly
reject 'unknown meta variable' run bad.tly
[ ! -e never ]
{ printf '%%{$A=x}\n%%{$A=y}\n'; cat base; } > bad.tly
reject 'duplicate meta variable' check bad.tly
{ printf '%%{$OS=x}\n'; cat base; } > bad.tly
reject 'cannot redefine built-in' check bad.tly
{ printf '%%{$A=`true`, sink=FD[0]}\n'; cat base; } > bad.tly
reject 'expected meta sink FD in 1..255' check bad.tly
{ printf '%%{$A=`true`, sink=Path[capture.fifo]}\n'; cat base; printf 'Meta:A;\n'; } > bad.tly
mkfifo capture.fifo
reject 'Path sink must be a regular file' run bad.tly
{ cat base; printf 'Proc:Define(name: no) { %%{$A=x}; };\n'; } > bad.tly
reject 'meta declarations must be top-level' check bad.tly
{ cat base; printf 'Meta:ARGV(index: 0);\n'; } > bad.tly
reject 'positive integer index' check bad.tly
{ printf '%%{$A=`head -c 17000000 /dev/zero`}\n'; cat base; } > bad.tly
reject 'meta capture byte limit exceeded' run bad.tly
