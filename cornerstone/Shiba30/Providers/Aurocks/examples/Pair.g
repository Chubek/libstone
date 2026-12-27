%{
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static struct { char *left, *right; } pair_data;
%}
%start pair
pair: word ':' word { pair_data.left=$1; pair_data.right=$3; $$=&pair_data; };
word: /[a-z]+/ { $$=$TOKEN; };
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
    size_t a=strlen(pair_data.left),b=strlen(pair_data.right);
    if(a+b+1!=n)return 3;
    printf("SHIBA30-TREE/1\nAST\nN\tword\t0\t%zu\t",a);
    hex(pair_data.left);
    printf("\t-\nN\tword\t%zu\t%zu\t",a+1,n);
    hex(pair_data.right);
    printf("\t-\nN\tpair\t0\t%zu\t-\t0,1\nR\t2\n",n);
    free(pair_data.left);free(pair_data.right);
    return 0;
}
