%option noyywrap
%lua {
    define("date", "{digit}{4}-{digit}{2}-{digit}{2}");
    define("digit", "\d");
}
%%
{date}       { printf("DATE %s\n", yytext); }
[ \t\r\n]+   { }
.            { }
%%
int main(void) {
    yylex();
    yylex_destroy();
    return 0;
}
