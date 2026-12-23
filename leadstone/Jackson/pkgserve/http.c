#include "dombuild/service_internal.h"
#include <curl/curl.h>
#include <unistd.h>
#include <string.h>

int dbld_http(dbld_store *s, const char *url, const char *destination, const char *protocols) {
    FILE *out = fopen(destination, "wb");
    if (!out) return dbld_fail(s, "cannot create download destination");
    CURL *curl = curl_easy_init();
    if (!curl) { fclose(out); return dbld_fail(s, "cannot initialize curl"); }
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, protocols);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, protocols);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 300L);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
    CURLcode result = curl_easy_perform(curl);
    curl_easy_cleanup(curl);
    int rc = fclose(out);
    if (result != CURLE_OK || rc) {
        unlink(destination);
        return dbld_fail(s, "download failed: %s", curl_easy_strerror(result));
    }
    return 0;
}
int dbld_download(dbld_store *s, const char *url, const char *destination) {
    return dbld_http(s, url, destination, "http,https,ftp,ftps");
}
