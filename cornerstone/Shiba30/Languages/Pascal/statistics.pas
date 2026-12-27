{ independent parser: comments remain in the CST }
PrOgRaM Statistics;
const Limit = 5 * 2; Banner = 'it''s Pascal';
type Count = Integer;
var Total, I: Count; Mean: Real; Ready: Boolean; Title: String;
function Square(N: Count): Count;
begin
  Square := N * n
end;
procedure Accumulate(var Sum: Count; Upper: Count);
var Counter: Count;
  procedure Step;
  begin
    sum := Sum + Square(Counter)
  end;
begin
  for Counter := 1 to Upper do Step
end;
begin
  Total := 0;
  Accumulate(Total, limit);
  Mean := Total / Limit;
  Ready := Mean > 0.0;
  Title := Banner;
  I := 1;
  while I <= 2 do I := I + 1;
  repeat I := I - 1 until I = 0;
  for I := 2 downto 1 do writeln(I);
  if Ready then writeln(Title, Mean) else writeln('empty')
end.
