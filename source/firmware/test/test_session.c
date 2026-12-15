#include <assert.h>
#include <stdio.h>

#include "session.h"
#include "storage.h"

int64_t hg_test_now_us;
int hg_test_verbose;
static int mounted;
static int file_open;
static int fail_open;
static int settles;

int64_t gnss_unix(void) { return 0; }
int storage_ready(void) { return mounted; }
int storage_open_now(void) { return file_open; }
void storage_close(void) { file_open = 0; }

esp_err_t storage_open(const char *name, int64_t started_unix)
{
    (void)name;
    (void)started_unix;
    file_open = !fail_open;
    return file_open ? ESP_OK : ESP_FAIL;
}

static void settle(void) { ++settles; }

int main(void)
{
    session_info run;
    assert(session_init() == ESP_OK);
    session_on_stop(settle);
    session_state(&run);
    assert(!run.running && !run.paused && run.seconds == 0);
#ifdef CONFIG_HG_SD
    assert(session_start("missing", 0) == ESP_ERR_NOT_FOUND);
    mounted = 1;
#endif

    hg_test_now_us = 1000000;
    assert(session_start("drive", 1) == ESP_OK);
    assert(session_start("duplicate", 0) == ESP_ERR_INVALID_STATE);
    hg_record_t observation = {.bssid = {1}, .type = HG_TYPE_AP, .rssi = -70};
    assert(session_ensure_file());
    assert(session_keep_record(&observation, 0, hg_test_now_us));
    assert(!session_keep_record(&observation, 0, 2000000));
    assert(session_keep_record(&observation, 1, 3000000));
    observation.rssi = -63;
    assert(session_keep_record(&observation, 1, 4000000));
    assert(!session_keep_record(&observation, 1, 33000000));
    assert(session_keep_record(&observation, 1, 34000000));
    session_record();

    hg_test_now_us = 40000000;
    assert(session_pause() == ESP_OK && settles == 1);
    hg_test_now_us = 45000000;
    session_state(&run);
    assert(run.running && run.paused && run.trimmed == 2 && run.records == 1);
    assert(!session_running() && !session_ensure_file());
    assert(run.seconds == 39 && run.elapsed_seconds == 44);
    assert(session_resume() == ESP_OK);
    hg_test_now_us = 49000000;
    session_stop();
    session_state(&run);
    assert(!run.running && !run.paused && run.seconds == 43 && run.elapsed_seconds == 48);
    assert(session_resume() == ESP_ERR_INVALID_STATE);

    assert(session_start("survey", 0) == ESP_OK);
    assert(session_keep_record(&observation, 1, hg_test_now_us));
    assert(session_keep_record(&observation, 1, hg_test_now_us));
    assert(session_ensure_file());
#ifdef CONFIG_HG_SD
    file_open = 0;
    session_check_storage();
    session_state(&run);
    assert(run.card_fault && run.paused && !run.on_card);
    assert(session_resume() == ESP_ERR_INVALID_STATE);
    session_stop();
    assert(session_start("bad card", 0) == ESP_OK);
    fail_open = 1;
    assert(!session_ensure_file());
    session_state(&run);
    assert(run.card_fault && run.paused && !run.on_card);
#endif
    session_stop();
    puts("Session passed idle boot, preset, repeat trimming, pause, resume and timer checks");
    return 0;
}
