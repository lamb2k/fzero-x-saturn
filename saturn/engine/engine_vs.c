/* VS Battle race side (ENG_VS_LIVE; docs/VS_BUILD.md). The result snapshot and, until the front end (Codex, C-195 / C-196)
 * publishes its own, a gate-only entry. Draft: to be matched to the front end's contract once it lands. */
#include "engine_vs.h"

#if ENG_VS_LIVE
#ifndef ENG_VS_ENTRY_EXTERNAL
/* Gate-only entry: two distinct machines, COM on. The front end's SELECT replaces this (define ENG_VS_ENTRY_EXTERNAL). */
fzx_vs_entry_t fzx_vs_entry = { FZX_VS_PLAYERS, 9, 1, 0, { { 0, 0, 0, 0 }, { 1, 0, 0, 0 } } };
#endif
fzx_vs_result_t fzx_vs_result;
#endif
