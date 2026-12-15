// Lifecycle test double. The production node links the unmodified pinned SDK.
#pragma once
#include <cstdint>
namespace espectre {
enum class WifiBandPolicy { BAND_2G };
enum class TrafficGeneratorMode { WIFI_RAW };
enum class CsiCapturePolicy { LLTF };
enum class MotionState { IDLE, MOTION };
struct Config {
    uint32_t device_id;
    WifiBandPolicy wifi_band_policy;
    TrafficGeneratorMode traffic_generator_mode;
    CsiCapturePolicy csi_capture_policy;
    int csi_target_pps, evaluation_interval_ms;
    bool persist_runtime_overrides, wifi_scan_results_managed_externally;
};
struct Snapshot { bool calibrating=false, ready_to_publish=false; float movement_metric=0, threshold=.6f; MotionState motion_state=MotionState::IDLE; };
struct Diagnostics { struct { uint32_t window_slots=100, occupancy_slots=95; uint64_t accepted_total=0; } csi; };
using RuntimeSnapshot=Snapshot;
class IRuntimeListener { public: virtual ~IRuntimeListener()=default; virtual void on_runtime_fault(const char *) {} virtual void on_calibration_finished(const RuntimeSnapshot &,bool) {} };
extern bool test_setup_ok, test_radio_ready, test_fault;
extern int test_setups, test_shutdowns, test_calibrations, test_thresholds, test_calibration_result;
extern Snapshot test_snapshot;
extern Diagnostics test_diagnostics;
inline Config make_runtime_sensing_config_from_kconfig() { return {}; }
inline uint32_t derive_runtime_device_id() { return 1; }
class RuntimeFrontendController {
    IRuntimeListener *listener_=nullptr;
public:
    bool set_config(const Config &) { return true; }
    bool setup(IRuntimeListener *l) { listener_=l; test_setups++; return test_setup_ok; }
    void shutdown() { test_shutdowns++; listener_=nullptr; }
    void loop() { if (test_fault && listener_) listener_->on_runtime_fault("fixture");
        if(test_calibration_result>=0 && listener_){test_snapshot.calibrating=false;listener_->on_calibration_finished(test_snapshot,test_calibration_result);test_calibration_result=-1;}}
    bool is_calibrating() const { return test_snapshot.calibrating; }
    bool set_threshold(float value) {test_thresholds++;test_snapshot.threshold=value;return true;}
    bool trigger_recalibration() {test_calibrations++;test_snapshot.calibrating=true;return true;}
    bool traffic_allows_radio_work() const { return test_radio_ready; }
    bool wifi_scan_allowed() const { return test_radio_ready; }
    void hold_pending_traffic_restart(bool) {}
    const Snapshot &snapshot() const { return test_snapshot; }
    Diagnostics diagnostics() const { return test_diagnostics; }
};
}
