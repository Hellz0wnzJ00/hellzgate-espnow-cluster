// SPDX-License-Identifier: GPL-3.0-only
#ifndef HG_SENSE_PROTOCOL_H
#define HG_SENSE_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HG_SENSE_WIRE_SIZE 32
#define HG_SENSE_COMMAND_WIRE_SIZE 16
#define HG_SENSE_STALE_MS 3000u
enum { HG_SENSE_UNKNOWN, HG_SENSE_CONNECTING, HG_SENSE_CALIBRATING,
       HG_SENSE_IDLE, HG_SENSE_MOTION, HG_SENSE_FAULT };
enum { HG_CONTROL_NONE, HG_CONTROL_PENDING, HG_CONTROL_APPLIED,
       HG_CONTROL_CALIBRATING, HG_CONTROL_REJECTED, HG_CONTROL_FAILED, HG_CONTROL_TIMEOUT };
enum { HG_CONTROL_THRESHOLD=1, HG_CONTROL_RECALIBRATE=2 };
typedef struct {
    uint32_t revision, request, boot;
    uint16_t value; // threshold on the same 0..10000 scale; zero for recalibration
    uint8_t action;
} hg_sense_command;
typedef struct {
    hg_sense_command command;
    uint32_t created_ms, sent_ms;
    uint8_t status;
} hg_sense_control;
typedef struct {
    uint32_t revision, sequence, uptime_ms;
    uint16_t score, threshold, accepted_pps, occupancy; // score/threshold/occupancy: 0..10000
    uint8_t state;
    int8_t rssi;
    uint8_t channel;
    uint32_t control_request;
    uint8_t control_status;
} hg_sense_sample;
typedef struct {
    hg_sense_sample sample;
    uint32_t boot, received_ms;
    uint8_t seen;
} hg_sense_peer;
int hg_sense_command_encode(uint8_t *wire, size_t size, const hg_sense_command *command);
int hg_sense_command_decode(hg_sense_command *command, const uint8_t *wire, size_t size);
const char *hg_sense_control_name(uint8_t status);
int hg_sense_encode(uint8_t *wire, size_t size, const hg_sense_sample *s);
int hg_sense_decode(hg_sense_sample *s, const uint8_t *wire, size_t size);
int hg_sense_accept(hg_sense_peer *peer, const hg_sense_sample *s,
                    uint32_t boot, uint32_t now_ms, uint32_t wanted_revision);
int hg_sense_fresh(const hg_sense_peer *peer, uint32_t now_ms, uint32_t wanted_revision);
int hg_sense_ready(uint8_t state);
const char *hg_sense_state_name(uint8_t state);
#ifdef __cplusplus
}
#endif
#endif
