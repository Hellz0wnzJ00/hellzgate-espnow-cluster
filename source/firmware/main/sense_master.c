// SPDX-License-Identifier: GPL-3.0-only
#include "sense.h"
#include "scan_mode.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include <string.h>
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static hg_sense_peer peers[CONFIG_HG_MAX_NODES];
static hg_sense_control controls[CONFIG_HG_MAX_NODES];
static uint32_t next_request;
static uint8_t next_node;
static void refresh_control(hg_sense_control *c, hg_scan_mode mode, uint32_t now) {
    if (c->status!=HG_CONTROL_PENDING && c->status!=HG_CONTROL_CALIBRATING) return;
    if (mode.mode!=HG_SCAN_SENSE || mode.revision!=c->command.revision) c->status=HG_CONTROL_REJECTED;
    else if ((uint32_t)(now-c->created_ms) > (c->status==HG_CONTROL_PENDING ? 10000u : 180000u)) c->status=HG_CONTROL_TIMEOUT;
}
void sense_master_receive(uint8_t id, uint32_t boot, const uint8_t *wire, size_t size) {
    hg_sense_sample sample;
    hg_scan_mode want=scan_mode_wanted();
    if (id >= CONFIG_HG_MAX_NODES || want.mode != HG_SCAN_SENSE ||
        !hg_sense_decode(&sample, wire, size)) return;
    uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
    portENTER_CRITICAL_SAFE(&lock);
    if (hg_sense_accept(&peers[id], &sample, boot, now, want.revision)) {
        hg_sense_control *c=&controls[id];
        if (sample.control_request && sample.control_request==c->command.request &&
            boot==c->command.boot && sample.revision==c->command.revision)
            c->status=sample.control_status;
    }
    portEXIT_CRITICAL_SAFE(&lock);
}
void sense_master_snapshot(uint8_t id, hg_sense_peer *out) {
    memset(out, 0, sizeof *out);
    if (id >= CONFIG_HG_MAX_NODES) return;
    portENTER_CRITICAL_SAFE(&lock);
    *out=peers[id];
    portEXIT_CRITICAL_SAFE(&lock);
}
void sense_master_invalidate(uint8_t id) {
    if (id >= CONFIG_HG_MAX_NODES) return;
    portENTER_CRITICAL_SAFE(&lock);
    memset(&peers[id], 0, sizeof peers[id]);
    if (controls[id].status==HG_CONTROL_PENDING || controls[id].status==HG_CONTROL_CALIBRATING)
        controls[id].status=HG_CONTROL_FAILED;
    portEXIT_CRITICAL_SAFE(&lock);
}

int sense_master_request(uint8_t id,uint32_t boot,uint8_t action,uint16_t value) {
    if (id>=CONFIG_HG_MAX_NODES) return 0;
    hg_scan_mode mode=scan_mode_wanted();
    uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
    hg_sense_command command={.revision=mode.revision,.request=1,.boot=boot,.action=action,.value=value};
    uint8_t wire[HG_SENSE_COMMAND_WIRE_SIZE];
    if (mode.mode!=HG_SCAN_SENSE || !hg_sense_command_encode(wire,sizeof wire,&command)) return 0;
    portENTER_CRITICAL_SAFE(&lock);
    hg_sense_control *c=&controls[id];
    refresh_control(c,mode,now);
    int ok=peers[id].boot==boot && hg_sense_fresh(&peers[id],now,mode.revision) &&
        hg_sense_ready(peers[id].sample.state) && c->status!=HG_CONTROL_PENDING && c->status!=HG_CONTROL_CALIBRATING;
    if (ok) {
        if (!next_request) next_request=esp_random()|1u;
        if (++next_request==0) ++next_request;
        command.request=next_request;
        *c=(hg_sense_control){.command=command,.created_ms=now,.sent_ms=now-300u,.status=HG_CONTROL_PENDING};
    }
    portEXIT_CRITICAL_SAFE(&lock); return ok;
}
int sense_master_next_command(uint8_t *id,hg_sense_command *out) {
    hg_scan_mode mode=scan_mode_wanted();
    uint32_t now=(uint32_t)(esp_timer_get_time()/1000); int found=0;
    portENTER_CRITICAL_SAFE(&lock);
    for (unsigned i=0;i<CONFIG_HG_MAX_NODES;i++) {
        uint8_t n=next_node; next_node=(next_node+1)%CONFIG_HG_MAX_NODES;
        hg_sense_control *c=&controls[n];refresh_control(c,mode,now);
        if (c->status==HG_CONTROL_PENDING && (uint32_t)(now-c->sent_ms)>=300u) {
            c->sent_ms=now;*id=n;*out=c->command;found=1;break;
        }
    }
    portEXIT_CRITICAL_SAFE(&lock);return found;
}
void sense_master_control_snapshot(uint8_t id,hg_sense_control *out) {
    memset(out,0,sizeof *out);if(id>=CONFIG_HG_MAX_NODES)return;
    hg_scan_mode mode=scan_mode_wanted();uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
    portENTER_CRITICAL_SAFE(&lock);refresh_control(&controls[id],mode,now);*out=controls[id];portEXIT_CRITICAL_SAFE(&lock);
}
