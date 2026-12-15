(* Grammar accepted by ldscript.c. Whitespace and C-style comments separate
   tokens. Quoted names permit spaces; bare -l names denote library requests. *)
script     = { directive [ ";" ] } ;
directive  = "ENTRY" "(" name ")" |
             "SEARCH_DIR" "(" name ")" |
             "INPUT" "(" item { [ "," ] item } ")" ;
item       = library | name ;
library    = "-l" basename | "-l:" basename ;
name       = bare_name | quoted_name ;
