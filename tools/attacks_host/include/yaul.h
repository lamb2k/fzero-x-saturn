/* HOST stand-in for yaul.h (tools/attacks_host): engine_scenes.h includes it for the scene hooks; the Practice reference only reads fzx_session. */
#ifndef FZX_ATK_HOST_YAUL_H
#define FZX_ATK_HOST_YAUL_H
typedef struct { unsigned char opaque[32]; } vdp1_cmdt_t;   /* only named by the scene hooks */
#endif
