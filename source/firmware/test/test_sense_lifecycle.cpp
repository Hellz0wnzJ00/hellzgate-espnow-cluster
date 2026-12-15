// Exercise the actual node integration; radio/SDK observations are simulated.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "sense.h"
#include "sense_config.h"
int sense_config_load(hg_sense_wifi *c) { std::strcpy(c->ssid,"fixture-sense");std::strcpy(c->password,"fixture-password");return 1; }
#include "esp_wifi.h"
#include "espectre_sdk.h"
int hg_test_verbose=0;
int64_t hg_test_now_us=100;
namespace espectre {
bool test_setup_ok=true, test_radio_ready=true, test_fault=false;
int test_setups=0, test_shutdowns=0, test_calibrations=0, test_thresholds=0, test_calibration_result=-1;
Snapshot test_snapshot;
Diagnostics test_diagnostics;
}
using namespace espectre;
static bool connected=false, connect_ok=true, disconnect_settles=true, restore_ok=true;
static bool prepare_ok=true;
static uint8_t active_protocol=15;
static bool bandwidth_prepared=false, power_prepared=false;
static int connects=0, disconnects=0, restored=0;
esp_err_t esp_wifi_set_config(int, const wifi_config_t *c) {
    assert(!connected && active_protocol==7 && bandwidth_prepared && power_prepared);
    assert(std::strcmp((const char *)c->sta.ssid,"fixture-sense")==0);
    assert(c->sta.threshold.authmode==WIFI_AUTH_WPA2_PSK); return ESP_OK;
}
esp_err_t esp_wifi_connect() { connects++; return connect_ok?ESP_OK:ESP_FAIL; }
esp_err_t esp_wifi_disconnect() { disconnects++; if(disconnect_settles)connected=false; return ESP_OK; }
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t *a) { a->rssi=-47; a->primary=1; return connected?ESP_OK:ESP_ERR_WIFI_NOT_CONNECT; }
esp_err_t esp_wifi_get_protocol(int,uint8_t *p) { *p=active_protocol; return ESP_OK; }
esp_err_t esp_wifi_get_bandwidth(int,wifi_bandwidth_t *p) { *p=WIFI_BW20; return ESP_OK; }
esp_err_t esp_wifi_get_ps(wifi_ps_type_t *p) { *p=WIFI_PS_NONE; return ESP_OK; }
esp_err_t esp_wifi_set_band_mode(int) { return ESP_OK; }
esp_err_t esp_wifi_set_protocol(int,uint8_t p) {
    assert(!connected && (p==7 || p==15));
    if (p==7 && !prepare_ok) return ESP_FAIL;
    active_protocol=p; return ESP_OK;
}
esp_err_t esp_wifi_set_bandwidth(int,wifi_bandwidth_t) { assert(!connected); bandwidth_prepared=true; return ESP_OK; }
esp_err_t esp_wifi_set_ps(wifi_ps_type_t) { assert(!connected); power_prepared=true; return ESP_OK; }
esp_err_t esp_wifi_set_channel(int,int) { if(!restore_ok)return ESP_FAIL; restored++; return ESP_OK; }
static hg_sense_sample read() { sense_node_loop(); hg_sense_sample s; sense_node_snapshot(&s); return s; }
int main() {
    assert(sense_node_start(3));
    assert(read().state==HG_SENSE_CONNECTING);
    connected=true;
    test_snapshot.calibrating=true;
    test_snapshot.movement_metric=.9f;
    auto s=read(); assert(s.state==HG_SENSE_CALIBRATING && s.score==0);
    test_snapshot.calibrating=false;
    assert(read().state==HG_SENSE_UNKNOWN);
    test_snapshot.ready_to_publish=true;
    test_snapshot.motion_state=MotionState::MOTION;
    s=read(); assert(s.state==HG_SENSE_MOTION && s.score==9000 && s.rssi==-47);
    hg_sense_command command{3,101,7,2500,HG_CONTROL_THRESHOLD};
    sense_node_command(&command);s=read();assert(s.control_request==101&&s.control_status==HG_CONTROL_APPLIED&&s.threshold==2500);
    sense_node_command(&command);read();assert(test_thresholds==1); // retry must not repeat
    command.request=100;command.value=8000;sense_node_command(&command);read();assert(test_thresholds==1);
    command.request=102;command.action=HG_CONTROL_RECALIBRATE;command.value=0;
    sense_node_command(&command);s=read();assert(s.control_status==HG_CONTROL_CALIBRATING&&s.state==HG_SENSE_CALIBRATING);
    sense_node_command(&command);read();assert(test_calibrations==1);
    test_calibration_result=1;s=read();assert(s.control_status==HG_CONTROL_APPLIED);
    command.request=103;sense_node_command(&command);read();test_calibration_result=0;s=read();assert(s.control_status==HG_CONTROL_FAILED);
    test_snapshot.ready_to_publish=false;
    command.request=104;sense_node_command(&command);s=read();assert(s.control_status==HG_CONTROL_REJECTED);
    s=read(); assert(s.state==HG_SENSE_UNKNOWN && s.score==0);
    connected=false; hg_test_now_us+=11000000;
    test_radio_ready=false; int before=connects;
    read(); assert(connects==before);
    test_radio_ready=true; read(); assert(connects==before+1);
    connected=true; test_fault=true;
    assert(read().state==HG_SENSE_FAULT);
    // Receiving data/readiness later must not silently erase a real fault.
    test_fault=false; test_snapshot.ready_to_publish=true;
    assert(read().state==HG_SENSE_FAULT);
    // No channel changes until SDK traffic and station disconnection settle.
    test_radio_ready=false; assert(!sense_node_stop() && restored==0);
    test_radio_ready=true; disconnect_settles=false;
    assert(!sense_node_stop() && disconnects==1 && restored==0);
    connected=false; restore_ok=false;
    assert(!sense_node_stop() && restored==0);
    restore_ok=true; assert(sense_node_stop() && restored==1);
    assert(active_protocol==15); // Survey's original protocol was restored
    assert(sense_node_stop() && restored==1); // idempotent
    // Repeated starts recover cleanly after setup and association failures.
    test_fault=false; disconnect_settles=true; test_setup_ok=false;
    assert(!sense_node_start(4)); assert(read().state==HG_SENSE_FAULT);
    test_setup_ok=true; connect_ok=false;
    assert(!sense_node_start(4)); assert(read().state==HG_SENSE_FAULT);
    connect_ok=true; assert(sense_node_start(4));
    connected=true; test_snapshot.ready_to_publish=true;
    test_snapshot.motion_state=MotionState::IDLE;
    s=read(); assert(s.revision==4 && s.state==HG_SENSE_IDLE);
    assert(sense_node_stop());
    before=connects; prepare_ok=false;
    assert(!sense_node_start(5)); assert(read().state==HG_SENSE_FAULT);
    assert(connects==before && active_protocol==15); // never associate after setup failure
    prepare_ok=true; assert(sense_node_stop());
    assert(sense_node_start(6)); connected=true;
    assert(read().state==HG_SENSE_IDLE); assert(sense_node_stop());
    puts("sense lifecycle: pre-association radio policy, failure gating, fault retention, readiness, shutdown and restart passed");
}
