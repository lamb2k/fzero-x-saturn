/* Options (ENG_SCENES=1): the player's settings, kept in backup RAM as the separate file FZXSET so the records
 * files keep their layout. An absent or invalid file means the defaults (stereo). */
#ifndef FZX_ENGINE_SETTINGS_H
#define FZX_ENGINE_SETTINGS_H
#include <stdbool.h>
#include <stdint.h>

/* Reads FZXSET (after fzx_records_load has readied the backup library) and applies it. */
void fzx_settings_load(void);
bool fzx_settings_mono(void);
/* Sets the sound mode, applies it to the sound chip's mixer and saves it. False when the write failed. */
bool fzx_settings_set_mono(bool mono);
/* Applies the kept mode to the sound chip (stereo or mono mix). */
void fzx_settings_apply(void);
/* Deletes the settings file and resets to defaults (the records and ghosts are erased by fzx_records_erase_all). */
void fzx_settings_reset(void);
/* Captures: [0] loads, [1] 1 when a valid file was read, [2] mono, [3] saves, [4] last save status, [5] erases. */
extern volatile uint32_t fzx_settings_report[8];
#endif
