/* Native launcher for structured semantic modules. */
#include "../SDK/ldemiurge.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

static int status;
static int64_t host(const int64_t *a, size_t n) {
    if (n != 2) return -1;
    if (a[0] == -5 && a[1] >= 0 && a[1] <= 255) return putchar((unsigned char)a[1]) == EOF ? -1 : 0;
    if (a[0] != -4) return -1;
    status=(int)((uint64_t)a[1] & 255u);
    return 0;
}
int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr,"usage: demirun module\n"); return 1; }
    FILE *f=fopen(argv[1],"rb");
    if (!f) { perror(argv[1]); return 1; }
    if (fseek(f,0,SEEK_END)) { fclose(f); return 1; }
    long length=ftell(f);
    if (length<1 || length>64*1024*1024 || fseek(f,0,SEEK_SET)) { fclose(f); return 1; }
    char *buf=malloc((size_t)length+1);
    if (!buf || fread(buf,1,(size_t)length,f)!=(size_t)length) { free(buf); fclose(f); return 1; }
    fclose(f); buf[length]=0;
    char *data=buf;
    if (data[0]=='#' && data[1]=='!') {
        data=strchr(data,'\n');
        if (!data) { free(buf); return 1; }
        ++data;
    }
    data[strcspn(data,"\r\n")]=0;
    if (demiurge_execute(data,host)) {
        fprintf(stderr,"Demiurge: %s\n",demiurge_error()); free(buf); return 1;
    }
    free(buf);
    return status;
}
