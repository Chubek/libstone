#include "dombuild/service_internal.h"
int dbld_ftp(dbld_store *s, const char *url, const char *destination) {
    return dbld_http(s, url, destination, "ftp,ftps");
}
