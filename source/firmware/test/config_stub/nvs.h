#pragma once
#include <stddef.h>
#define ESP_OK 0
#define NVS_READONLY 0
typedef int nvs_handle_t;
int nvs_open(const char *,int,nvs_handle_t *);
int nvs_get_str(nvs_handle_t,const char *,char *,size_t *);
void nvs_close(nvs_handle_t);
