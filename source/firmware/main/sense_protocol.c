// SPDX-License-Identifier: GPL-3.0-only
#include "sense_protocol.h"
#include <string.h>
static uint16_t get16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return get16(p) | ((uint32_t)get16(p + 2) << 16); }
static void put16(uint8_t *p, uint16_t n) { p[0] = n; p[1] = n >> 8; }
static void put32(uint8_t *p, uint32_t n) { put16(p, n); put16(p + 2, n >> 16); }
static int valid(const hg_sense_sample *s) {
    return s && s->revision && s->sequence && s->score <= 10000 &&
        s->threshold <= 10000 && s->occupancy <= 10000 && s->accepted_pps <= 1000 &&
        s->state <= HG_SENSE_FAULT && s->channel <= 14 && s->rssi <= 0 &&
        ((!s->control_request && s->control_status==HG_CONTROL_NONE) ||
         (s->control_request && s->control_status>=HG_CONTROL_APPLIED && s->control_status<=HG_CONTROL_FAILED));
}
int hg_sense_encode(uint8_t *w, size_t n, const hg_sense_sample *s) {
    if (!w || n != HG_SENSE_WIRE_SIZE || !valid(s)) return 0;
    put32(w, s->revision); put32(w+4, s->sequence); put32(w+8, s->uptime_ms);
    put16(w+12, s->score); put16(w+14, s->threshold);
    put16(w+16, s->accepted_pps); put16(w+18, s->occupancy);
    w[20] = s->state; w[21] = (uint8_t)s->rssi; w[22] = s->channel; w[23] = 0;
    put32(w+24,s->control_request); w[28]=s->control_status; w[29]=w[30]=w[31]=0;
    return 1;
}
int hg_sense_decode(hg_sense_sample *s, const uint8_t *w, size_t n) {
    if (!s || !w || n != HG_SENSE_WIRE_SIZE || (w[23] || w[29] || w[30] || w[31])) return 0;
    hg_sense_sample v = { .revision=get32(w), .sequence=get32(w+4), .uptime_ms=get32(w+8),
        .score=get16(w+12), .threshold=get16(w+14), .accepted_pps=get16(w+16),
        .occupancy=get16(w+18), .state=w[20], .rssi=(int8_t)w[21], .channel=w[22], .control_request=get32(w+24), .control_status=w[28] };
    if (!valid(&v)) return 0;
    *s=v;
    return 1;
}
int hg_sense_accept(hg_sense_peer *p, const hg_sense_sample *s,
                    uint32_t boot, uint32_t now, uint32_t wanted) {
    if (!p || !valid(s) || !boot || s->revision != wanted) return 0;
    if (p->seen && p->boot == boot && p->sample.revision == s->revision) {
        uint32_t d = s->sequence - p->sample.sequence;
        if (d == 0 || d >= 0x80000000u) return 0;
    }
    p->sample=*s; p->boot=boot; p->received_ms=now; p->seen=1;
    return 1;
}
int hg_sense_fresh(const hg_sense_peer *p, uint32_t now, uint32_t wanted) {
    return p && p->seen && p->sample.revision == wanted &&
        (uint32_t)(now-p->received_ms) < HG_SENSE_STALE_MS;
}
int hg_sense_ready(uint8_t state) { return state == HG_SENSE_IDLE || state == HG_SENSE_MOTION; }
const char *hg_sense_state_name(uint8_t state) {
    static const char *names[] = {"unknown", "connecting", "calibrating", "idle", "motion", "fault"};
    return state <= HG_SENSE_FAULT ? names[state] : "unknown";
}

static int command_valid(const hg_sense_command *c) {
    return c && c->revision && c->request && c->boot &&
        ((c->action==HG_CONTROL_THRESHOLD && c->value>=1 && c->value<=10000) ||
         (c->action==HG_CONTROL_RECALIBRATE && c->value==0));
}
int hg_sense_command_encode(uint8_t *w,size_t n,const hg_sense_command *c) {
    if (!w || n!=HG_SENSE_COMMAND_WIRE_SIZE || !command_valid(c)) return 0;
    put32(w,c->revision); put32(w+4,c->request); put32(w+8,c->boot);
    put16(w+12,c->value); w[14]=c->action; w[15]=0; return 1;
}
int hg_sense_command_decode(hg_sense_command *c,const uint8_t *w,size_t n) {
    if (!c || !w || n!=HG_SENSE_COMMAND_WIRE_SIZE || w[15]) return 0;
    hg_sense_command v={.revision=get32(w),.request=get32(w+4),.boot=get32(w+8),
        .value=get16(w+12),.action=w[14]};
    if (!command_valid(&v)) return 0;
    *c=v; return 1;
}
const char *hg_sense_control_name(uint8_t status) {
    static const char *names[]={"none","pending","applied","calibrating","rejected","failed","timeout"};
    return status<=HG_CONTROL_TIMEOUT ? names[status] : "unknown";
}
