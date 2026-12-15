#pragma once
#include <cstdint>
#include "esp_err.h"
enum { WIFI_IF_STA, WIFI_AUTH_WPA2_PSK, WIFI_FAST_SCAN, WIFI_BAND_MODE_2G_ONLY, WIFI_SECOND_CHAN_NONE };
enum wifi_bandwidth_t { WIFI_BW20 };
enum wifi_ps_type_t { WIFI_PS_NONE };
enum { WIFI_PROTOCOL_11B=1, WIFI_PROTOCOL_11G=2, WIFI_PROTOCOL_11N=4 };
#define ESP_ERR_WIFI_NOT_CONNECT 0x300f
struct wifi_config_t { struct { unsigned char ssid[32], password[64]; int channel; struct { int authmode; } threshold; int scan_method; } sta; };
struct wifi_ap_record_t { int8_t rssi; uint8_t primary; };
esp_err_t esp_wifi_set_config(int, const wifi_config_t *);
esp_err_t esp_wifi_connect();
esp_err_t esp_wifi_disconnect();
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *);
esp_err_t esp_wifi_get_protocol(int, uint8_t *);
esp_err_t esp_wifi_get_bandwidth(int, wifi_bandwidth_t *);
esp_err_t esp_wifi_get_ps(wifi_ps_type_t *);
esp_err_t esp_wifi_set_band_mode(int);
esp_err_t esp_wifi_set_protocol(int, uint8_t);
esp_err_t esp_wifi_set_bandwidth(int, wifi_bandwidth_t);
esp_err_t esp_wifi_set_ps(wifi_ps_type_t);
esp_err_t esp_wifi_set_channel(int, int);
