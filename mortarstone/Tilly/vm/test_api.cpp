// Test double only for the process boundary and ArchVirt ABI wiring. Never
// linked into tilly-vm; native VM execution is a separate integration test.
#include "archvirt.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <new>
#include <string>
#include <unistd.h>

namespace {
struct State {
    ArchVirtSerial send{};
    void* user{};
    bool overflow{}, stall{};
    const char* error = "test harness ABI mismatch";
};
}

extern "C" {
void* archvirt_create() { return new (std::nothrow) State; }
void archvirt_destroy(void* vm) { delete static_cast<State*>(vm); }
const char* archvirt_last_error(void* vm) { return static_cast<State*>(vm)->error; }
int archvirt_set_serial(void* vm, ArchVirtSerial send, void* user) {
    auto& s = *static_cast<State*>(vm);
    s.send = send;
    s.user = user;
    return 0;
}
int archvirt_initialize(void* vm, const ArchVirtConfig* c) {
    auto& s = *static_cast<State*>(vm);
    if (!c || c->struct_size != sizeof(*c) || std::strcmp(c->backend, "kvm") ||
        std::strcmp(c->machine, "x86_64") || c->flags || c->instruction_limit ||
        c->archml_path || c->firmware_path || c->cmdline || c->memory_mb != 64 ||
        std::getenv("DOMVIRT_OS") || ::fcntl(9, F_GETFD) != -1) return -1;
    const auto sealed = [](const char* path) {
        const int fd = open(path, O_RDONLY);
        if (fd < 0) return false;
        const int seals = fcntl(fd, F_GET_SEALS);
        close(fd);
        return seals >= 0 && (seals & (F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL)) ==
            (F_SEAL_WRITE | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL);
    };
    if (!sealed(c->kernel_path) || !s.send || s.send(s.user, 0, 0xff) != 0) return -1;
    std::ifstream elf(c->kernel_path, std::ios::binary);
    char id[4]{};
    elf.read(id, 4);
    if (!elf || std::memcmp(id, "\177ELF", 4)) return -1;
    if (!c->image_path) {
        s.error = "test KVM unavailable";
        return -1;
    }
    if (!sealed(c->image_path)) return -1;
    std::ifstream input(c->image_path);
    std::string mode;
    std::getline(input, mode);
    s.stall = mode == "stall";
    s.overflow = mode == "overflow";
    return (s.stall || s.overflow || mode == "20 22") ? 0 : -1;
}
int archvirt_start(void*) { return 0; }
int archvirt_wait(void* vm) {
    auto& s = *static_cast<State*>(vm);
    if (s.stall) for (;;) pause();
    if (s.overflow) {
        for (size_t i = 0; i <= 65536; ++i) s.send(s.user, 1, 'x');
    } else {
        for (const unsigned char c : std::string("42\x1b\n")) s.send(s.user, 1, c);
    }
    return 0;
}
}
