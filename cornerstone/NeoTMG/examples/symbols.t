/* Assign a stable number to each distinct lowercase word. */
main: table(names) ignore(space)
loop: eof\done parse(entry)\loop fail;
done: discard(names);
entry: smark ignore(0) any(letter) string(letter)
       enter(names,index) decimal(index) getnam(names,index) = { 2 < > 1 * };
index: 0;
letter: <<abcdefghijklmnopqrstuvwxyz>>;
space: << 	
>>;
