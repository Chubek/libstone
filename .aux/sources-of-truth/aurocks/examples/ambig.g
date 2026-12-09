%name Ambig
%terminal NUM /[0-9]+/
%ignore /[ \t\r\n]+/
%start e
%%
e : e "+" e
  | e "*" e
  | NUM
  | "(" e ")"
  ;
