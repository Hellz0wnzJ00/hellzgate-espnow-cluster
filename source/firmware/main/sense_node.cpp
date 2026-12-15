// SPDX-License-Identifier: GPL-3.0-only
#include "sdkconfig.h"
#include "sense.h"
#ifdef CONFIG_HG_ROLE_NODE
#include "espectre_sdk.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "sense_config.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
class Listener final : public espectre::IRuntimeListener {
public:
    int calibration_result=-1;
    void on_calibration_finished(const espectre::RuntimeSnapshot &, bool success) override { calibration_result=success?1:0; }
    bool fault=false;
    bool reported=false;
    char reason[160]{};
    void on_runtime_fault(const char *message) override {
        if (fault) return; // retain the first cause, not a later consequence
        std::strncpy(reason, message ? message : "Unknown runtime fault", sizeof reason-1);
        reason[sizeof reason-1]='\0';
        fault=true;
    }
    void report() {
        if (fault && !reported) {
            ESP_LOGE("hg_sense", "Sense runtime fault: %s", reason);
            reported=true;
        }
    }
};
Listener listener;
espectre::RuntimeFrontendController runtime;
hg_sense_sample current{};
bool running=false;
bool dirty=false, stopping=false, disconnect_requested=false;
uint8_t survey_protocol=0;
wifi_bandwidth_t survey_bandwidth=WIFI_BW20;
wifi_ps_type_t survey_power_save=WIFI_PS_NONE;
uint32_t sequence=0;
portMUX_TYPE command_lock=portMUX_INITIALIZER_UNLOCKED;
hg_sense_command queued{};
bool command_waiting=false;
uint32_t received_revision=0, received_request=0;
int64_t last_connect=0, last_rate=0;
uint64_t last_accepted=0;
uint16_t quantize(float value) {
    if (!std::isfinite(value)) return 0;
    return (uint16_t)std::lround(std::clamp(value, 0.0f, 1.0f)*10000.0f);
}
}

