// run start, stop and naming
// deliberately thin. it holds the state, calls the card underneath and answers
// questions from above. anything cleverer belongs in the layer that asked

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

#include "gnss.h"
#include "session.h"
#include "storage.h"

static const char *tag = "session";

static char name[SESSION_NAME_MAX];
static int running;
static int paused;
static int card_fault;
static int64_t started_unix;
static int64_t started_us;
static int64_t resumed_us;
static int64_t active_us;
static int64_t ended_us;
static uint32_t records;
static uint32_t trimmed;
static int trim_repeats;
#ifdef CONFIG_HG_SD
static int opened;
#endif
static void (*settle_held)(void);

// A bounded cache keeps the USB Master usable without PSRAM. A collision
// evicts the old entry and keeps the new observation.
enum { REPEAT_SLOTS = 512, REPEAT_MS = 30000, RSSI_GAIN_DB = 6 };
static struct repeat_entry {
    uint8_t address[6];
    uint8_t type;
    uint8_t band;
    int8_t strongest;
    uint8_t valid;
    uint8_t fix;
    uint32_t last_ms;
} repeats[REPEAT_SLOTS];

int session_keep_record(const hg_record_t *r, int have_fix, int64_t capture_us)
{
    if (!trim_repeats)
        return 1;

    uint32_t key = 2166136261u;
    for (size_t i = 0; i < sizeof r->bssid; ++i)
        key = (key ^ r->bssid[i]) * 16777619u;
    key = (key ^ r->type) * 16777619u;
    key = (key ^ r->band) * 16777619u;
    struct repeat_entry *entry = &repeats[key % REPEAT_SLOTS];
    uint32_t now_ms = (uint32_t)(capture_us / 1000);
    int same = entry->valid && entry->type == r->type && entry->band == r->band &&
               memcmp(entry->address, r->bssid, sizeof entry->address) == 0;
    if (same && !(have_fix && !entry->fix) &&
        (int)r->rssi - entry->strongest < RSSI_GAIN_DB &&
        now_ms - entry->last_ms < REPEAT_MS) {
        ++trimmed;
        return 0;
    }

    if (!same) {
        memcpy(entry->address, r->bssid, sizeof entry->address);
        entry->type = r->type;
        entry->band = r->band;
        entry->strongest = r->rssi;
        entry->fix = 0;
        entry->valid = 1;
    }
    if (r->rssi > entry->strongest)
        entry->strongest = r->rssi;
    if (have_fix)
        entry->fix = 1;
    entry->last_ms = now_ms;
    return 1;
}

// Stopping and pausing settle held rows under the same lock.
static SemaphoreHandle_t gate;

esp_err_t session_init(void)
{
    if (gate == NULL)
        gate = xSemaphoreCreateRecursiveMutex();
    return gate != NULL ? ESP_OK : ESP_ERR_NO_MEM;
}

void session_hold(void)
{
    xSemaphoreTakeRecursive(gate, portMAX_DELAY);
}

void session_release(void)
{
    xSemaphoreGiveRecursive(gate);
}

esp_err_t session_start(const char *want, int wardriving)
{
    session_hold();

    if (running) {
        session_release();
        return ESP_ERR_INVALID_STATE;
    }

#ifdef CONFIG_HG_SD
    if (!storage_ready()) {
        session_release();
        return ESP_ERR_NOT_FOUND;
    }
#endif

    memset(name, 0, sizeof name);

    if (want != NULL)
        strncpy(name, want, sizeof name - 1);

    if (name[0] == '\0')
        strcpy(name, "run");

    running = 1;
    paused = 0;
    card_fault = 0;
    records = 0;
    trimmed = 0;
    trim_repeats = wardriving != 0;
    if (trim_repeats)
        memset(repeats, 0, sizeof repeats);
    started_us = esp_timer_get_time();
    resumed_us = started_us;
    active_us = 0;
    ended_us = 0;

    // zero here means the receiver had no date yet when the run began. the file
    // still gets a unique name, storage falls back to uptime for that
    started_unix = gnss_unix();

    // the file is not opened here. it opens on the first row, by which time the
    // receiver has usually given us a date and the name can carry it
#ifdef CONFIG_HG_SD
    opened = 0;
#endif

    ESP_LOGI(tag, "run %s started", name);

    session_release();
    return ESP_OK;
}

void session_set_start(int64_t boot_unix)
{
    if (boot_unix <= 0 || started_unix > 0)
        return;

    started_unix = boot_unix + started_us / 1000000;
}

static void freeze_clock(void)
{
    if (!paused)
        active_us += esp_timer_get_time() - resumed_us;
    paused = 1;
}

void session_check_storage(void)
{
#ifdef CONFIG_HG_SD
    if (running && opened && !card_fault && !storage_open_now()) {
        card_fault = 1;
        freeze_clock();
        ESP_LOGE(tag, "run %s paused after a card error", name);
    }
#endif
}

int session_ensure_file(void)
{
    if (!session_running())
        return 0;

#ifdef CONFIG_HG_SD
    if (!opened) {
        opened = 1;
        storage_open(name, started_unix);
    }
    session_check_storage();
#endif

    return session_running();
}

esp_err_t session_pause(void)
{
    session_hold();
    if (!session_running()) {
        session_release();
        return ESP_ERR_INVALID_STATE;
    }
    if (settle_held != NULL)
        settle_held();
    freeze_clock();
    session_release();
    return ESP_OK;
}

esp_err_t session_resume(void)
{
    session_hold();
    if (!running || !paused || card_fault) {
        session_release();
        return ESP_ERR_INVALID_STATE;
    }
    resumed_us = esp_timer_get_time();
    paused = 0;
    session_release();
    return ESP_OK;
}

void session_on_stop(void (*settle)(void))
{
    settle_held = settle;
}

void session_stop(void)
{
    session_hold();

    if (!running) {
        session_release();
        return;
    }

    // held rows belong to this run, so they go in before the file closes
    if (settle_held != NULL)
        settle_held();

    freeze_clock();
    ended_us = esp_timer_get_time();
    storage_close();
    running = 0;
    paused = 0;
#ifdef CONFIG_HG_SD
    opened = 0;
#endif

    ESP_LOGI(tag, "run %s stopped after %lu records",
             name, (unsigned long)records);

    session_release();
}

int session_running(void)
{
    return running && !paused;
}

void session_record(void)
{
    if (session_running())
        records++;
}

void session_state(session_info *out)
{
    // the web task asks for this while the collect task can be starting or
    // stopping a run, and a start memsets the name
    session_hold();

    memset(out, 0, sizeof *out);

    strncpy(out->name, name, sizeof out->name - 1);
    out->running = running;
    out->paused = paused;
    out->card_fault = card_fault;
    out->trim_repeats = trim_repeats;
    out->trimmed = trimmed;
#ifdef CONFIG_HG_SD
    out->on_card = running && storage_open_now();
#endif
    out->started_unix = started_unix;
    out->records = records;

    int64_t elapsed = active_us;
    int64_t now = esp_timer_get_time();
    if (session_running())
        elapsed += now - resumed_us;
    out->seconds = (uint32_t)(elapsed / 1000000);
    if (running || ended_us > 0)
        out->elapsed_seconds = (uint32_t)(((running ? now : ended_us) - started_us) / 1000000);

    session_release();
}
