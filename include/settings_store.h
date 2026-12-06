#ifndef C77_SETTINGS_STORE_H
#define C77_SETTINGS_STORE_H
#include "keyboard.h"
enum { SETTINGS_ERROR_NONE=0,SETTINGS_ERROR_ARGUMENT,SETTINGS_ERROR_UNLOCK,SETTINGS_ERROR_ERASE,SETTINGS_ERROR_PROGRAM,SETTINGS_ERROR_VERIFY,SETTINGS_ERROR_CACHE,SETTINGS_ERROR_LAYOUT };
/* bank may be NULL: load ignores it; save stores profile as the only profile. */
int settings_store_load(c77_config *profile,c77_profile_bank *bank,uint32_t *generation,bool *output_enabled);
int settings_store_save(const c77_config *profile,const c77_profile_bank *bank,uint32_t *generation,bool output_enabled);
/* 0.7.0: also the ADC tuning (C77_ADC_TUNING_BYTES). Load gives all zeros when
 * the record has none; save with NULL writes format 81, otherwise format 82. */
int settings_store_load_ex(c77_config *profile,c77_profile_bank *bank,uint32_t *generation,bool *output_enabled,
                           uint8_t adc_tuning[C77_ADC_TUNING_BYTES]);
int settings_store_save_ex(const c77_config *profile,const c77_profile_bank *bank,uint32_t *generation,
                           bool output_enabled,const uint8_t adc_tuning[C77_ADC_TUNING_BYTES]);
uint32_t settings_store_last_error(void);
#endif
