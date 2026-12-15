// SPDX-License-Identifier: GPL-3.0-only
#include "sense_protocol.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
int main(void) {
    uint8_t wire[HG_SENSE_WIRE_SIZE];
    hg_sense_sample s={.revision=17,.sequence=1,.uptime_ms=100,.score=8200,
        .threshold=5000,.accepted_pps=100,.occupancy=9000,.state=HG_SENSE_MOTION,.rssi=-52,.channel=1}, d;
    assert(hg_sense_encode(wire,sizeof wire,&s));
    assert(wire[0]==17 && wire[4]==1 && wire[12]==(8200&255));
    assert(hg_sense_decode(&d,wire,sizeof wire));
    assert(d.score==8200 && d.rssi==-52 && d.state==HG_SENSE_MOTION);
    assert(!hg_sense_decode(&d,wire,sizeof wire-1));
    wire[23]=1; assert(!hg_sense_decode(&d,wire,sizeof wire)); wire[23]=0;
    wire[20]=99; assert(!hg_sense_decode(&d,wire,sizeof wire));
    assert(hg_sense_encode(wire,sizeof wire,&s));
    wire[12]=0xff; wire[13]=0xff; assert(!hg_sense_decode(&d,wire,sizeof wire));
    s.state=HG_SENSE_CALIBRATING; assert(!hg_sense_ready(s.state));
    assert(!hg_sense_ready(HG_SENSE_UNKNOWN) && !hg_sense_ready(HG_SENSE_FAULT));
    assert(hg_sense_ready(HG_SENSE_IDLE) && hg_sense_ready(HG_SENSE_MOTION));
    hg_sense_peer peer={0};
    assert(!hg_sense_fresh(&peer,0,17));
    assert(!hg_sense_accept(&peer,&s,1,1000,18)); // old mode revision
    assert(hg_sense_accept(&peer,&s,1,1000,17));
    assert(!hg_sense_accept(&peer,&s,1,2000,17)); // duplicate cannot refresh age
    assert(peer.received_ms==1000);
    assert(hg_sense_fresh(&peer,3999,17));
    assert(!hg_sense_fresh(&peer,4000,17));
    assert(!hg_sense_fresh(&peer,1100,18));
    s.sequence=4; assert(hg_sense_accept(&peer,&s,1,2000,17));
    s.sequence=3; assert(!hg_sense_accept(&peer,&s,1,2100,17)); // reordered packet
    s.sequence=1; assert(hg_sense_accept(&peer,&s,2,2200,17)); // node restart
    peer.sample.sequence=0xffffffffu; s.sequence=1;
    assert(hg_sense_accept(&peer,&s,2,2300,17)); // counter wrap
    peer.received_ms=0xfffffff0u;
    assert(hg_sense_fresh(&peer,20,17)); // monotonic-ms wrap
    assert(!hg_sense_fresh(&peer,4000,17));
    s.score=10001; assert(!hg_sense_encode(wire,sizeof wire,&s));
    s.score=500;s.control_request=33;s.control_status=HG_CONTROL_APPLIED;
    assert(hg_sense_encode(wire,sizeof wire,&s));assert(hg_sense_decode(&d,wire,sizeof wire));assert(d.control_request==33&&d.control_status==HG_CONTROL_APPLIED);
    s.control_status=HG_CONTROL_PENDING;assert(!hg_sense_encode(wire,sizeof wire,&s));
    hg_sense_command c={.revision=7,.request=55,.boot=9,.value=950,.action=HG_CONTROL_THRESHOLD},copy;
    uint8_t command[HG_SENSE_COMMAND_WIRE_SIZE];assert(hg_sense_command_encode(command,sizeof command,&c));assert(hg_sense_command_decode(&copy,command,sizeof command));assert(copy.value==950&&copy.request==55);
    command[15]=1;assert(!hg_sense_command_decode(&copy,command,sizeof command));
    c.value=0;assert(!hg_sense_command_encode(command,sizeof command,&c));c.action=HG_CONTROL_RECALIBRATE;assert(hg_sense_command_encode(command,sizeof command,&c));
    puts("sense protocol: malformed, ordering, revision, restart and staleness checks passed");
    return 0;
}
