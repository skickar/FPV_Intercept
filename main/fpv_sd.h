/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* Bus must be initialized and all non-SD CS lines high. Never formats. */
void fpv_sd_init(SemaphoreHandle_t shared_spi);
void fpv_sd_service(void); /* display task only; never performs filesystem I/O */
bool fpv_sd_command(const char *line,char *reply,size_t size);
int fpv_sd_mode(void); /* 0 off, 1 sparse live, 2 log */
typedef struct {
    bool ready;
    unsigned mode,seconds,saved,dropped,outstanding;
    int error;
} fpv_sd_ui_t;
void fpv_sd_ui(fpv_sd_ui_t *out);
bool fpv_sd_idle(void);
/* Diagnostic console only: capture has stopped, recording off and queue empty. */
void fpv_sd_export(bool (*send)(const void *,size_t));
