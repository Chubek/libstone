#include "archvirt_boot.h"

static void byte(uint16_t port, uint8_t c) {
    __asm__ volatile ("outb %0, %1" : : "a"(c), "Nd"(port));
}

static int decimal(const uint8_t *input, uint64_t size, uint64_t *at, unsigned *out) {
    unsigned v = 0, n = 0;
    while (*at < size && input[*at] >= '0' && input[*at] <= '9') {
        if (n++ == 3) return 0;
        v = v * 10 + (unsigned)(input[(*at)++] - '0');
    }
    *out = v;
    return n != 0;
}

void guest_main(const struct ArchVirtBootInfo *boot) {
    if (boot->magic != ARCHVIRT_BOOT_MAGIC || boot->version != 1 || boot->architecture != 62)
        return;
    const uint16_t port = (uint16_t)boot->serial_base;
    const uint8_t *input = (const uint8_t *)(uintptr_t)boot->image_base;
    const uint64_t size = boot->image_size;
    uint64_t at = 0;
    unsigned a = 0, b = 0;
    if (size > 8 || !input || !decimal(input, size, &at, &a) || at == size ||
        input[at++] != ' ' || !decimal(input, size, &at, &b) ||
        (at != size && (at + 1 != size || input[at] != '\n'))) {
        const char *error = "expected two decimal integers\n";
        while (*error) byte(port, (uint8_t)*error++);
        return;
    }
    unsigned sum = a + b;
    uint8_t digits[4];
    unsigned count = 0;
    do { digits[count++] = '0' + sum % 10; sum /= 10; } while (sum);
    while (count) byte(port, digits[--count]);
    byte(port, '\n');
}
