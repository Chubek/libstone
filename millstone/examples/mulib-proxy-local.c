/* One local client, one allowed endpoint. Run with --serve to listen. */
#define _GNU_SOURCE
#define MULIB_IMPL_PROXY_ENDPOINT
#define MULIB_IMPL_PROXY_IO
#define MULIB_IMPL_SOCKS5
#define MULIB_IMPL_SOCKS
#define MULIB_IMPL_HTTP_PROXY
#define MULIB_IMPL_PROXY_POLICY
#define MULIB_IMPL_PROXY
#define MULIB_IMPL_RELAY
#define MULIB_IMPL_PROXY_SERVER
#include "mulib-proxy-server.h"

int main(int argc, char **argv)
{
  if (argc!=2 || strcmp(argv[1],"--serve")) {
    puts("Use --serve for one SOCKS5 connection on 127.0.0.1:1080 to 127.0.0.1:8000");
    return 0;
  }
  mulib_proxy_rule_t allow;
  if (mulib_proxy_rule(&allow,"127.0.0.1",32,8000,8000,1)) return 1;
  struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(1080),
                            .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
  int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
  if (fd<0 || bind(fd,(struct sockaddr *)&local,sizeof local) || listen(fd,1)) {
    perror("listen");
    if (fd>=0) close(fd);
    return 1;
  }
  int client=accept4(fd,NULL,NULL,SOCK_CLOEXEC);
  close(fd);
  if (client<0) { perror("accept"); return 1; }
  struct timeval tv={10,0};
  int r=0;
  if (setsockopt(client,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv)
      || setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv)) r=-errno;
  else r=mulib_proxy_serve_socks5(client,&allow,1,5000,30000);
  close(client);
  if (r) fprintf(stderr,"session failed (%s)\n",strerror(-r));
  return r!=0;
}
