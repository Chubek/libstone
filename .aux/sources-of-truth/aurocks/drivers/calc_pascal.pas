program calc_pascal;
{$mode objfpc}{$H+}
uses AurockParser, SysUtils;

function DoRule(r: Integer; const args: array of TAurockValue): TAurockValue;
begin
  case r of
    1: Result := args[0] + args[2];
    2: Result := args[0] - args[2];
    4: Result := args[0] * args[2];
    5: if args[2] = 0 then Result := 0 else Result := args[0] div args[2];
    9: Result := args[1];
  else
    Result := args[0];
  end;
end;

function DoLeaf(term: Integer; const text: PAnsiChar; len: Integer): TAurockValue;
var i: Integer; n: TAurockValue;
begin
  n := 0;
  if term = 0 then
    for i := 0 to len - 1 do n := n * 10 + (Ord(text[i]) - Ord('0'));
  Result := n;
end;

var res: TAurockResult;
begin
  AurockRule := @DoRule;
  AurockLeaf := @DoLeaf;
  res := AurockParse(ParamStr(1));
  if not res.Ok then begin writeln('error: ', res.Error); Halt(1); end;
  writeln(res.Value);
  writeln('trees=', res.Trees, ' ambiguous=', res.Ambiguous,
          ' profile=', AurockProfile);
end.
