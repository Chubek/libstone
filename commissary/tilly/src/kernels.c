#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_YAML
#define MULIB_IMPL_JSON
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_BUFFER
#define MULIB_IMPL_INET4
#define MULIB_IMPL_INET6
#define MULIB_IMPL_URI
#define MULIB_IMPL_HTTP
#define MULIB_IMPL_WEBFRAMEWORK
#define MULIB_IMPL_FILESERVER
#define MULIB_FILESERVER_POSIX
#define MULIB_IMPL_SEXPR
#define MULIB_IMPL_SYSCALL
#include "mulib-sexpr.h"
#include "mulib-syscall.h"
#define MULIB_IMPL_PEG
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_CDD_MARKUP_TREE
#include "mulib-peg.h"
#include "mulib-markup-tree.h"

#include "mulib-fileserver.h"
#include "mulib-yaml.h"
