#define MULIB_IMPL_ARENA
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_JSON
#define MULIB_IMPL_JSON_SCHEMA
#include "mulib-json-schema.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void check(const char *schema,const char *data,int expect) {
 mulib_json_t *s=mulib_json_parse(schema,strlen(schema),NULL),*v=mulib_json_parse(data,strlen(data),NULL);
 assert(s&&v);
 mulib_jschema_error_t e;
 int got=mulib_jschema_validate(s,v,NULL,&e);
 if(got!=expect)fprintf(stderr,"expected %d got %d (%s): %s %s\n",expect,got,e.keyword,schema,data);
 assert(got==expect);
 mulib_json_destroy(s);mulib_json_destroy(v);
}
int main(void){
 check("{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\",\"minimum\":0}},\"required\":[\"x\"],\"additionalProperties\":false}","{\"x\":42}",1);
 check("{\"type\":\"object\",\"properties\":{\"x\":{\"type\":\"integer\"}},\"required\":[\"x\"],\"additionalProperties\":false}","{\"x\":1.5}",0);
 check("{\"properties\":{\"x\":true},\"additionalProperties\":false}","{\"extra\":1}",0);
 check("{\"required\":[\"x\"]}","{}",0);
 check("{\"anyOf\":[true,{\"unsupported\":true}]}","{}",-1);
 check("{\"type\":[\"boolean\",\"null\"]}","null",1);
 check("{\"type\":[\"string\",\"string\"]}","null",-1);
 check("{\"$defs\":{\"i\":{\"type\":\"integer\"}},\"items\":{\"$ref\":\"#/$defs/i\"}}","[2,3]",1);
 check("{\"$ref\":\"#/default\",\"default\":{}}","{}",-1);
 check("{\"$ref\":\"#\"}","{}",-2);
 check("{\"const\":{\"x\":2,\"y\":3}}","{\"y\":3,\"x\":2}",1);
 check("{\"uniqueItems\":true}","[{\"a\":2},{\"a\":2}]",0);
 check("{\"prefixItems\":[{\"type\":\"number\"}],\"items\":false}","[1,2]",0);
 check("{\"contains\":{\"type\":\"number\"},\"minContains\":2}","[3,null,4]",1);
 check("{\"dependentRequired\":{\"foo\":[\"bar\"]}}","{\"foo\":null}",0);
 check("{\"propertyNames\":{\"minLength\":2}}","{\"a\":1}",0);
 check("{\"minLength\":1,\"maxLength\":1}","\"é\"",1);
 check("{\"if\":{\"const\":1},\"then\":false,\"else\":true}","1",0);
 check("{\"oneOf\":[{},{}]}","1",0);
 check("{\"not\":false}","1",1);
 check("{\"minimum\":3,\"exclusiveMaximum\":5}","5",0);
 check("{\"minItems\":-1}","[]",-1);
 check("{\"$schema\":\"http://json-schema.org/draft-07/schema#\"}","[]",-1);
 check("{\"multipleOf\":3}","9",1);
 check("{\"multipleOf\":3}","10",0);
 check("{\"multipleOf\":0.1}","0.2",-1);
 puts("JSON Schema: 26 cases");
}
