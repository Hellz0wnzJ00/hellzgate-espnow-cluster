#include "sense_config.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int available=1;static const char *ssid="HellzGate-Test",*password="fixture-password";
int nvs_open(const char *name,int mode,int *h){assert(!strcmp(name,"hgsense"));(void)mode;*h=1;return available?0:1;}
int nvs_get_str(int h,const char *key,char *out,size_t *size){(void)h;const char *s=!strcmp(key,"ssid")?ssid:password;size_t n=strlen(s)+1;if(n>*size)return 1;memcpy(out,s,n);*size=n;return 0;}
void nvs_close(int h){(void)h;}
int main(void){hg_sense_wifi c;assert(sense_config_load(&c));assert(!strcmp(c.ssid,ssid));
ssid="12345678901234567890123456789012";assert(sense_config_load(&c));assert(strlen(c.ssid)==32);
ssid="123456789012345678901234567890123";assert(!sense_config_load(&c));assert(!c.ssid[0]&&!c.password[0]);
ssid="HellzGate";password="short";assert(!sense_config_load(&c));password="has\nnewline";assert(!sense_config_load(&c));
password="fixture-password";ssid="";assert(!sense_config_load(&c));ssid="name\n";assert(!sense_config_load(&c));
ssid="HellzGate";available=0;assert(!sense_config_load(&c));memset(&c,'a',sizeof c);assert(!sense_config_valid(&c));
puts("Sense config: NVS provisioning, 32-byte SSID, empty/long/control-character inputs and missing settings passed");}
