#include "runtime.hpp"

#include <stdexcept>

#ifdef ARCHBOX_WITH_EBPF

#include "../bpf/policy.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cerrno>
#include <cstdio>
#include <memory>
#include <set>
#include <string_view>
#include <system_error>

#include <arpa/inet.h>
#include <bpf/bpf.h>
#include <bpf/libbpf.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <linux/openat2.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

namespace archbox {
namespace {

const fs::path cgroup_mount = "/sys/fs/cgroup";

class Fd {
public:
    explicit Fd(int fd = -1) noexcept : fd_(fd) {}
    ~Fd() { if (fd_ >= 0) close(fd_); }
    Fd(const Fd &) = delete;
    Fd &operator=(const Fd &) = delete;
    Fd(Fd &&other) noexcept : fd_(other.fd_) { other.fd_ = -1; }
    Fd &operator=(Fd &&other) noexcept {
        std::swap(fd_, other.fd_);
        return *this;
    }
    int get() const noexcept { return fd_; }
private:
    int fd_;
};

[[noreturn]] void fail(const std::string &message, int error = errno) {
    throw std::system_error(error, std::generic_category(), "ArchBox eBPF: " + message);
}

Fd checked_fd(int fd, const std::string &message) {
    if (fd < 0)
        fail(message);
    Fd original(fd);
    if (fd >= 3)
        return original;
    const int replacement = fcntl(fd, F_DUPFD_CLOEXEC, 3);
    if (replacement < 0)
        fail("keep cgroup descriptor above stdio");
    return Fd(replacement);
}

Fd open_directory(int base, const fs::path &path, __u64 resolution) {
    const open_how how{O_CLOEXEC | O_DIRECTORY | O_RDONLY, 0,
                       resolution | RESOLVE_NO_SYMLINKS};
    const auto description = "open cgroup directory " + path.string();
    const auto fd = static_cast<int>(syscall(SYS_openat2, base, path.c_str(), &how, sizeof(how)));
    return checked_fd(fd, description);
}

std::string read_control(int directory, const char *name) {
    const auto file = checked_fd(openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), name);
    std::array<char, 4096> buffer;
    std::string result;
    for (;;) {
        const auto count = read(file.get(), buffer.data(), buffer.size());
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            fail(name);
        if (count == 0)
            return result;
        result.append(buffer.data(), static_cast<std::size_t>(count));
        if (result.size() > buffer.size())
            throw std::runtime_error(std::string("ArchBox: unexpected cgroup content in ") + name);
    }
}

ssize_t write_control(int fd, std::string_view value) noexcept {
    ssize_t count;
    do {
        count = write(fd, value.data(), value.size());
    } while (count < 0 && errno == EINTR);
    return count;
}

void write_control(int directory, const char *name, std::string_view value) {
    const auto file = checked_fd(openat(directory, name, O_WRONLY | O_CLOEXEC | O_NOFOLLOW), name);
    const auto count = write_control(file.get(), value);
    if (count != static_cast<ssize_t>(value.size()))
        fail(name, count < 0 ? errno : EIO);
}

struct stat verify_directory(int fd) {
    struct stat identity{};
    if (fstat(fd, &identity) < 0)
        fail("stat cgroup directory");
    if ((identity.st_uid != 0 && identity.st_uid != geteuid()) ||
        (identity.st_mode & (S_IWGRP | S_IWOTH)) != 0)
        throw std::runtime_error("ArchBox: cgroup directory must be controlled by root or the launcher");
    return identity;
}

Fd open_parent(const fs::path &setting) {
    auto directory = open_directory(AT_FDCWD, cgroup_mount, 0);
    struct statfs filesystem{};
    if (fstatfs(directory.get(), &filesystem) < 0)
        fail("inspect cgroup mount");
    if (filesystem.f_type != CGROUP2_SUPER_MAGIC)
        throw std::runtime_error("ArchBox: /sys/fs/cgroup is not a cgroup v2 mount");
    verify_directory(directory.get());

    if (setting.empty() || setting == cgroup_mount)
        return directory;
    const auto relative = setting.lexically_relative(cgroup_mount);
    if (!setting.is_absolute() || relative.empty())
        throw std::runtime_error("ArchBox: cgroup_parent must be an absolute path under /sys/fs/cgroup");
    for (const auto &part : relative) {
        if (part.empty() || part == "." || part == ".." ||
            part.native().find('\0') != std::string::npos)
            throw std::runtime_error("ArchBox: invalid cgroup_parent path component");
        directory = open_directory(directory.get(), part, RESOLVE_BENEATH | RESOLVE_NO_XDEV);
        verify_directory(directory.get());
    }
    if (read_control(directory.get(), "cgroup.type") != "domain\n")
        throw std::runtime_error("ArchBox: cgroup_parent must be a domain cgroup");
    return directory;
}

std::string leaf_name() {
    std::array<unsigned char, 16> random{};
    const auto size = getrandom(random.data(), random.size(), 0);
    if (size != static_cast<ssize_t>(random.size()))
        fail("generate cgroup name", size < 0 ? errno : EIO);
    std::string name = "archbox-";
    constexpr char digits[] = "0123456789abcdef";
    for (const auto byte : random) {
        name += digits[byte >> 4];
        name += digits[byte & 15];
    }
    return name;
}

archbox_cidr_key parse_cidr(std::string_view input) {
    archbox_cidr_key key{};
    const auto slash = input.find('/');
    const std::string address(input.substr(0, slash));
    if (address.find('\0') != std::string::npos)
        throw std::runtime_error("ArchBox: embedded NUL in IP address rule");

    unsigned width;
    if (inet_pton(AF_INET, address.c_str(), key.address) == 1) {
        key.family = ARCHBOX_IPV4;
        width = 32;
    } else if (inet_pton(AF_INET6, address.c_str(), key.address) == 1) {
        key.family = ARCHBOX_IPV6;
        width = 128;
    } else {
        throw std::runtime_error("ArchBox: invalid IP address in CIDR rule: " + std::string(input));
    }

    unsigned prefix = width;
    if (slash != std::string_view::npos) {
        const auto text = input.substr(slash + 1);
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, prefix);
        if (result.ec != std::errc{} || result.ptr != end || prefix > width)
            throw std::runtime_error("ArchBox: invalid CIDR prefix: " + std::string(input));
    }

