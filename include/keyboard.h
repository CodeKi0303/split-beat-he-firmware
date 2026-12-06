#ifndef C77_KEYBOARD_H
#define C77_KEYBOARD_H
#include "platform.h"
#include "rapid_trigger.h"
#include <stddef.h>
enum { C77_HALL=14, C77_INPUTS=28, C77_CONFIG_BYTES=476 };
enum { C77_OK=0,C77_BAD_COMMAND,C77_BAD_PACKET,C77_BAD_INDEX,C77_BAD_CONFIG,C77_BUSY,C77_CAL_INVALID,C77_NOT_READY,C77_STORAGE_ERROR };
enum { C77_BINDING_KEY_CHORD=6, C77_CAP_KEY_CHORD=0x2000 };
enum { C77_CAP_SAVE_OUTPUT=0x4000 };
enum { C77_KEY_RETRIGGER=0x08, C77_CAP_RETRIGGER=0x40000 };
enum { C77_CAP_ADC_TUNING=0x8000,C77_CAP_ADC_PAIR=0x10000,C77_CAP_ADC_PAIR_READ=0x20000 };
/* Travel thresholds, STATUS.travel and ADC_TRACE travel use 0..10000. */
enum { C77_CAP_FINE_TRAVEL=0x80000 };
/* 0.3.46+: curve_id 2 and command 0x4C read/write the shared custom curve. */
enum { C77_CAP_CUSTOM_CURVE=0x200000, C77_OP_CUSTOM_CURVE=0x4C, C77_CURVE_BYTES=2*RT_CUSTOM_CURVE_POINTS };
/* 0.3.48+: kind 7 moves the mouse pointer. modifiers = axis (0 X, 1 Y);
 * code = signed speed. Hall keys: px/s at full depth, scaled by the reported
 * travel. MX/knob-click inputs: px/s, ramping from 30% to 100% over 350 ms.
 * Encoder directions: px per detent.
 * 0.3.49+: on encoder directions the last byte (third_key) is an acceleration
 * strength A 0..15: below 5 detents/s each detent moves code px; the gain then
 * rises linearly to (1+A)x at 40 detents/s. Other inputs keep it 0. */
enum { C77_BINDING_POINTER=7, C77_CAP_POINTER=0x400000, C77_POINTER_MAX=4000,
       C77_CAP_POINTER_ACCEL=0x800000, C77_POINTER_ACCEL_MAX=15 };
/* Extended GET/SET_KEY uses the old reserved LE u16 at offset 20. */
enum { C77_CAP_FIXED_RELEASE=0x02000000, C77_OP_EXT_KEY=0x4E };
enum { C77_CAP_WISH_CURVE=0x04000000 };
/* 0.7.0: SAVE keeps the scan rate and moving average, and the left half
 * applies them to the right half by itself whenever the right connects. */
enum { C77_CAP_ADC_PERSIST=0x08000000, C77_ADC_TUNING_BYTES=5, C77_STATUS_RIGHT_ADC_PENDING=0x10 };
typedef struct { uint16_t released,pressed,actuation,rt_press,rt_release,top_deadzone,noise,bottom_deadzone,curve_id,fixed_release; uint8_t flags; } c77_key_config;
/* Chords pack the first two usages into code, low byte first. A zero
 * third_key means the chord has two ordinary keys. */
typedef struct { uint16_t code; uint8_t kind,modifiers,third_key; } c77_binding;
/* curve is the shared RT_CURVE_CUSTOM table. It is not part of the 476-byte
 * key/binding encoding; storage and INFO config_crc append it. */
typedef struct { c77_key_config keys[C77_HALL]; c77_binding bindings[C77_INPUTS]; uint16_t curve[RT_CUSTOM_CURVE_POINTS]; } c77_config;
/* 0.4.0+: four profiles of the per-profile settings: each Hall key's actuation,
 * press/release RT, top/bottom deadzone and RT/retrigger flags, plus all 28
 * bindings. Calibration endpoints, the enabled/calibrated flags, noise
 * deadband, curve_id and the custom curve stay shared by every profile. The
 * live c77_config always holds the active profile; slots[active] is refreshed
 * from it when switching or saving. Command 0x4D lists, selects, creates,
 * deletes and renames profiles; names are 16 bytes, NUL-padded UTF-8 (empty
 * means a host-chosen default). */
