/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE platform contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "BLACKWIRE"
#define APP_SPLASH_RGB RGB(240, 155, 30)
#define APP_SPLASH
#define APP_BLOCK 256u                   /* 5.803 ms per audio block @ 44.1 kHz */
#define APP_OVERLOAD                     /* app_overload -> multi-tier graceful degradation */
#define APP_TOUCH                        /* velocity & pressure (keys 0..19) */
#define APP_BATTERY_RAW                  /* battery level telemetry */
#define APP_REDRAW                       /* screen mirror recovery redraw */

/* Flash store layout: separate settings magic from OFFWORLD */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u}

/* USB Backup & Restore: unique BLACKWIRE magic so backups never collide with OFFWORLD */
#define APP_BACKUP_OBJS {OBJ_SETTINGS}
#define APP_BACKUP_MAGIC 0x574B4C42u     /* "BLKW" */
#define APP_BACKUP_VERSION 1u
#define APP_BACKUP_WHAT "replaces BLACKWIRE settings"
int  app_backup_playing(void);
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
void app_overload(void);
void app_splash(void);
void app_redraw(void);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
