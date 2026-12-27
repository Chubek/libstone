%{
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static struct { char *left, *right; } expression;
%}
%start expression
expression: number '+' number { expression.left=$1; expression.right=$3; $$=&expression; };
number: /[0-9]+/ { $$=$TOKEN; };
%%
static void hex(const char *s) {
    for (;*s;s++) printf("%02x",(unsigned char)*s);
}
int main(void) {
    char input[4096];
    size_t n=fread(input,1,sizeof input-1,stdin);
    if(ferror(stdin)||!feof(stdin)||memchr(input,0,n))return 1;
    input[n]=0;
    if(!yyparse(input))return 2;
    size_t a=strlen(expression.left),b=strlen(expression.right);
    if(a+b+1!=n)return 3;
    printf("SHIBA30-TREE/1\nAST\nN\tint\t0\t%zu\t",a);hex(expression.left);
    printf("\t-\nN\tfield.Number.value\t0\t%zu\t-\t0\nN\tNumber\t0\t%zu\t-\t1\n",a,a);
    printf("N\tint\t%zu\t%zu\t",a+1,n);hex(expression.right);
    printf("\t-\nN\tfield.Number.value\t%zu\t%zu\t-\t3\nN\tNumber\t%zu\t%zu\t-\t4\n",a+1,n,a+1,n);
    printf("N\tfield.Add.left\t0\t%zu\t-\t2\nN\tfield.Add.right\t%zu\t%zu\t-\t5\n",a,a+1,n);
    printf("N\tAdd\t0\t%zu\t-\t6,7\nR\t8\nCST\nN\toriginal\t0\t%zu\t",n,n);
    hex(input);printf("\t-\nR\t0\n");
    free(expression.left);free(expression.right);
    return 0;
}