enum { C77_PROFILES=4, C77_PROFILE_NAME_BYTES=16, C77_PROFILE_KEY_FLAGS=0x02|C77_KEY_RETRIGGER,
       C77_PROFILE_BYTES=C77_HALL*11+C77_INPUTS*6+C77_PROFILE_NAME_BYTES,
       C77_V80_BANK_BYTES=2+C77_PROFILES*C77_PROFILE_BYTES,
       C77_PROFILE_BANK_BYTES=C77_V80_BANK_BYTES+2*C77_PROFILES*C77_HALL,
       C77_OP_PROFILE=0x4D, C77_CAP_PROFILES=0x1000000 };
typedef struct { uint16_t actuation,rt_press,rt_release,top_deadzone,bottom_deadzone,fixed_release; uint8_t flags; } c77_profile_key;
typedef struct { c77_profile_key keys[C77_HALL]; c77_binding bindings[C77_INPUTS]; uint8_t name[C77_PROFILE_NAME_BYTES]; } c77_profile;
typedef struct { uint8_t active,used; c77_profile slots[C77_PROFILES]; } c77_profile_bank;
typedef struct {
    c77_config config;
    c77_profile_bank profiles;
    rt_key_t keys[C77_HALL];
    c77_sample_t sample[2];
    uint16_t filtered[C77_HALL],travel[C77_HALL],encoder_previous[4];
#if SCAN_DUAL_96K
    uint32_t filtered_q5[7];
    uint8_t filtered_q5_ready[7];
#endif
    uint32_t seen_sequence[2],pressed_mask,digital_since[6];
    uint8_t seen[2],digital_candidate[6],digital_state[6];
#if SCAN_ADC_ASYNC
    uint32_t local_bank_sequence[2],local_bank_time[2];
    uint8_t local_banks_seen,local_banks_valid;
#endif
    uint8_t output,dirty,stored_valid,save_requested;
    uint8_t right_adc_pending; /* right half not yet confirmed on the left's ADC tuning */
    bool save_output, restore_output_pending;
    uint32_t generation,errors;
    uint32_t uptime_ms,uptime_anchor_us;
    uint8_t cal_key,cal_state;
    uint16_t cal_rest,cal_pressed,cal_count,cal_min,cal_max;
    uint32_t cal_sum,cal_started;
    uint8_t pending[8],pulse[8];
    uint32_t pulse_started[8];
    int32_t wheel_pending,pan_pending;
    uint32_t pulse_drops;
    /* One outstanding event/key: 1 await held ACK, 2 release, 3 repress.
     * Epoch tags bind ACKs to actual published phases, never mailbox intent. */
    /* Pointer motion (kind 7): whole-pixel backlog per axis, sub-pixel
     * remainder in 1e-6 px, last tick time and press start of held inputs. */
    int32_t pointer_pending[2],pointer_frac[2];
    uint32_t pointer_last,pointer_held,pointer_since[20];
    /* Previous detent time per encoder direction for pointer acceleration. */
    uint32_t encoder_event_at[8];
    uint8_t encoder_event_seen;
    uint8_t retrigger[C77_HALL];
    uint16_t retrigger_mask;
    uint32_t retrigger_epoch, retrigger_since[C77_HALL], retrigger_tag[C77_HALL];
} c77_engine;
uint16_t c77_crc16(const uint8_t *p,size_t n);
uint32_t c77_crc32(const uint8_t *p,size_t n);
void c77_defaults(c77_config *cfg);
bool c77_config_valid(const c77_config *cfg);
void c77_config_encode(const c77_config *cfg,uint8_t out[C77_CONFIG_BYTES]);
bool c77_config_decode(c77_config *cfg,const uint8_t in[C77_CONFIG_BYTES]);
/* Custom curve: 15 little-endian u16. Decode rejects a non-monotonic table. */
void c77_curve_encode(const uint16_t curve[RT_CUSTOM_CURVE_POINTS],uint8_t out[C77_CURVE_BYTES]);
bool c77_curve_decode(uint16_t curve[RT_CUSTOM_CURVE_POINTS],const uint8_t in[C77_CURVE_BYTES]);
/* CRC32 of the key/binding encoding followed by the custom curve. */
uint32_t c77_config_crc(const c77_config *cfg);
/* Profiles. capture copies the per-profile fields of cfg into p (keeping its
 * name); apply writes p's fields into cfg and fails without change if the
 * result is invalid. init makes a bank with cfg as the only, active profile. */
