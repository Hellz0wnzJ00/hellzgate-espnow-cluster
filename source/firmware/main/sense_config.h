// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { char ssid[33]; char password[64]; } hg_sense_wifi;
int sense_config_valid(const hg_sense_wifi *config);
int sense_config_load(hg_sense_wifi *config);
#ifdef __cplusplus
}
#endif
