%name Calc
%terminal NUM /[0-9]+/
%terminal ID  /[A-Za-z_][A-Za-z0-9_]*/
%ignore /[ \t\r\n]+/
%start expr
%%
expr : expr "+" term
     | expr "-" term
     | term
     ;
term : term "*" atom
     | term "/" atom
     | atom
     ;
atom : NUM
     | ID
     | "(" expr ")"
     ;
