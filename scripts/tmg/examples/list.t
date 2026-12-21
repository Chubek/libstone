main: ignore(ws) parse(count);
count: list(item,(<,>)) eof decimal(n) = { 1 < items> * };
list: proc(x,sep) x ( sep list(x,sep) | () );
item: smark ignore(0) any(letter) string(letter) [n++];
n: 0;
letter: <<abcdefghijklmnopqrstuvwxyz>>;
ws: << 	
>>;
