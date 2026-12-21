main: ignore(space) parse(line);
line: expr eof = { 1 * };
expr: term
more: addop/done term = { 3 < > 1 < > 2 } bundle\more;
term: factor
nextop: mulop/done factor = { 3 < > 1 < > 2 } bundle\nextop;
factor: <(> expr <)> | number;
number: smark ignore(0) any(digit) string(digit) scopy;
addop: <+> = { <+> } | <-> = { <-> };
mulop: <*> = { <*> } | </> = { </> };
done: ;
digit: <<0123456789>>;
space: << 	
>>;
