// SPDX-License-Identifier: GPL-3.0-only
#ifndef HG_SENSE_H
#define HG_SENSE_H
#include "sense_protocol.h"
#ifdef __cplusplus
extern "C" {
#endif
// Node lifecycle is owned exclusively by the radio task.
int sense_node_start(uint32_t revision);
void sense_node_loop(void);
// Returns zero while shutdown/disconnection is still settling. Do not scan yet.
int sense_node_stop(void);
void sense_node_snapshot(hg_sense_sample *out);
// Master receive callback writes; HTTP reads coherent snapshots.
void sense_master_receive(uint8_t id, uint32_t boot, const uint8_t *wire, size_t size);
void sense_master_snapshot(uint8_t id, hg_sense_peer *out);
void sense_master_invalidate(uint8_t id);
void sense_node_command(const hg_sense_command *command);
int sense_master_request(uint8_t id, uint32_t boot, uint8_t action, uint16_t value);
int sense_master_next_command(uint8_t *id, hg_sense_command *command);
void sense_master_control_snapshot(uint8_t id, hg_sense_control *out);
int transport_send_sense(const hg_sense_sample *sample);
#ifdef __cplusplus
}
#endif
#endif
