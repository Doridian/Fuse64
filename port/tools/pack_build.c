/*
 * pack.c's builder alone (port/tools/pack_check.py compiles it with
 * host/pack*.c for a version): the ROM image a resource pack makes, written
 * to a file, as the port makes it at startup (docs/PORT.md, "Resource
 * packs").
 *
 *   pack_build PACK OUT [-v]
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../host/pack.h"
#include "port.h"

int host_verbose;

void host_fatal(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("pack_build: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    exit(1);
}

void host_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: pack_build PACK OUT [-v]\n");
        return 2;
    }
    host_verbose = argc > 3 && !strcmp(argv[3], "-v");
    uint32_t size;
    int edited;
    uint8_t *rom = pack_build_rom(argv[1], &size, &edited);
    FILE *f = fopen(argv[2], "wb");
    if (!f || fwrite(rom, 1, size, f) != size) {
        fprintf(stderr, "pack_build: can't write %s\n", argv[2]);
        return 1;
    }
    fclose(f);
    printf("%s\n", edited ? "edited" : "the ROM");
    free(rom);
    return 0;
}
