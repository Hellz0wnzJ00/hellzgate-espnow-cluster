#include "sense.h"
#include "scan_mode.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int hg_test_verbose=0;int64_t hg_test_now_us=1000000;
static hg_scan_mode mode={.mode=HG_SCAN_SENSE,.revision=17};
hg_scan_mode scan_mode_wanted(void){return mode;}
int main(void){
    hg_sense_sample s={.revision=17,.sequence=1,.threshold=900,.state=HG_SENSE_IDLE,.rssi=-40,.channel=1};
    uint8_t wire[HG_SENSE_WIRE_SIZE],id;hg_sense_command cmd;hg_sense_control control;
    assert(hg_sense_encode(wire,sizeof wire,&s));sense_master_receive(19,99,wire,sizeof wire);
    assert(!sense_master_request(20,99,HG_CONTROL_THRESHOLD,1000));
    assert(sense_master_request(19,99,HG_CONTROL_THRESHOLD,1000));
    assert(sense_master_next_command(&id,&cmd)&&id==19&&cmd.boot==99);
    assert(!sense_master_next_command(&id,&cmd));
    hg_test_now_us+=300000;assert(sense_master_next_command(&id,&cmd));
    s.sequence++;s.control_request=cmd.request;s.control_status=HG_CONTROL_APPLIED;assert(hg_sense_encode(wire,sizeof wire,&s));sense_master_receive(19,99,wire,sizeof wire);
    sense_master_control_snapshot(19,&control);assert(control.status==HG_CONTROL_APPLIED);
    assert(sense_master_request(19,99,HG_CONTROL_RECALIBRATE,0));assert(sense_master_next_command(&id,&cmd));
    s.sequence++;s.control_request=cmd.request;s.control_status=HG_CONTROL_CALIBRATING;assert(hg_sense_encode(wire,sizeof wire,&s));sense_master_receive(19,99,wire,sizeof wire);
    sense_master_control_snapshot(19,&control);assert(control.status==HG_CONTROL_CALIBRATING);
    hg_test_now_us+=181000000;sense_master_control_snapshot(19,&control);assert(control.status==HG_CONTROL_TIMEOUT);
    s.sequence++;s.control_status=HG_CONTROL_APPLIED;assert(hg_sense_encode(wire,sizeof wire,&s));sense_master_receive(19,99,wire,sizeof wire);
    assert(sense_master_request(19,99,HG_CONTROL_THRESHOLD,1500));mode.revision++;
    sense_master_control_snapshot(19,&control);assert(control.status==HG_CONTROL_REJECTED);
    mode.revision=17;assert(sense_master_request(19,99,HG_CONTROL_THRESHOLD,1500));sense_master_invalidate(19);
    sense_master_control_snapshot(19,&control);assert(control.status==HG_CONTROL_FAILED);
    puts("Sense controls: slot 20, target boot, retry interval, node ACK, calibration timeout, mode change and reboot invalidation passed");
}
