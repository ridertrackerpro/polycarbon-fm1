/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Marco Carbone
 * Structure from the fm1-base template, Copyright (C) 2026 Charles Vestal */
/* PolyCarbon FM1: the app's half of the contract with the platform (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "POLYCARBON"
#define APP_SPLASH_RGB RGB(255, 176, 40)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */
#define APP_SYSEX                        /* PolyCarbon's state comes as SysEx (app.c, app_sysex) */
int app_sysex(const uint8_t *p, uint32_t n);

enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);
