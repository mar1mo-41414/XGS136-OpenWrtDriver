// barprobe: mmap a PCI sysfs resource file, scan for facility cookies.
// Usage: barprobe <resource-path> <size>
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>

static void dump(const uint8_t *p, size_t off, size_t len) {
    for (size_t i = 0; i < len; i += 16) {
        printf("%08zx  ", off + i);
        for (size_t j = 0; j < 16 && i + j < len; j++) printf("%02x ", p[i + j]);
        printf("\n");
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s <resource> <size>\n", argv[0]); return 2; }
    const char *path = argv[1];
    size_t size = (size_t)strtoull(argv[2], NULL, 0);
    int fd = open(path, O_RDONLY | O_SYNC);
    if (fd < 0) { perror("open"); return 1; }
    uint8_t *m = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { perror("mmap"); return 1; }

    printf("== head 128 bytes of %s ==\n", path);
    dump(m, 0, 128);

    if (argc >= 5) {
        size_t doff = (size_t)strtoull(argv[3], NULL, 0);
        size_t dlen = (size_t)strtoull(argv[4], NULL, 0);
        if (doff + dlen <= size) {
            printf("== dump at 0x%zx len 0x%zx ==\n", doff, dlen);
            dump(m + doff, doff, dlen);
        }
    }

    const uint32_t cookies[2] = {0xAFACAFACu, 0xD0FAC10Du};
    const char *names[2] = {"FACILITY", "BARMAP"};
    for (int c = 0; c < 2; c++) {
        int hits = 0;
        for (size_t off = 0; off + 4 <= size; off += 4) {
            uint32_t v;
            memcpy(&v, m + off, 4);
            if (v == cookies[c]) {
                if (hits < 8) {
                    printf("== %s cookie 0x%08x at offset 0x%zx ==\n", names[c], cookies[c], off);
                    dump(m + off, off, 128);
                }
                hits++;
            }
        }
        printf("%s cookie total hits: %d\n", names[c], hits);
    }
    munmap(m, size);
    close(fd);
    return 0;
}
