// SPDX-License-Identifier: GPL-3.0-only
#include "sense_config.h"
#include "nvs.h"
#include <string.h>
int sense_config_valid(const hg_sense_wifi *c) {
    if (!c || !memchr(c->ssid,0,sizeof c->ssid) || !memchr(c->password,0,sizeof c->password)) return 0;
    size_t sn=strlen(c->ssid),pn=strlen(c->password);
    if (sn<1 || sn>32 || pn<8 || pn>63) return 0;
    for(size_t i=0;i<sn;i++) if((unsigned char)c->ssid[i]<32 || (unsigned char)c->ssid[i]==127) return 0;
    for(size_t i=0;i<pn;i++) if((unsigned char)c->password[i]<32 || (unsigned char)c->password[i]>126) return 0;
    return 1;
}
int sense_config_load(hg_sense_wifi *config) {
    memset(config,0,sizeof *config);
    nvs_handle_t h;
    if(nvs_open("hgsense",NVS_READONLY,&h)!=ESP_OK) return 0;
    size_t sn=sizeof config->ssid,pn=sizeof config->password;
    int ok=nvs_get_str(h,"ssid",config->ssid,&sn)==ESP_OK && nvs_get_str(h,"password",config->password,&pn)==ESP_OK;
    nvs_close(h);
    if(!ok || !sense_config_valid(config)) { memset(config,0,sizeof *config);return 0; }
    return 1;
}