    // Linux puts IPv4-mapped IPv6 destinations on the wire as IPv4 packets.
    constexpr std::array<__u8, 12> mapped{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (key.family == ARCHBOX_IPV6 && std::equal(mapped.begin(), mapped.end(), key.address)) {
        if (prefix < 96)
            throw std::runtime_error("ArchBox: IPv4-mapped CIDR prefix must be at least /96");
        std::copy_n(key.address + 12, 4, key.address);
        std::fill(key.address + 4, key.address + 16, 0);
        key.family = ARCHBOX_IPV4;
        prefix -= 96;
    }
    key.prefixlen = 32 + prefix;

    // Canonicalize host bits so equivalent rules replace the same map key.
    const auto full_bytes = prefix / 8;
    const auto remaining_bits = prefix % 8;
    if (remaining_bits != 0)
        key.address[full_bytes] &= static_cast<__u8>(0xffu << (8 - remaining_bits));
    std::fill(key.address + full_bytes + (remaining_bits != 0), key.address + 16, 0);
    return key;
}

struct PeerRules {
    std::vector<archbox_cidr_key> allowed;
    std::vector<archbox_cidr_key> denied;
};

PeerRules peer_rules(const Settings &settings) {
    if (settings.whitelist.size() > ARCHBOX_CIDR_LIMIT ||
        settings.blacklist.size() > ARCHBOX_CIDR_LIMIT)
        throw std::runtime_error("ArchBox: too many CIDR rules");
    PeerRules rules;
    for (const auto &entry : settings.whitelist)
        rules.allowed.push_back(parse_cidr(entry));
    if (rules.allowed.empty())
        rules.allowed = {parse_cidr("0.0.0.0/0"), parse_cidr("::/0")};
    for (const auto &entry : settings.blacklist)
        rules.denied.push_back(parse_cidr(entry));
    return rules;
}

struct Hook {
    std::string_view section;
    bpf_prog_type program_type;
    bpf_attach_type attach_type;
};

constexpr std::array hooks{
    Hook{"cgroup/dev", BPF_PROG_TYPE_CGROUP_DEVICE, BPF_CGROUP_DEVICE},
    Hook{"cgroup/sock_create", BPF_PROG_TYPE_CGROUP_SOCK, BPF_CGROUP_INET_SOCK_CREATE},
    Hook{"cgroup_skb/ingress", BPF_PROG_TYPE_CGROUP_SKB, BPF_CGROUP_INET_INGRESS},
    Hook{"cgroup_skb/egress", BPF_PROG_TYPE_CGROUP_SKB, BPF_CGROUP_INET_EGRESS},
    Hook{"cgroup/connect4", BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET4_CONNECT},
    Hook{"cgroup/connect6", BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_INET6_CONNECT},
    Hook{"cgroup/sendmsg4", BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP4_SENDMSG},
    Hook{"cgroup/sendmsg6", BPF_PROG_TYPE_CGROUP_SOCK_ADDR, BPF_CGROUP_UDP6_SENDMSG},
};
constexpr std::size_t builtin_hook_count = 4;

using Object = std::unique_ptr<bpf_object, decltype(&bpf_object__close)>;

fs::path builtin_path() {
    Dl_info info{};
    if (dladdr(&builtin_hook_count, &info) == 0 || !info.dli_fname)
        throw std::runtime_error("ArchBox: cannot locate the built-in eBPF policy");
    return fs::canonical(info.dli_fname).parent_path() / "archbox-policy" / "archbox.bpf.o";
}

Object load_object(const fs::path &path, bool builtin, bool filtered) {
    auto *raw = bpf_object__open_file(path.c_str(), nullptr);
    if (!raw) {
        const int error = errno;
        fail("open " + path.string(), error);
    }
    if (const auto error = libbpf_get_error(raw); error != 0)
        fail("open " + path.string(), static_cast<int>(-error));
    Object object(raw, &bpf_object__close);

    bpf_map *map;
    bpf_object__for_each_map(map, object.get()) {
        if (bpf_map__pin_path(map))
            throw std::runtime_error("ArchBox: map pinning is not supported in " + path.string());
    }

    std::set<bpf_attach_type> present;
    bpf_program *program;
    const auto end = builtin ? hooks.begin() + builtin_hook_count : hooks.end();
    bpf_object__for_each_program(program, object.get()) {
        const std::string_view section(bpf_program__section_name(program));
        const auto match = std::find_if(hooks.begin(), end, [&](const Hook &hook) {
            return hook.section == section && hook.program_type == bpf_program__type(program) &&
                   hook.attach_type == bpf_program__expected_attach_type(program);
        });
        if (match == end)
            throw std::runtime_error("ArchBox: unsupported eBPF section " + std::string(section) +
                                     " in " + path.string());
        const bool first = present.insert(match->attach_type).second;
        if (builtin && !first)
            throw std::runtime_error("ArchBox: duplicate hook in built-in eBPF object");
        if (builtin && !filtered && match->attach_type != BPF_CGROUP_DEVICE) {
            if (const int result = bpf_program__set_autoload(program, false); result < 0)
                fail("disable unused network hook", -result);
        }
    }
    if (present.empty() || (builtin && present.size() != builtin_hook_count))
        throw std::runtime_error("ArchBox: missing eBPF hooks in " + path.string());
    if (const int result = bpf_object__load(object.get()); result < 0)
        fail("load " + path.string(), -result);
    return object;
}

void set_rules(bpf_object *object, const char *map_name, const std::vector<archbox_cidr_key> &keys) {
    const auto *map = bpf_object__find_map_by_name(object, map_name);
    if (!map || bpf_map__type(map) != BPF_MAP_TYPE_LPM_TRIE ||
        bpf_map__key_size(map) != sizeof(archbox_cidr_key) || bpf_map__value_size(map) != sizeof(__u32))
        throw std::runtime_error(std::string("ArchBox: missing or incompatible built-in map: ") + map_name);
    const int fd = bpf_map__fd(map);
    const __u32 present = 1;
    for (const auto &key : keys) {
        if (const int result = bpf_map_update_elem(fd, &key, &present, BPF_ANY); result < 0)
            fail(std::string("set CIDR rule in ") + map_name, -result);
    }
    if (const int result = bpf_map_freeze(fd); result < 0)
        fail(std::string("freeze CIDR map ") + map_name, -result);
}

std::vector<__u32> effective_programs(int leaf, bpf_attach_type type) {
    __u32 flags = 0;
    __u32 count = 0;
    if (const int result = bpf_prog_query(leaf, type, BPF_F_QUERY_EFFECTIVE, &flags, nullptr, &count);
        result < 0)
        fail("query effective cgroup programs", -result);
    std::vector<__u32> ids(count);
    if (count != 0) {
        if (const int result = bpf_prog_query(leaf, type, BPF_F_QUERY_EFFECTIVE, &flags, ids.data(), &count);
            result < 0)
            fail("read effective cgroup programs", -result);
        ids.resize(count);
    }
    return ids;
}

void attach_object(int leaf, bpf_object *object) {
    bpf_program *program;
    bpf_object__for_each_program(program, object) {
        if (!bpf_program__autoload(program))
            continue;
        const int fd = bpf_program__fd(program);
        const auto type = bpf_program__expected_attach_type(program);
        auto required = effective_programs(leaf, type);
        bpf_prog_info info{};
        __u32 length = sizeof(info);
        if (const int result = bpf_obj_get_info_by_fd(fd, &info, &length); result < 0)
            fail("identify cgroup program", -result);
        required.push_back(info.id);
        // The cgroup owns the attachments until removal, even if the supervisor dies.
        if (const int result = bpf_prog_attach(fd, leaf, type, BPF_F_ALLOW_MULTI); result < 0)
            fail(std::string("attach ") + bpf_program__section_name(program), -result);
        const auto actual = effective_programs(leaf, type);
        if (!std::all_of(required.begin(), required.end(), [&](const auto id) {
                return std::find(actual.begin(), actual.end(), id) != actual.end();
            }))
            throw std::runtime_error("ArchBox: eBPF attachment would replace an inherited cgroup policy");
    }
}

} // namespace

