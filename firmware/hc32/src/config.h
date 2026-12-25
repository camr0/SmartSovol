#ifndef SH01_CONFIG_H
#define SH01_CONFIG_H
#include "sh01_remote.h"
#define FW_VERSION "1.5.1"
/* SmartSovol additions, reported over the remote link. */
#define SMARTSOVOL_FW_MAJOR 1
#define SMARTSOVOL_FW_MINOR 1
#define SH01_STR_(x) #x
#define SH01_STR(x) SH01_STR_(x)
#define SMARTSOVOL_FW_VERSION SH01_STR(SMARTSOVOL_FW_MAJOR) "." SH01_STR(SMARTSOVOL_FW_MINOR)
#define SH01_REMOTE_BACKOFF_MS SH01R_BACKOFF_MS /* sh01_remote.h */
#define SH01_REMOTE_STRETCH_POLLS 500u
#define SH01_FAN_START_MS 500u
#define SH01_TEMP_MIN_C 40u
#define SH01_TEMP_MAX_C 70u
#define SH01_TEMP_STEP_C 5u
#define SH01_CHAMBER_FAULT_X10 730
#define SH01_TIME_MIN_H 1u
#define SH01_TIME_DEFAULT_H 6u
#define SH01_TIME_MAX_H 96u
#define SH01_TIME_PRESET_VALUES 1u, 2u, 3u, 4u, 5u, 6u, 8u, 10u, 12u, 18u, 24u, 32u, 48u, 72u, 96u
/* Append new codes: never renumber the durations already stored by 1.1--1.4.1. */
#define SH01_TIME_STORAGE_VALUES 6u, 8u, 10u, 12u, 18u, 24u, 32u, 48u, 72u, 96u, 1u, 2u, 3u, 4u, 5u
#define SH01_CHECKPOINT_MS 60000ul
#define SH01_RESUME_WAIT_MS 5000ul
#define SH01_JOURNAL_BASE 0x7000ul
#define SH01_JOURNAL_PAGE_BYTES 512ul
#define SH01_JOURNAL_PAGES 8ul
#define SH01_KEY_DEBOUNCE_MS 30ul
#define SH01_KEY_HOLD_MS 1500ul
#define SH01_MENU_TIMEOUT_MS 5000ul
#define SH01_SCREEN_INTERVAL_MS 4000ul
#define SH01_ERROR_VIEW_MS 5000ul
#define SH01_TARGET_VIEW_MS 5000ul
#define SH01_ERROR_BLINK_MS 500ul
#define SH01_SENSOR_CONFIRM_FRAMES 3u
#define SH01_SENSOR_RETRY_MS 20ul
#define SH01_SHT_READ_TIMEOUT_MS 30ul
#define SH01_SENSOR_STALE_MS 3000ul
#define SH01_SENSOR_PERIOD_MS 1000ul
#define SH01_SENSOR_WAIT_MS 500ul
/* Factory mean ADC *10: OFF below1419, ON at/above1860. */
#define SH01_PLATE_OFF_ADC_X10 1419u
#define SH01_PLATE_ON_ADC_X10 1860u
#endif