void c77_profile_capture(c77_profile *p,const c77_config *cfg);
bool c77_profile_apply(c77_config *cfg,const c77_profile *p);
void c77_profiles_init(c77_profile_bank *bank,const c77_config *cfg);
bool c77_profile_name_valid(const uint8_t name[C77_PROFILE_NAME_BYTES]);
bool c77_profiles_valid(const c77_profile_bank *bank,const c77_config *cfg);
/* [scan rate Hz u32 LE, moving-average window]: 8/16/32/64/96 kHz, window 1/2/4/6/8. */
bool c77_adc_tuning_valid(const uint8_t tuning[C77_ADC_TUNING_BYTES]);
void c77_profiles_encode(const c77_profile_bank *bank,uint8_t out[C77_PROFILE_BANK_BYTES]);
bool c77_profiles_decode(c77_profile_bank *bank,const uint8_t *in,size_t length,const c77_config *cfg);
/* Decode a 0..1000-unit record written by firmware <=0.3.42 into 0..10000 units. */
bool c77_config_decode_legacy(c77_config *cfg,const uint8_t in[C77_CONFIG_BYTES]);
void c77_engine_init(c77_engine *e,const c77_config *cfg,uint32_t generation,bool stored);
void c77_disable(c77_engine *e);
bool c77_enable_output(c77_engine *e,uint32_t now);
bool c77_source_fresh(const c77_engine *e,unsigned side,uint32_t now);
void c77_update(c77_engine *e,unsigned side,const c77_sample_t *s,uint32_t now);
#if SCAN_ADC_ASYNC
bool c77_update_left_bank(c77_engine *e,unsigned bank,const c77_sample_t *s,uint32_t now);
#endif
void c77_tick(c77_engine *e,uint32_t now);
void c77_report(const c77_engine *e,uint8_t keyboard[32],uint16_t *consumer);
/* Use the actual completed USB bitmap, not a freshly generated report. */
void c77_keyboard_report_acked(c77_engine *e,const uint8_t actual[32],uint32_t now);
/* Synchronous compatibility helper; asynchronous transports use the API above. */
void c77_keyboard_acked(c77_engine *e,uint32_t now);
void c77_consumer_acked(c77_engine *e,uint32_t now);
void c77_mouse_peek(const c77_engine *e,int8_t *wheel,int8_t *pan);
uint8_t c77_mouse_buttons(const c77_engine *e);
void c77_mouse_accepted(c77_engine *e,int8_t wheel,int8_t pan);
/* Integrate held pointer bindings up to now (call once per mouse report). */
void c77_pointer_tick(c77_engine *e,uint32_t now);
void c77_pointer_peek(const c77_engine *e,int8_t *x,int8_t *y);
void c77_pointer_accepted(c77_engine *e,int8_t x,int8_t y);
void c77_mouse_acked(c77_engine *e,uint8_t buttons,uint32_t now);
/* type 0 keyboard (32 bytes), 1 mouse (buttons byte), 2 consumer (LE u16).
 * Called ONLY with a completed USB transfer and the original snapshot tag. */
void c77_retrigger_report_acked(c77_engine *e,unsigned type,const uint8_t *actual,uint32_t tag,uint32_t now);
/* Returns false for an unrecognizable packet; otherwise produces one reply. */
bool c77_command(c77_engine *e,const uint8_t request[64],uint8_t reply[64],uint32_t now,uint8_t usb_speed,uint16_t flash_kib);
#endif
