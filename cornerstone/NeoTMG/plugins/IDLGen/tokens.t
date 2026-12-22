/* NeoIDL's scanner is a TMG translator. Each lexeme becomes one line. */
main: ignore(ws)
loop: eof\done parse(token)\loop fail;
done: ;
token: smark ignore(0) ( word | number | punct ) scopy = { 1 * };
word: any(first) string(rest);
number: any(digit) string(digit);
punct: any(<<{}():,;=>>);
first: <<abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_>>;
rest: <<abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789>>;
digit: <<0123456789>>;
ws: << 	

>>;
