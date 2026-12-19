/*
 * The save: the 4 Kbit EEPROM as a 512-byte file in the N64's byte order
 * (fuse64.<version>.eep in --save-dir), written through at every write.  No
 * controller pak is plugged in (port/src/pfs.c).
 */
#include <stdio.h>
#include <string.h>

#include "host.h"
#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
/* Module.syncSave(), if the page has one: port/host/web/host_web.ts */
extern void host_page_save(void);
#endif

static uint8_t eeprom[512];
static int loaded;
static char path[1024];
int host_eeprom_blank;

static void load(void) {
    if (loaded)
        return;
    loaded = 1;
    if (host_eeprom_blank)
        return;
#if defined(VERSION_JP)
    const char *v = "jp";
#elif defined(VERSION_EU)
    const char *v = "eu";
#else
    const char *v = "us";
#endif
    snprintf(path, sizeof path, "%s/fuse64.%s.eep", host_save_dir, v);
    FILE *f = fopen(path, "rb");
    if (f) {
        if (fread(eeprom, 1, sizeof eeprom, f) != sizeof eeprom)
            memset(eeprom, 0, sizeof eeprom);
        fclose(f);
    }
}

void host_eeprom_read(int block, void *dst) {
    load();
    memcpy(dst, eeprom + (block & 63) * 8, 8);
}

void host_eeprom_write(int block, const void *src) {
    load();
    memcpy(eeprom + (block & 63) * 8, src, 8);
    if (host_eeprom_blank)
        return;
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(eeprom, 1, sizeof eeprom, f);
        fclose(f);
    }
#if defined(__EMSCRIPTEN__) && defined(PORT_WASM_WEB)
    /* the page keeps it in IndexedDB (port/web/shell.html) */
    host_page_save();
#endif
}

const uint8_t *host_eeprom_bytes(void) {
    load();
    return eeprom;
}

int host_pak_present(int pad) {
    (void)pad;
    return 0;
}

/* the console's state (state.c): the EEPROM's bytes (the game's writes go
   through to the file as well; a restore doesn't write it) */
void host_saves_state(HostStateAdd add) {
    load();
    add(eeprom, sizeof eeprom, "saves.eeprom");
}
