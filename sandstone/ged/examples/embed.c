#include <ged/ged.h>
#include <stdio.h>
#include <string.h>
int main(void){
    ged_error error={0};ged_runtime* r=ged_runtime_create(NULL,&error);
    ged_session* s=NULL;ged_result* encoded=NULL;ged_result* decoded=NULL;
    int rc=1;
    if(!r||ged_load_reference(r,"rv64-mini",0,NULL,&error)!=GED_OK)goto done;
    s=ged_open(r,"rv64-mini",NULL,&error);if(!s)goto done;
    uint64_t arguments[]={1,2,3};
    encoded=ged_encode(s,"rv64.add",arguments,3,&error);
    if(!encoded||ged_result_status(encoded)!=GED_OK)goto done;
    size_t n;const uint8_t* bytes=ged_result_bytes(encoded,&n);
    decoded=ged_decode(s,bytes,n,&error);
    if(!decoded||ged_result_status(decoded)!=GED_OK||strcmp(ged_result_form(decoded),"rv64.add"))goto done;
    puts(ged_result_form(decoded));rc=0;
done:
    if(rc)fprintf(stderr,"GED: %s\n",error.message);
    ged_result_destroy(decoded);ged_result_destroy(encoded);ged_session_destroy(s);ged_runtime_destroy(r);
    return rc;
}