struct BpfSandbox::State {
    Fd parent;
    Fd leaf;
    Fd kill_file;
    std::string name;
    bool created = false;
    bool migration_attempted = false;

    void create(const fs::path &parent_path) {
        parent = open_parent(parent_path);
        name = leaf_name();
        if (mkdirat(parent.get(), name.c_str(), 0700) < 0)
            fail("create isolated cgroup (requires a writable trusted cgroup parent)");
        created = true;
        leaf = open_directory(parent.get(), name, RESOLVE_BENEATH | RESOLVE_NO_XDEV);
        verify_directory(leaf.get());
        if (read_control(leaf.get(), "cgroup.type") != "domain\n" ||
            !read_control(leaf.get(), "cgroup.procs").empty())
            throw std::runtime_error("ArchBox: new cgroup is not an empty domain");
        write_control(leaf.get(), "cgroup.max.depth", "0");
        if (read_control(leaf.get(), "cgroup.max.depth") != "0\n")
            throw std::runtime_error("ArchBox: could not forbid nested cgroups");
        kill_file = checked_fd(openat(leaf.get(), "cgroup.kill", O_WRONLY | O_CLOEXEC | O_NOFOLLOW),
                               "open cgroup.kill");
    }

    ~State() {
        if (!created)
            return;
        if (migration_attempted && write_control(kill_file.get(), "1") != 1)
            std::fprintf(stderr, "ArchBox: could not kill members of cgroup %s\n", name.c_str());

        struct stat opened{}, named{};
        if (fstat(leaf.get(), &opened) == 0 &&
            fstatat(parent.get(), name.c_str(), &named, AT_SYMLINK_NOFOLLOW) == 0 &&
            opened.st_dev == named.st_dev && opened.st_ino == named.st_ino) {
            for (int attempt = 0; attempt < 100; ++attempt) {
                if (unlinkat(parent.get(), name.c_str(), AT_REMOVEDIR) == 0 || errno == ENOENT)
                    return;
                if (!migration_attempted || errno != EBUSY)
                    break;
                usleep(10000);
            }
        }
        std::fprintf(stderr, "ArchBox: could not remove cgroup %s; existing hooks remain attached\n",
                     name.c_str());
    }
};