extern "C" void sense_node_command(const hg_sense_command *command) {
    uint8_t wire[HG_SENSE_COMMAND_WIRE_SIZE];
    if (!hg_sense_command_encode(wire,sizeof wire,command)) return;
    portENTER_CRITICAL_SAFE(&command_lock);
    if (received_revision!=command->revision || !received_request ||
        (int32_t)(command->request-received_request)>0) {
        queued=*command;command_waiting=true;
        received_revision=command->revision;received_request=command->request;
    }
    portEXIT_CRITICAL_SAFE(&command_lock);
}
extern "C" int sense_node_start(uint32_t revision) {
    if (running) return 1;
    if (!sense_node_stop()) return 0;
    current={}; current.revision=revision; current.rssi=INT8_MIN;
    current.state=HG_SENSE_CONNECTING;
    listener.fault=false; listener.reported=false; listener.reason[0]='\0';
    listener.calibration_result=-1;
    portENTER_CRITICAL_SAFE(&command_lock);
    command_waiting=false;received_revision=revision;received_request=0;
    portEXIT_CRITICAL_SAFE(&command_lock);
    last_rate=last_connect=0; last_accepted=0;
    hg_sense_wifi network{};
    if (!sense_config_load(&network)) { current.state=HG_SENSE_FAULT; return 0; }
    // Survey parks on 2.4 GHz before handing the radio to Sense.
    if (esp_wifi_get_protocol(WIFI_IF_STA, &survey_protocol)!=ESP_OK ||
        esp_wifi_get_bandwidth(WIFI_IF_STA, &survey_bandwidth)!=ESP_OK ||
        esp_wifi_get_ps(&survey_power_save)!=ESP_OK) {
        current.state=HG_SENSE_FAULT; return 0;
    }
    dirty=true; stopping=false; disconnect_requested=false;
    // Survey already started the station before the SDK registered handlers.
    // Pin the SDK's 2.4 GHz HT20 policy while disconnected, before association.
    // Applying it at GOT_IP can disconnect the newly joined station and make
    // the SDK start CSI against an association that is being torn down.
    if (esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY)!=ESP_OK ||
        esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N)!=ESP_OK ||
        esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW20)!=ESP_OK ||
        esp_wifi_set_ps(WIFI_PS_NONE)!=ESP_OK) {
        ESP_LOGE("hg_sense", "Cannot prepare Sense radio before association");
        current.state=HG_SENSE_FAULT; return 0;
    }
    auto config=espectre::make_runtime_sensing_config_from_kconfig();
    config.device_id=espectre::derive_runtime_device_id();
    config.wifi_band_policy=espectre::WifiBandPolicy::BAND_2G;
    config.traffic_generator_mode=espectre::TrafficGeneratorMode::WIFI_RAW;
    config.csi_capture_policy=espectre::CsiCapturePolicy::LLTF;
    config.csi_target_pps=100;
    config.evaluation_interval_ms=250;
    config.persist_runtime_overrides=false;
    config.wifi_scan_results_managed_externally=true;
    if (!runtime.set_config(config) || !runtime.setup(&listener)) {
        listener.report();
        runtime.shutdown(); current.state=HG_SENSE_FAULT; return 0;
    }
    wifi_config_t wifi{};
    std::memcpy(wifi.sta.ssid, network.ssid, std::strlen(network.ssid));
    std::strncpy((char *)wifi.sta.password, network.password, sizeof wifi.sta.password-1);
    wifi.sta.channel=CONFIG_HG_ESPNOW_CHANNEL;
    wifi.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    wifi.sta.scan_method=WIFI_FAST_SCAN;
    if (esp_wifi_set_config(WIFI_IF_STA, &wifi) != ESP_OK || esp_wifi_connect() != ESP_OK) {
        runtime.shutdown(); current.state=HG_SENSE_FAULT; return 0;
    }
    running=true; last_connect=esp_timer_get_time();
    return 1;
}
extern "C" void sense_node_loop(void) {
    if (!running) return;
    runtime.loop();
    listener.report(); // owner task logs once; callback only copies bounded text
    auto now=esp_timer_get_time();
    wifi_ap_record_t ap{};
    bool connected=esp_wifi_sta_get_ap_info(&ap)==ESP_OK;
    // Only the owner task reconnects, and never while traffic is using the radio.
    if (!connected && now-last_connect > 10000000 && runtime.traffic_allows_radio_work()) {
        runtime.hold_pending_traffic_restart(true);
        esp_wifi_connect();
        runtime.hold_pending_traffic_restart(false);
        last_connect=now;
    }
    if (current.control_status==HG_CONTROL_CALIBRATING && listener.calibration_result>=0) {
        current.control_status=listener.calibration_result ? HG_CONTROL_APPLIED : HG_CONTROL_FAILED;
    }
    if (listener.fault && current.control_status==HG_CONTROL_CALIBRATING)
        current.control_status=HG_CONTROL_FAILED;
    hg_sense_command command{}; bool pending=false;
    portENTER_CRITICAL_SAFE(&command_lock);
    if (command_waiting) { command=queued;command_waiting=false;pending=true; }
    portEXIT_CRITICAL_SAFE(&command_lock);
    if (pending && command.revision==current.revision) {
        bool available=connected && !listener.fault && !runtime.is_calibrating() && runtime.snapshot().ready_to_publish;
        current.control_request=command.request;current.control_status=HG_CONTROL_REJECTED;
        if (available && command.action==HG_CONTROL_THRESHOLD && runtime.set_threshold(command.value/10000.0f))
            current.control_status=HG_CONTROL_APPLIED;
        else if (available && command.action==HG_CONTROL_RECALIBRATE) {
            listener.calibration_result=-1;
            if (runtime.trigger_recalibration()) current.control_status=HG_CONTROL_CALIBRATING;
        }
    }
    const auto &s=runtime.snapshot();
    auto d=runtime.diagnostics();
    current.state=listener.fault ? HG_SENSE_FAULT :
        !connected ? HG_SENSE_CONNECTING : s.calibrating ? HG_SENSE_CALIBRATING :
        !s.ready_to_publish ? HG_SENSE_UNKNOWN :
        s.motion_state==espectre::MotionState::MOTION ? HG_SENSE_MOTION : HG_SENSE_IDLE;
    current.score=hg_sense_ready(current.state) ? quantize(s.movement_metric) : 0;
    current.threshold=quantize(s.threshold);
    current.rssi=connected ? ap.rssi : INT8_MIN;
    current.channel=connected ? ap.primary : 0;
    current.occupancy=d.csi.window_slots ?
        (uint16_t)std::min<uint32_t>(10000, d.csi.occupancy_slots*10000/d.csi.window_slots) : 0;
    if (last_rate && now-last_rate >= 1000000) {
        uint64_t count=d.csi.accepted_total >= last_accepted ? d.csi.accepted_total-last_accepted : 0;
        current.accepted_pps=(uint16_t)std::min<uint64_t>(1000, count*1000000/(now-last_rate));
        last_rate=now; last_accepted=d.csi.accepted_total;
    } else if (!last_rate) { last_rate=now; last_accepted=d.csi.accepted_total; }
}
extern "C" void sense_node_snapshot(hg_sense_sample *out) {
    current.uptime_ms=(uint32_t)(esp_timer_get_time()/1000);
    if (++sequence==0) ++sequence;
    current.sequence=sequence;
    *out=current;
}
extern "C" int sense_node_stop(void) {
    if (!dirty) return 1;
    if (!stopping) {
        runtime.shutdown();
        running=false;
        stopping=true;
    }
    current.state=HG_SENSE_UNKNOWN;
    runtime.loop(); // reap any traffic worker that outlived shutdown
    if (!runtime.wifi_scan_allowed()) return 0;
    if (!disconnect_requested) {
        esp_err_t err=esp_wifi_disconnect();
        if (err!=ESP_OK && err!=ESP_ERR_WIFI_NOT_CONNECT) return 0;
        disconnect_requested=true;
    }
    wifi_ap_record_t ap{};
    if (esp_wifi_sta_get_ap_info(&ap)==ESP_OK) return 0;
    if (esp_wifi_set_band_mode(WIFI_BAND_MODE_2G_ONLY)!=ESP_OK ||
        esp_wifi_set_protocol(WIFI_IF_STA, survey_protocol)!=ESP_OK ||
        esp_wifi_set_bandwidth(WIFI_IF_STA, survey_bandwidth)!=ESP_OK ||
        esp_wifi_set_ps(survey_power_save)!=ESP_OK ||
        esp_wifi_set_channel(CONFIG_HG_ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE)!=ESP_OK)
        return 0;
    dirty=false; stopping=false;
    return 1;
}
#endif
