/* Options settings file (engine_settings.h). */
#include <stddef.h>
#include <string.h>
#include <yaul.h>
#include <bup.h>
#include "engine_settings.h"
#include "engine_records.h"

#define SET_MAGIC 0x465A5853u /* "FZXS" */
#define SET_VERSION 1u
#define SCSP_COMMON_REG (*(volatile uint16_t *)0x25B00400u)
#define SCSP_MONO 0x8000u

typedef struct { uint32_t magic, version, bytes, crc; uint8_t mono, pad[3]; } set_file_t;
static set_file_t io __attribute__((aligned(4)));
static bool mono;
volatile uint32_t fzx_settings_report[8];
static const char file_name[] = "FZXSET";

static uint32_t crc_of(const set_file_t *f) {
    const uint8_t *p = (const uint8_t *)f + offsetof(set_file_t, mono);
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned n = sizeof(*f) - offsetof(set_file_t, mono); n; --n) {
        c ^= *p++;
        for (unsigned k = 0; k < 8u; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
bool fzx_settings_mono(void) { return mono; }
void fzx_settings_apply(void) {
#if ENG_SND
    const uint16_t v = SCSP_COMMON_REG;
    SCSP_COMMON_REG = mono ? (uint16_t)(v | SCSP_MONO) : (uint16_t)(v & ~SCSP_MONO);
#endif
}
void fzx_settings_load(void) {
    fzx_bup_ensure();
    ++fzx_settings_report[0];
    mono = false;
    memset(&io, 0, sizeof(io));
    if (bup_read(BUP_DEVICE_INTERNAL, file_name, &io) == BUP_OK && io.magic == SET_MAGIC && io.version == SET_VERSION &&
        io.bytes == sizeof(io) && io.crc == crc_of(&io)) {
        mono = io.mono != 0u;
        fzx_settings_report[1] = 1u;
    }
    fzx_settings_report[2] = mono;
    fzx_settings_apply();
}
bool fzx_settings_set_mono(bool m) {
    mono = m;
    fzx_settings_apply();
    memset(&io, 0, sizeof(io));
    io.magic = SET_MAGIC; io.version = SET_VERSION; io.bytes = sizeof(io); io.mono = m ? 1u : 0u;
    io.crc = crc_of(&io);
    bup_directory_t dir;
    memset(&dir, 0, sizeof(dir));
    strcpy(dir.filename, file_name);
    strcpy(dir.comment, "FZX OPTIONS");
    dir.language = BUP_LANG_ENGLISH;
    dir.data_size = sizeof(io);
    engine_smpc_quiet(true);
    const bup_status_t s = bup_write(BUP_DEVICE_INTERNAL, &dir, &io, BUP_WRITE_MODE_OVERWRITE);
    engine_smpc_quiet(false);
    ++fzx_settings_report[3];
    fzx_settings_report[4] = s;
    fzx_settings_report[2] = mono;
    return s == BUP_OK;
}
void fzx_settings_reset(void) {
    bup_directory_t d[1];
    ++fzx_settings_report[5];
    if (bup_dir(BUP_DEVICE_INTERNAL, file_name, 1, d) > 0) {
        engine_smpc_quiet(true);
        (void)bup_delete(BUP_DEVICE_INTERNAL, file_name);
        engine_smpc_quiet(false);
    }
    mono = false;
    fzx_settings_report[2] = 0;
    fzx_settings_apply();
}
