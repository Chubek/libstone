#!/bin/sh
# Local integration tests; generate disposable TLS credentials and never use
# a production SSH server. SSH integration runs only if its fixture is set.
set -eu
cd "$(dirname "$0")/.."
CXX=${CXX:-c++}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
umask 077
openssl req -x509 -newkey rsa:2048 -nodes -days 1 -subj /CN=localhost \
    -addext 'subjectAltName=DNS:localhost,IP:127.0.0.1' \
    -keyout "$tmp/key.pem" -out "$tmp/cert.pem" >"$tmp/openssl.log" 2>&1
"$CXX" -std=c++20 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -pthread -Iinclude \
    -DTTYPACK_WITH_TLS $(pkg-config --cflags openssl) \
    tests/TTyUtils-SecureTransport.test.cpp $(pkg-config --libs openssl) -o "$tmp/tls"
TTYPACK_TEST_TLS_CERT="$tmp/cert.pem" TTYPACK_TEST_TLS_KEY="$tmp/key.pem" "$tmp/tls"
"$CXX" -std=c++20 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -pthread -Iinclude \
    tests/TTyUtils-VTRegression.test.cpp -o "$tmp/vt"
"$tmp/vt"
if [ -n "${TTYPACK_TEST_SSH_PORT:-}" ]; then
    "$CXX" -std=c++20 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -pthread -Iinclude \
        -DTTYPACK_WITH_SSH $(pkg-config --cflags libssh2) \
        tests/TTyUtils-SSHIntegration.test.cpp $(pkg-config --libs libssh2) -o "$tmp/ssh"
    "$tmp/ssh"
fi
echo 'Secure transport and VT checks passed.'