BpfSandbox::BpfSandbox(const Settings &settings, const Paths &paths) {
    if (settings.backend != "ebpf")
        throw std::runtime_error("ArchBox: eBPF setup requires the ebpf backend");
    const bool filtered = settings.network == "filter";
    if (!filtered && settings.network != "none" && settings.network != "host")
        throw std::runtime_error("ArchBox: invalid network mode for the eBPF backend");
    const auto rules = filtered ? peer_rules(settings) : PeerRules{};
    auto state = std::make_unique<State>();
    state->create(settings.cgroup_parent);
    auto builtin = load_object(builtin_path(), true, filtered);
    if (filtered) {
        set_rules(builtin.get(), "allowed", rules.allowed);
        set_rules(builtin.get(), "denied", rules.denied);
    }
    attach_object(state->leaf.get(), builtin.get());
    for (const auto &name : settings.bpf_plugins) {
        const auto path = find_addon(paths, "plugins", name);
        if (path.empty())
            throw std::runtime_error("ArchBox: eBPF plugin not found: " + name);
        const auto plugin = load_object(path, false, filtered);
        attach_object(state->leaf.get(), plugin.get());
    }
    state_ = state.release();
}

BpfSandbox::~BpfSandbox() {
    delete state_;
}

void BpfSandbox::attach(pid_t pid) {
    if (pid <= 0 || state_->migration_attempted)
        throw std::runtime_error("ArchBox: expected one gated child for eBPF cgroup attachment");

    // Only migrate a live child of this supervisor. The caller must keep it gated
    // and must not reap it concurrently while this function is running.
    siginfo_t status{};
    if (waitid(P_PID, static_cast<id_t>(pid), &status, WEXITED | WNOHANG | WNOWAIT) < 0)
        fail("verify gated child");
    if (status.si_pid != 0 || !read_control(state_->leaf.get(), "cgroup.procs").empty())
        throw std::runtime_error("ArchBox: gated child exited or isolated cgroup is already occupied");

    const auto text = std::to_string(pid);
    state_->migration_attempted = true;
    write_control(state_->leaf.get(), "cgroup.procs", text);
    if (read_control(state_->leaf.get(), "cgroup.procs") != text + "\n")
        throw std::runtime_error("ArchBox: could not verify the gated child as the sole cgroup member");
}

} // namespace archbox

#else

namespace archbox {

BpfSandbox::BpfSandbox(const Settings &, const Paths &) {
    throw std::runtime_error("ArchBox: eBPF backend unavailable in this build");
}

BpfSandbox::~BpfSandbox() = default;

void BpfSandbox::attach(pid_t) {
    throw std::runtime_error("ArchBox: eBPF backend unavailable in this build");
}

} // namespace archbox

#endif
