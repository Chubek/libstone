#include "dombuild/service_internal.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <signal.h>
#include <poll.h>
#include <errno.h>
#include <string.h>

static volatile sig_atomic_t stopped;
static void stop(int sig) { (void)sig; stopped = 1; }
int dbld_registry_serve(dbld_store *s, const char *host, unsigned port) {
    if (port > 65535) return dbld_fail(s, "invalid registry port");
    struct sockaddr_in address = {.sin_family = AF_INET, .sin_port = htons((uint16_t)port)};
    if (!host || inet_pton(AF_INET, host, &address.sin_addr) != 1) return dbld_fail(s, "registry host must be an IPv4 address");
    int server = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), yes = 1;
    if (server < 0) return dbld_fail(s, "cannot create registry socket");
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    if (bind(server, (struct sockaddr *)&address, sizeof address) || listen(server, 16)) {
        close(server); return dbld_fail(s, "cannot bind registry: %s", strerror(errno));
    }
    socklen_t len = sizeof address; getsockname(server, (struct sockaddr *)&address, &len);
    printf("DOMBuild registry listening on http://%s:%u\n", host, ntohs(address.sin_port)); fflush(stdout);
    struct sigaction action = {0}, old_int, old_term;
    action.sa_handler = stop; sigemptyset(&action.sa_mask);
    sigaction(SIGINT, &action, &old_int); sigaction(SIGTERM, &action, &old_term); stopped = 0;
    int rc = 0;
    while (!stopped) {
        struct pollfd pollfd = {.fd = server, .events = POLLIN};
        int ready = poll(&pollfd, 1, 250);
        if (ready < 0) { if (errno == EINTR) continue; rc = dbld_fail(s, "registry poll failed"); break; }
        if (!ready) continue;
        int client = accept4(server, NULL, NULL, SOCK_CLOEXEC);
        if (client < 0) continue;
        struct timeval timeout = {.tv_sec = 5};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
        char request[8192]; size_t used = 0;
        while (used < sizeof request - 1) {
            ssize_t n = recv(client, request + used, sizeof request - used - 1, 0);
            if (n <= 0) break;
            used += (size_t)n; request[used] = 0;
            if (strstr(request, "\r\n\r\n")) break;
        }
        request[used] = 0;
        char method[16], target[4096], version[16];
        if (!strstr(request, "\r\n\r\n") || sscanf(request, "%15s %4095s %15s", method, target, version) != 3)
            dbld_registry_send(client, 400, "text/plain", "bad request\n", 12);
        else if (strcmp(method, "GET")) dbld_registry_send(client, 405, "text/plain", "GET required\n", 13);
        else dbld_registry_route(s, client, target);
        close(client);
    }
    sigaction(SIGINT, &old_int, NULL); sigaction(SIGTERM, &old_term, NULL); close(server); return rc;
}
