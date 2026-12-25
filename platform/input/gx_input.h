/* GATE-nx own portable controller state; no SDK or game dependency. */
#ifndef GX_INPUT_H
#define GX_INPUT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Own stable physical labels. No HOME/Capture injection or stick pseudo-buttons. */
enum {
 GX_BTN_A=1u<<0,GX_BTN_B=1u<<1,GX_BTN_X=1u<<2,GX_BTN_Y=1u<<3,
 GX_BTN_LSTICK=1u<<4,GX_BTN_RSTICK=1u<<5,GX_BTN_L=1u<<6,GX_BTN_R=1u<<7,
 GX_BTN_ZL=1u<<8,GX_BTN_ZR=1u<<9,GX_BTN_PLUS=1u<<10,GX_BTN_MINUS=1u<<11,
 GX_BTN_LEFT=1u<<12,GX_BTN_UP=1u<<13,GX_BTN_RIGHT=1u<<14,GX_BTN_DOWN=1u<<15,
 GX_BTN_LSL=1u<<16,GX_BTN_LSR=1u<<17,GX_BTN_RSL=1u<<18,GX_BTN_RSR=1u<<19
};
#define GX_INPUT_BUTTON_MASK UINT64_C(0xfffff)
#define GX_INPUT_SOURCE_NO1 1u
#define GX_INPUT_SOURCE_HANDHELD 2u
#define GX_INPUT_AXIS_MAX 32767
typedef enum {
 GX_INPUT_OK=0,GX_INPUT_BAD_ARG,GX_INPUT_BAD_CONFIG,GX_INPUT_FRAME_ORDER,GX_INPUT_NOT_LIVE
} gx_input_status;
typedef struct {int16_t x,y;} gx_input_stick;
typedef struct {
 uint16_t left_deadzone,right_deadzone; /* radial Q15, 0..32766 */
 uint64_t enabled_buttons;             /* subset of own stable mask */
} gx_input_config;
#define GX_INPUT_DEFAULT_CONFIG {4096,4096,GX_INPUT_BUTTON_MASK}
typedef struct {
 uint64_t held,down,up; /* own masks, raw provider edges diagnostic only */
 int32_t lx,ly,rx,ry;
 uint32_t sources,style;
 bool connected,focused,suspended,running,rearm;
} gx_input_raw;
typedef struct {
 uint64_t frame,held,pressed,released;
 gx_input_stick left,right; /* symmetric Q15, radial length <=32767 */
 uint32_t sources,style;
 bool connected,focused,suspended,running,active;
 bool rebaselined;          /* first active, source/style change, resume */
 bool connection_changed;  /* effective connected state changed */
 bool source_changed;      /* accepted sources/style changed */
 bool sample_consistent;   /* raw connected + source/style geometry */
 bool provider_edges_valid;/* continuous active raw sequence only */
 bool provider_edges_match;/* diagnostic, never generates gameplay edges */
} gx_input_frame;
typedef struct {
 gx_input_config config;
 uint64_t last_frame,previous_held,previous_raw,blocked;
 uint32_t previous_sources,previous_style;
 bool live,have_frame,was_active,was_connected,stopped,block_l,block_r;
} gx_input_state;
#define GX_INPUT_STATE_INIT {0}
/* Single-owner state, no cross-thread calls. Valid caller-owned storage;
 * init/update refuse bad scalar arguments/overlapping ranges without write.
 * Frame IDs strictly increasing (no wrap; explicit reinit starts new session).
 * On deactivation emit one release, neutral sticks. On re-entry/source
 * change/rearm, held buttons blocked until each released and sticks until
 * their normalized output is zero (including Q15 rounding). Prevent ghost presses/movement across focus changes.
 * Exit latches stopped until init; no external system action. */
gx_input_status gx_input_init(gx_input_state *s,gx_input_config config);
gx_input_status gx_input_can_frame(const gx_input_state *s,uint64_t frame,const gx_input_frame *out);
gx_input_status gx_input_update(gx_input_state *s,uint64_t frame,const gx_input_raw *raw,gx_input_frame *out);
gx_input_status gx_input_deadzone(int32_t x,int32_t y,uint16_t dz,gx_input_stick *out);
#ifdef __cplusplus
}
#endif
#endif
