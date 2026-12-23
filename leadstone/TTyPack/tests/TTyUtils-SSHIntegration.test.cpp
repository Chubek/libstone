#include <TTyUtils/TTyUtils-SSH.hpp>
#include <cassert>
#include <cstdlib>
#include <string>
#include <netinet/in.h>

int main() {
#ifndef TTYPACK_WITH_SSH
    assert(!ttyutils::ssh::available);
#else
    using namespace ttyutils;
    const auto* port = std::getenv("TTYPACK_TEST_SSH_PORT");
    const auto* user = std::getenv("TTYPACK_TEST_SSH_USER");
    const auto* key = std::getenv("TTYPACK_TEST_SSH_KEY");
    const auto* known = std::getenv("TTYPACK_TEST_SSH_KNOWN_HOSTS");
    const auto* file = std::getenv("TTYPACK_TEST_SFTP_FILE");
    if (!port || !user || !key || !known || !file) return 77;
    const net::Addr address{"127.0.0.1", static_cast<std::uint16_t>(std::stoi(port))};
    ssh::KnownHosts hosts;
    hosts.file(known);
    ssh::KnownHosts untrusted;
    untrusted.add(address.host);
    assert(!ssh::Session::connect(address, untrusted));
    auto link = net::Link::connect(address);
    assert(link);
    ssh::Session session(std::move(*link));
    assert(session.handshake(address));
    assert(session.host_key_sha256().size() == 64);
    assert(!session.auth(ssh::Auth::key_file(user, key)));
    ssh::KnownHosts bad;
    assert(bad.pin(address.host, address.port, std::string(64, '0')));
    assert(!session.verify(bad));
    assert(session.verify(hosts));
    assert(session.auth(ssh::Auth::key_file(user, key)));
    {
        auto channel = session.open_channel();
        assert(channel.connected() && channel.exec("printf hello"));
        char bytes[16];
        const auto n = channel.read(bytes, sizeof(bytes));
        assert(n && std::string_view(bytes, *n) == "hello");
        while (!channel.eof()) { const auto k = channel.read(bytes, sizeof(bytes)); assert(k); }
        assert(channel.exit_status() == 0);
    }
    {
        auto sftp = session.sftp();
        assert(sftp.connected());
        const std::string data(65536, 'q');
        assert(sftp.write(file, data));
        assert(!sftp.write(file, "overwrite"));
        assert(sftp.read(file) == data);
        assert(!sftp.read(file, 100));
        assert(sftp.stat(file)->size == data.size());
        assert(sftp.remove(file));
    }
    if (std::getenv("TTYPACK_TEST_SSH_FORWARD")) {
        auto listener = net::Listener::bind({"127.0.0.1", 0});
        assert(listener);
        ::sockaddr_in bound{};
        ::socklen_t size = sizeof(bound);
        assert(::getsockname(listener->fd(), reinterpret_cast<::sockaddr*>(&bound), &size) == 0);
        auto channel = session.forward({"127.0.0.1", ntohs(bound.sin_port)});
        assert(channel.connected());
        auto remote = listener->accept();
        assert(remote && remote->write("forward"));
        char bytes[16];
        const auto count = channel.read(bytes, sizeof(bytes));
        assert(count && std::string_view(bytes, *count) == "forward");
        channel.close();
        auto reverse = session.listen_forward();
        assert(reverse.connected() && reverse.port() > 0);
        auto connection = net::Link::connect({"127.0.0.1", static_cast<std::uint16_t>(reverse.port())});
        assert(connection);
        auto inbound = reverse.accept();
        assert(inbound.connected() && connection->write("reverse"));
        const auto n = inbound.read(bytes, sizeof(bytes));
        assert(n && std::string_view(bytes, *n) == "reverse");
    }
    if (std::getenv("TTYPACK_TEST_SSH_PTY")) {
        auto pty = session.open_pty();
        assert(pty.connected() && pty.resize(81, 25));
        assert(pty.write("exit\n"));
    }
    session.close();
    assert(!session.authenticated());
#endif
}
