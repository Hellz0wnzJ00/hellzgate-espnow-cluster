// a run, start to stop
// this owns whether the unit is recording and what the run is called. the card
// is opened and closed underneath it, and the web page and the json endpoint
// drive it from above

#ifndef SESSION_H
#define SESSION_H

#include <stdint.h>

#include "esp_err.h"
#include "hg_record.h"

#define SESSION_NAME_MAX 24

typedef struct {
    char name[SESSION_NAME_MAX];
    int running;
    int paused;
    int card_fault;
    int on_card;
    int trim_repeats;
    uint32_t trimmed;
    int64_t started_unix; // 0 if the run began before the receiver had a date
    uint32_t seconds;
    uint32_t elapsed_seconds;
    uint32_t records;
} session_info;

esp_err_t session_init(void);

// An empty name becomes "run". Finish the active run before starting another.
esp_err_t session_start(const char *name, int wardriving);

void session_stop(void);
esp_err_t session_pause(void);
esp_err_t session_resume(void);
void session_check_storage(void);
// Call under the session lock before queuing or writing an observation.
int session_keep_record(const hg_record_t *record, int have_fix, int64_t capture_us);

// opens the card file if it is not open yet. called on the first row rather
// than at the start of the run, so the filename can carry the real time
int session_ensure_file(void);

// tells the session when the boot happened in real time, once the receiver has
// said. the run's own start is worked out from that, so the filename carries
// when the run actually began and not when the first row happened to land
void session_set_start(int64_t boot_unix);

// called before the file closes so held rows land in the run they were taken
// in. without it they survive the stop and turn up in the next session
void session_on_stop(void (*settle)(void));

// one gate over the whole session, the held rows and the file. the collect task
// and the web task both reach this state, and a start or a stop has to be
// finished before a row can be taken against it. held rows are not protected by
// the storage lock, that one only covers the file
void session_hold(void);
void session_release(void);

int session_running(void);

// one record went into this run. counted here rather than in the csv layer so
// the number matches the run and not the lifetime of the board
void session_record(void);

void session_state(session_info *out);

#endif
