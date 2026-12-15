// local page and json for the master
// the unit brings up its own access point, so there is no router to configure
// and nothing here ever reaches the internet. join the network, open the page,
// look at the counts and start or stop a run

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "web.h"
#include "unique_tracker.h"

static const char *tag = "web";

#ifdef CONFIG_HG_WEB

#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "csv.h"
#include "fan.h"
#include "gnss.h"
#include "session.h"
#include "storage.h"
#include "transport.h"
#include "scan_mode.h"
#include "sense.h"
#include "sense_config.h"
static hg_sense_wifi sense_network;

// Status buffer includes per-node data and spare capacity. Overflow returns an error.
#define JSON_MAX (1536 + HG_MAX_NODES * 640)

// a buffer that knows when it is full. printf into a fixed array and the tail
// just disappears, and half a json document still parses as far as it goes
typedef struct {
    char  *buf;
    size_t size;
    size_t n;
    int    over;
} sink;

static void put(sink *s, const char *fmt, ...)
{
    if (s->over)
        return;

    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(s->buf + s->n, s->size - s->n, fmt, ap);
    va_end(ap);

    if (n < 0 || (size_t)n >= s->size - s->n) {
        s->over = 1;
        return;
    }

    s->n += (size_t)n;
}

// a run name is whatever someone typed, so a quote or a backslash in it would
// break the document open. control characters go as well, they are not worth
// spelling out properly for a label
static void put_str(sink *s, const char *in)
{
    put(s, "\"");

    for (; in != NULL && *in != '\0'; in++) {
        if (*in == '"' || *in == '\\')
            put(s, "\\%c", *in);
        else if ((unsigned char)*in >= 0x20)
            put(s, "%c", *in);
    }

    put(s, "\"");
}

static const char *state_name(hg_node_state st)
{
    if (st == HG_NODE_UP)
        return "up";
    return "down";
}

static void put_node(sink *s, int *first, const char *link,
                     uint8_t id, const hg_node_info *n)
{
    if (n->state == HG_NODE_UNSEEN)
        return;

    // overflow keeps the meaning it always had, both kinds added together, so
    // anything already reading it sees no change. the two parts sit beside it
    put(s, "%s{\"id\":%u,\"link\":\"%s\",\"state\":\"%s\","
           "\"records\":%lu,\"frames\":%lu,\"lost\":%lu,\"dupes\":%lu,"
           "\"overflow\":%lu,\"master_full\":%lu,\"node_overflow\":%lu,"
           "\"wrong_id\":%lu,\"reframes\":%lu,"
           "\"downs\":%lu,\"restarts\":%lu,\"last_seen_ms\":%lu",
        *first ? "" : ",", (unsigned)id, link, state_name(n->state),
        (unsigned long)n->records, (unsigned long)n->frames,
        (unsigned long)n->frames_lost, (unsigned long)n->dupes,
        (unsigned long)(n->inbox_full + n->node_overflow),
        (unsigned long)n->inbox_full, (unsigned long)n->node_overflow,
        (unsigned long)n->wrong_id, (unsigned long)n->reframes,
        (unsigned long)n->downs, (unsigned long)n->restarts,
        (unsigned long)n->last_seen_ms);

    hg_scan_mode mode = scan_mode_node(id);
    hg_scan_mode want = scan_mode_wanted();
    put(s, ",\"scan_mode\":%u,\"scan_applied\":%d}", mode.mode,
        n->state == HG_NODE_UP && mode.revision == want.revision && mode.mode == want.mode);
    *first = 0;
}

// Collect status in one response. Subsystems are read sequentially, so this
// is not an atomic snapshot of every counter at one instant.
static void build_status(sink *s)
{
    session_info run;
    session_state(&run);

    gnss_fix g;
    gnss_read(&g);

    char path[STORAGE_PATH_MAX];
    uint32_t rows, saved, errors;
    uint64_t free_bytes;
    storage_stats(path, sizeof path, &rows, &saved, &errors, &free_bytes);

    char when[24];
    csv_time(when, sizeof when, csv_now());

    put(s, "{\"firmware\":");
    put_str(s, esp_app_get_description()->version);
    put(s, ",\"protocol\":\"%04x\",\"uptime_s\":%lld,\"time\":\"%s\",\"hotspot\":%d,\"fan\":%d,",
        HG_ESPNOW_PROTO_VERSION,
        (long long)(esp_timer_get_time() / 1000000), when,
        web_ap_on(), fan_on());

    hg_scan_mode mode = scan_mode_wanted();
    put(s, "\"scan_mode\":%u,", mode.mode);

    put(s, "\"session\":{\"name\":");
    put_str(s, run.name);
    put(s, ",\"running\":%d,\"paused\":%d,\"card_fault\":%d,\"on_card\":%d,"
           "\"preset\":\"%s\",\"trimmed\":%lu,\"seconds\":%lu,\"elapsed_seconds\":%lu,\"records\":%lu},",
        run.running, run.paused, run.card_fault, run.on_card,
        run.trim_repeats ? "wardriving" : "survey", (unsigned long)run.trimmed,
        (unsigned long)run.seconds, (unsigned long)run.elapsed_seconds, (unsigned long)run.records);

    put(s, "\"gnss\":{\"fix\":%d", g.have_fix);
    if (g.have_fix)
        put(s, ",\"lat\":%.6f,\"lon\":%.6f,\"alt_m\":%.1f,\"accuracy_m\":%.1f",
            g.lat, g.lon, g.alt_m, g.accuracy_m);
    put(s, ",\"sats\":%u,\"quality\":%u,\"age_ms\":%lld},",
        (unsigned)g.sats, (unsigned)g.quality, (long long)g.age_ms);

    put(s, "\"card\":{\"mounted\":%d,\"file\":", storage_ready());
    if (path[0] != '\0')
        put_str(s, path);
    else
        put(s, "null");
    put(s, ",\"rows\":%lu,\"saved\":%lu,\"errors\":%lu,\"free_mb\":%llu},",
        (unsigned long)rows, (unsigned long)saved, (unsigned long)errors,
        (unsigned long long)(free_bytes >> 20));

    tally_counts snapshot;
    unique_status status;
    unique_tracker_snapshot(&snapshot, &status);
    const tally_counts *counts = &snapshot;
    put(s, "\"unique_tracker\":{\"backend\":\"%s\",\"pending\":%lu,"
           "\"dropped\":%lu,\"errors\":%lu,\"high_water\":%lu,\"incomplete\":%d},",
        status.sd ? "ram+sd" : "ram",
        (unsigned long)status.pending, (unsigned long)status.dropped,
        (unsigned long)status.errors, (unsigned long)status.high_water, status.incomplete);
    put(s, "\"counts\":{\"scope\":\"since_boot\",\"total\":%lu,\"unique\":%lu,\"identifiable\":%lu,"
           "\"ap\":%lu,\"ble\":%lu,\"client\":%lu,"
           "\"g2_4\":%lu,\"g5\":%lu,"
           "\"bad_crc\":%lu,\"bad_field\":%lu,\"table_full\":%lu},",
        (unsigned long)counts->total,
        (unsigned long)counts->unique,
        (unsigned long)counts->identifiable_unique,
        (unsigned long)counts->unique_type[HG_TYPE_AP],
        (unsigned long)counts->unique_type[HG_TYPE_BLE],
        (unsigned long)counts->unique_type[HG_TYPE_CLIENT],
        (unsigned long)counts->unique_band[HG_BAND_2G4],
        (unsigned long)counts->unique_band[HG_BAND_5G],
        (unsigned long)counts->bad_crc,
        (unsigned long)counts->bad_field,
        (unsigned long)counts->table_full);

    int first = 1;
    put(s, "\"controls\":true,\"max_node_slots\":%u,\"sense_band\":\"2.4 GHz\",\"nodes\":[",
        (unsigned)HG_MAX_NODES);

    for (uint8_t i = 0; i < HG_MAX_NODES; i++)
        put_node(s, &first, "espnow", i, transport_node(i));


    put(s, "]}");
}

static esp_err_t status_get(httpd_req_t *req)
{
    char *buf = malloc(JSON_MAX);
    if (buf == NULL) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
        return ESP_FAIL;
    }

    sink s = { .buf = buf, .size = JSON_MAX };
    build_status(&s);

    if (s.over) {
        ESP_LOGE(tag, "status did not fit in %d bytes", JSON_MAX);
        free(buf);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "status too long");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, buf, (ssize_t)s.n);
    free(buf);
    return ESP_OK;
}

// what comes back from a form field is percent encoded, so a run called north
// loop would arrive as north%20loop and end up in the filename that way
static int undo_percent(char *s)
{
    char *out = s;

    for (; *s != '\0'; s++) {
        if (*s == '+') {
            *out++ = ' ';
        } else if (*s == '%' && s[1] != '\0' && s[2] != '\0') {
            char hex[3] = { s[1], s[2], '\0' };
            if (!isxdigit((unsigned char)hex[0]) || !isxdigit((unsigned char)hex[1]))
                return 0;
            long v = strtol(hex, NULL, 16);
            if (v == 0)
                return 0;
            *out++ = (char)v;
            s += 2;
        } else {
            *out++ = *s;
        }
    }

    *out = '\0';
    return 1;
}

static int valid_run_name(const char *name)
{
    size_t length = strlen(name);
    if (length >= SESSION_NAME_MAX)
        return 0;
    for (size_t i = 0; i < length;) {
        size_t bytes = csv_utf8_sequence(name + i, length - i);
        if (bytes == 0 || (unsigned char)name[i] < 0x20 || name[i] == 0x7f)
            return 0;
        i += bytes;
    }
    return 1;
}

static int control_client(httpd_req_t *req)
{
    char client[8];
    return httpd_req_get_hdr_value_str(req, "X-HellzGate-Client", client, sizeof client) == ESP_OK &&
           strcmp(client, "1") == 0;
}

static esp_err_t start_post(httpd_req_t *req)
{
    if (!control_client(req))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Client header required");
    if (scan_mode_wanted().mode==HG_SCAN_SENSE) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Return to Survey before starting a recording.");
        return ESP_FAIL;
    }
    char query[128], name[SESSION_NAME_MAX * 3] = "", preset[16] = "";

    esp_err_t query_result = httpd_req_get_url_query_str(req, query, sizeof query);
    if (query_result == ESP_ERR_HTTPD_RESULT_TRUNC)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Query too long");
    if (query_result == ESP_OK) {
        esp_err_t name_result = httpd_query_key_value(query, "name", name, sizeof name);
        if (name_result == ESP_ERR_HTTPD_RESULT_TRUNC ||
            (name_result == ESP_OK && (!undo_percent(name) || !valid_run_name(name))))
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Use a valid UTF-8 name of up to 23 bytes");
        esp_err_t err = httpd_query_key_value(query, "preset", preset, sizeof preset);
        if (err == ESP_ERR_HTTPD_RESULT_TRUNC ||
            (err == ESP_OK && strcmp(preset, "survey") && strcmp(preset, "wardriving")))
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Choose survey or wardriving");
    }

    esp_err_t err = session_start(name, strcmp(preset, "wardriving") == 0);
    if (err == ESP_ERR_NOT_FOUND)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "A mounted SD card is required");
    if (err != ESP_OK)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Stop the current recording first");

    return status_get(req);
}

static esp_err_t stop_post(httpd_req_t *req)
{
    if (!control_client(req))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Client header required");
    session_stop();
    return status_get(req);
}

static esp_err_t pause_post(httpd_req_t *req)
{
    if (!control_client(req))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Client header required");

    char query[16], action[8];
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "action", action, sizeof action) != ESP_OK ||
        (strcmp(action, "pause") && strcmp(action, "resume")))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Choose pause or resume");

    esp_err_t err = strcmp(action, "pause") == 0 ? session_pause() : session_resume();
    if (err != ESP_OK)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Recording state prevents this action");
    return status_get(req);
}

#ifdef CONFIG_HG_SD
static esp_err_t download_csv(httpd_req_t *req)
{
    char query[STORAGE_PATH_MAX + 8], filename[STORAGE_PATH_MAX];
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "file", filename, sizeof filename) != ESP_OK)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Specify a CSV filename");

    FILE *file;
    esp_err_t err = storage_open_export(filename, &file);
    if (err == ESP_ERR_INVALID_STATE)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Stop recording to export this file");
    if (err != ESP_OK)
        return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "CSV unavailable");

    char attachment[STORAGE_PATH_MAX + 32];
    snprintf(attachment, sizeof attachment, "attachment; filename=\"%s\"", filename);
    httpd_resp_set_type(req, "text/csv; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Disposition", attachment);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    char chunk[1024];
    for (;;) {
        storage_hold();
        size_t count = fread(chunk, 1, sizeof chunk, file);
        int failed = ferror(file);
        storage_release();
        if (failed) {
            err = ESP_FAIL;
            break;
        }
        err = httpd_resp_send_chunk(req, chunk, (ssize_t)count);
        if (count == 0 || err != ESP_OK)
            break;
    }
    storage_hold();
    fclose(file);
    storage_release();
    return err;
}
#endif

// one page, no build step and nothing fetched from anywhere. it polls the same
// json endpoint anything else would use, so if the page works the endpoint does
static const char page[] =
"<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>HellzGate | Survey</title><style>body{font:15px system-ui,sans-serif;margin:0;padding:16px;background:#111;color:#eee}h1{font-size:18px;margin:0 0 12px}section{background:#1c1c1c;border-radius:8px;padding:12px;margin-bottom:12px}h2{font-size:13px;text-transform:uppercase;color:#888;margin:0 0 8px}div.r{display:flex;justify-content:space-between;padding:2px 0}span.v{font-variant-numeric:tabular-nums}button{font:inherit;padding:8px 16px;margin-right:8px;border:0;border-radius:6px;background:#ba1726;color:#fff}a{color:#ff6875}nav{display:flex;gap:24px;margin:14px 0 22px}button.s{background:#d54;color:#fff}button:disabled{opacity:.5;cursor:not-allowed}.mode-controls{display:flex;align-items:center;gap:12px;flex-wrap:wrap;margin:14px 0 4px}.mode-controls button{margin:0}.mode-label{font-size:13px;color:#bbb}.mode-message{font-size:13px;color:#f6b2b9;min-height:1.4em;margin:10px 0 0}[hidden]{display:none!important}input{font:inherit;padding:8px;border:0;border-radius:6px;background:#333;color:#eee;width:9em}</style><h1>HELLZGATE</h1><nav><strong>Survey</strong><a href='/sense'>Sense dashboard</a></nav><p>Start a run to record observations. USB builds stream CSV over serial.</p><section><h2>run</h2><div id=run></div><p><input id=name maxlength=23 aria-label='Run name' placeholder='Run name'> <select id=preset aria-label='Recording preset'><option value=survey>Survey</option><option value=wardriving>Wardriving</option></select> <button id=record-start disabled onclick='go(\"start\")'>Start recording</button><button id=record-pause disabled onclick='go(\"pause\")'>Pause recording</button><button id=record-stop disabled class=s onclick='go(\"stop\")'>Stop recording</button></section><section><h2>board</h2><p><button id=hs onclick='flip(\"hotspot\")'>hotspot</button><button id=fn onclick='flip(\"fan\")'>fan</button><button id=sm disabled onclick='setscan()'>Wi-Fi + BLE</button><span id=scanstate></span></p><div class=mode-controls><span id=mode-label class=mode-label>Connecting...</span><button id=sense-toggle disabled onclick=toggleSense()>Enable Sense</button><a id=sense-open href=/sense hidden>Open Sense dashboard &#8599;</a></div><p id=mode-message class=mode-message role=status aria-live=polite></p></section><section><h2>counts since boot</h2><div id=unique_status></div><div id=counts></div></section><section><h2>position</h2><div id=gnss></div></section><section><h2>card</h2><div id=card></div><a id=download-csv hidden>Download latest CSV</a></section><section><h2>nodes</h2><div id=nodes></div></section><script>function esc(v){let e=document.createElement('span');e.textContent=String(v);return e.innerHTML;}function rows(o){return Object.keys(o).map(k=>'<div class=r><span>'+esc(k)+'</span><span class=v>'+esc(o[k])+'</span></div>').join('')}var scanmode=null,modeBusy=false,statusGeneration=0,statusPolling=false,masterOnline=false,runActive=false,runPaused=false,cardFault=false;\n"
"function controls(){\n"
" var ready=masterOnline&&[0,1,2].includes(scanmode),sensing=ready&&scanmode===2;\n"
" document.getElementById('mode-label').textContent=ready?(sensing?'Sense active':'Survey active'):'Master unavailable';\n"
" var toggle=document.getElementById('sense-toggle');toggle.textContent=modeBusy?'Please wait...':sensing?'Disable Sense':'Enable Sense';toggle.disabled=modeBusy||!ready;\n"
" document.getElementById('sense-open').hidden=!sensing;\n"
" var scan=document.getElementById('sm');scan.textContent=sensing?'Survey scanning paused':scanmode===0?'Wi-Fi Only':'Wi-Fi + BLE';scan.disabled=modeBusy||!ready||sensing;\n"
" var unavailable=modeBusy||!ready||sensing;\n"
" for(var id of ['record-start','name','preset'])document.getElementById(id).disabled=unavailable||runActive;\n"
" document.getElementById('record-stop').disabled=unavailable||!runActive;\n"
" var pause=document.getElementById('record-pause');pause.disabled=unavailable||!runActive||cardFault;pause.textContent=runPaused?'Resume recording':'Pause recording';\n"
" document.getElementById('hs').disabled=unavailable;\n"
" document.getElementById('fn').disabled=modeBusy||!ready;\n"
"}\n"
"function draw(d){runActive=!!d.session.running;runPaused=!!d.session.paused;cardFault=!!d.session.card_fault;document.getElementById('run').innerHTML=rows({firmware:d.firmware||'-',name:d.session.name,state:runActive?(cardFault?'paused - card error':runPaused?'paused':'recording'):'stopped',preset:d.session.preset||'survey',storage:d.session.on_card?'SD card':cardFault?'card error':'serial',active_seconds:d.session.seconds,elapsed_seconds:d.session.elapsed_seconds||0,records:d.session.records,trimmed:d.session.trimmed||0,clock:d.time});document.getElementById('counts').innerHTML=rows(d.counts);let u=d.unique_tracker;document.getElementById('unique_status').textContent=(u.incomplete?'INCOMPLETE - unique counts are a lower bound':u.pending?'Catching up - '+u.pending+' observations pending':'Unique count caught up')+' | '+u.backend+' | dropped '+u.dropped+' | errors '+u.errors;var g=d.gnss;document.getElementById('gnss').innerHTML=rows(g.fix?{latitude:g.lat,longitude:g.lon,altitude:g.alt_m+' m',accuracy:g.accuracy_m+' m',satellites:g.sats,age:g.age_ms+' ms'}:{fix:'searching',satellites:g.sats});document.getElementById('card').innerHTML=rows({mounted:d.card.mounted?'yes':'no',file:d.card.file||'none',rows:d.card.rows,saved:d.card.saved,errors:d.card.errors,free:d.card.free_mb+' mb'});const exportLink=document.getElementById('download-csv');exportLink.hidden=!d.card.file||d.session.on_card;if(!exportLink.hidden)exportLink.href='/api/log.csv?file='+encodeURIComponent(d.card.file.split('/').pop());document.getElementById('nodes').innerHTML=d.nodes.length?d.nodes.map(n=>'<div class=r><span>'+n.link+' '+n.id+' '+n.state+'</span><span class=v>'+n.records+' records, '+n.lost+' lost'+'</span></div>').join(''):'<div class=r><span>nothing has reported yet</span></div>';document.getElementById('hs').className=d.hotspot?'':'s';document.getElementById('fn').className=d.fan?'':'s';scanmode=d.scan_mode;masterOnline=true;controls();var up=d.nodes.filter(n=>n.state=='up'),ok=up.filter(n=>n.scan_applied).length;document.getElementById('scanstate').textContent=up.length?ok+'/'+up.length+' online links applied':'waiting for scanners';}async function tick(){\n"
" if(modeBusy||statusPolling)return;statusPolling=true;var generation=statusGeneration;\n"
" try{var r=await fetch('/api/status',{cache:'no-store',signal:AbortSignal.timeout(2500)});if(!r.ok)throw Error('Status unavailable');var d=await r.json();if(generation===statusGeneration&&!modeBusy)draw(d);}\n"
" catch(e){if(generation===statusGeneration&&!modeBusy){masterOnline=false;controls();document.getElementById('scanstate').textContent='Live status unavailable';}}\n"
" finally{statusPolling=false;}\n"
"}\n"
"async function requestControl(url,senseChange=false){\n"
" if(modeBusy||!masterOnline)return;modeBusy=true;statusGeneration++;controls();\n"
" try{\n"
"  var options={method:'POST',signal:AbortSignal.timeout(6000)};options.headers={'X-HellzGate-Client':'1'};\n"
"  var r=await fetch(url,options);if(!r.ok)throw Error(await r.text());var d=await r.json();\n"
"  if(senseChange){\n"
"   if(!['sense','survey'].includes(d.mode))throw Error('Unrecognized mode response');\n"
"   scanmode=d.mode==='sense'?2:1;masterOnline=true;runActive=false;runPaused=false;cardFault=false;\n"
"   document.getElementById('scanstate').textContent='Waiting for node confirmation';\n"
"   document.getElementById('mode-message').textContent=d.mode==='sense'?'Sense enabled. Keep sensors still while they calibrate.':'Sense disabled. Survey mode is active; recording stays stopped until you press Start recording.';\n"
"  }else{draw(d);document.getElementById('mode-message').textContent='';}\n"
" }catch(e){masterOnline=false;document.getElementById('mode-message').textContent='Could not confirm the change: '+e.message+'. Checking current status...';}\n"
" finally{modeBusy=false;controls();await tick();}\n"
"}\n"
"function toggleSense(){\n"
" if(modeBusy||!masterOnline)return;var enable=scanmode!==2;\n"
" if(enable&&!confirm('Enable Sense? This stops the current Survey recording. Keep sensors still while they calibrate.'))return;\n"
" return requestControl('/api/mode?mode='+(enable?'sense':'survey'),true);\n"
"}\n"
"function setscan(){if(scanmode===2||modeBusy||!masterOnline)return;return requestControl('/api/scan?mode='+(scanmode?'wifi':'mixed'));}\n"
"function flip(what){if(what==='hotspot'&&scanmode===2)return;return requestControl('/api/'+what);}\n"
"function go(what){if(scanmode===2)return;if(what==='pause')return requestControl('/api/pause?action='+(runPaused?'resume':'pause'));if(what==='stop')return requestControl('/api/stop');return requestControl('/api/start?name='+encodeURIComponent(document.getElementById('name').value)+'&preset='+document.getElementById('preset').value);}\n"
"tick();setInterval(tick,2000);</script>";

static esp_err_t page_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static int ap_up;

// the access point and espnow are the same radio. dropping the access point
// leaves the station side alone, so scanning and logging carry on either way
void web_ap_set(int on)
{
    if (on && !sense_config_valid(&sense_network)) return;
    if (!on && scan_mode_wanted().mode==HG_SCAN_SENSE) {
        ESP_LOGW(tag, "return to Survey before disabling the Sense link");
        return;
    }
    esp_err_t err = esp_wifi_set_mode(on ? WIFI_MODE_APSTA : WIFI_MODE_STA);

    if (err != ESP_OK) {
        ESP_LOGE(tag, "could not turn the access point %s, %s",
                 on ? "on" : "off", esp_err_to_name(err));
        return;
    }

    ap_up = on ? 1 : 0;

    if (ap_up)
        ESP_LOGI(tag, "access point %s is up, page at http://192.168.4.1/",
                 sense_network.ssid);
    else
        ESP_LOGI(tag, "access point is off, scanning and logging carry on");
}

int web_ap_on(void)
{
    return ap_up;
}

#if CONFIG_HG_WEB_BUTTON_GPIO >= 0

// held for a moment, not tapped, so a knock does not put the radio up in the
// field. the pin is a strapping pin only while the chip is resetting
static void button_task(void *arg)
{
    (void)arg;

    const int pin = CONFIG_HG_WEB_BUTTON_GPIO;

    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_INPUT);
    gpio_set_pull_mode(pin, GPIO_PULLUP_ONLY);

    int held = 0;

    while (1) {
        if (gpio_get_level(pin) == 0) {
            held++;
            if (held == 6) {
                web_ap_set(!ap_up);
                // wait for the release so one hold is one toggle
                while (gpio_get_level(pin) == 0)
                    vTaskDelay(pdMS_TO_TICKS(50));
                held = 0;
            }
        } else {
            held = 0;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

#endif

static void start_ap(void)
{
    esp_netif_create_default_wifi_ap();

    wifi_config_t cfg = { 0 };
    if (!sense_config_load(&sense_network)) {
        ESP_LOGE(tag,"Sense network is unconfigured. Use the setup helper; hotspot disabled.");
        return;
    }
    memcpy(cfg.ap.ssid,sense_network.ssid,strlen(sense_network.ssid));
    memcpy(cfg.ap.password,sense_network.password,strlen(sense_network.password));
    cfg.ap.ssid_len=(uint8_t)strlen(sense_network.ssid);
    cfg.ap.max_connection=ESP_WIFI_MAX_CONN_NUM;

    // espnow and the access point are the same radio, so they have to sit on
    // the same channel. put the ap anywhere else and the cluster goes deaf
    cfg.ap.channel = CONFIG_HG_ESPNOW_CHANNEL;

    // The beta requires WPA2; never silently fall back to an open network.
    cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;

    // configured either way, brought up only if it is wanted at boot. the
    // config has to go on while the mode allows an access point, so it goes up
    // and comes straight back down when the unit is meant to start quiet
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &cfg));
    ap_up = 1;

    ESP_LOGI(tag, "access point %s on channel %d, %s",
             sense_network.ssid, CONFIG_HG_ESPNOW_CHANNEL,
             cfg.ap.authmode == WIFI_AUTH_OPEN ? "open" : "wpa2");

#if !CONFIG_HG_WEB_AP_AT_BOOT
    web_ap_set(0);
#endif
}

static esp_err_t hotspot_post(httpd_req_t *req)
{
    char query[32];
    char want[8] = "";

    if (httpd_req_get_url_query_str(req, query, sizeof query) == ESP_OK)
        httpd_query_key_value(query, "on", want, sizeof want);

    // no argument flips it, which is what the page's button sends
    web_ap_set(want[0] ? (want[0] == '1') : !web_ap_on());

    return status_get(req);
}

static esp_err_t scan_post(httpd_req_t *req)
{
    char query[32], want[8];
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, "mode", want, sizeof want) != ESP_OK ||
        (strcmp(want, "wifi") != 0 && strcmp(want, "mixed") != 0)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "mode must be wifi or mixed");
        return ESP_FAIL;
    }
    scan_mode_set(strcmp(want, "mixed") == 0 ? HG_SCAN_MIX : HG_SCAN_WIFI);
    return status_get(req);
}

static esp_err_t fan_post(httpd_req_t *req)
{
    char query[32];
    char want[8] = "";

    if (httpd_req_get_url_query_str(req, query, sizeof query) == ESP_OK)
        httpd_query_key_value(query, "on", want, sizeof want);

    fan_set(want[0] ? (want[0] == '1') : !fan_on());

    return status_get(req);
}

static esp_err_t sense_get(httpd_req_t *req)
{
    char *json=malloc(JSON_MAX);
    if (!json) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No memory");
    sink out={ .buf=json, .size=JSON_MAX };
    hg_scan_mode want=scan_mode_wanted();
    uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
    put(&out, "{\"firmware\":");
    put_str(&out, esp_app_get_description()->version);
    put(&out, ",\"protocol\":\"%04x\",\"mode\":\"%s\",\"revision\":%lu,\"controls\":true,\"max_node_slots\":%u,\"sense_band\":\"2.4 GHz\",\"nodes\":[",
        HG_ESPNOW_PROTO_VERSION, want.mode==HG_SCAN_SENSE ? "sense" : "survey",
        (unsigned long)want.revision, (unsigned)HG_MAX_NODES);
    int first=1;
    for (uint8_t id=0; id<HG_MAX_NODES; id++) {
        const hg_node_info *n=transport_node(id);
        if (n->state==HG_NODE_UNSEEN) continue;
        hg_sense_peer peer; sense_master_snapshot(id, &peer);
        hg_scan_mode applied=scan_mode_node(id);
        int fresh=want.mode==HG_SCAN_SENSE && n->state==HG_NODE_UP &&
            peer.boot==n->boot_id && hg_sense_fresh(&peer, now, want.revision);
        int ready=fresh && hg_sense_ready(peer.sample.state);
        const char *state=n->state!=HG_NODE_UP ? "offline" : want.mode!=HG_SCAN_SENSE ? "survey" : !fresh ? "waiting" : hg_sense_state_name(peer.sample.state);
        put(&out, "%s{\"id\":%u,\"state\":\"%s\",\"ready\":%s,\"mode_applied\":%s,\"score\":",
            first ? "" : ",", id, state, ready ? "true" : "false",
            n->state==HG_NODE_UP && applied.mode==want.mode && applied.revision==want.revision ? "true" : "false");
        if (ready) put(&out, "%.4f", peer.sample.score/10000.0); else put(&out, "null");
        put(&out, ",\"threshold\":");
        if (fresh) put(&out, "%.4f", peer.sample.threshold/10000.0); else put(&out, "null");
        put(&out, ",\"accepted_pps\":%u,\"occupancy\":%.4f,\"rssi\":%d,\"channel\":%u,\"age_ms\":",
            fresh ? peer.sample.accepted_pps : 0, fresh ? peer.sample.occupancy/10000.0 : 0,
            fresh ? peer.sample.rssi : -128, fresh ? peer.sample.channel : 0);
        if (peer.seen) put(&out, "%lu", (unsigned long)(now-peer.received_ms)); else put(&out, "null");
        hg_sense_control control;sense_master_control_snapshot(id,&control);
        put(&out, ",\"boot\":%lu,\"control\":{\"request\":%lu,\"status\":\"%s\",\"action\":%u,\"value\":%u}}",
            (unsigned long)n->boot_id,(unsigned long)control.command.request,hg_sense_control_name(control.status),control.command.action,control.command.value);
        first=0;
    }
    put(&out, "]}");
    esp_err_t err;
    if (out.over) err=httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Status too large");
    else {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        err=httpd_resp_send(req, json, out.n);
    }
    free(json); return err;
}

static esp_err_t mode_post(httpd_req_t *req)
{
    char query[32], value[16];
    if (!control_client(req))
        return httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Client header required");
    if (httpd_req_get_url_query_str(req, query, sizeof query)!=ESP_OK ||
        httpd_query_key_value(query, "mode", value, sizeof value)!=ESP_OK ||
        (strcmp(value, "sense")!=0 && strcmp(value, "survey")!=0))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Choose survey or sense");
    int sensing=strcmp(value, "sense")==0;
    hg_scan_mode prior=scan_mode_wanted();
    if (sensing && !web_ap_on())
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Enable the hotspot first");
    if (sensing && prior.mode!=HG_SCAN_SENSE) {
        session_stop();
        scan_mode_set(HG_SCAN_SENSE);
    } else if (!sensing && prior.mode==HG_SCAN_SENSE) {
        scan_mode_set(HG_SCAN_MIX);
        // A new Survey session starts only with the existing Start control.
    }
    return sense_get(req);
}

static int parse_control_number(const char *query,const char *key,unsigned long maximum,unsigned long *out) {
    char text[16];
    if(httpd_query_key_value(query,key,text,sizeof text)!=ESP_OK || !text[0]) return 0;
    unsigned long n=0;
    for(const char *p=text;*p;p++) {
        if(*p<'0'||*p>'9')return 0;
        unsigned long digit=(unsigned long)(*p-'0');
        if(digit>maximum || n>(maximum-digit)/10)return 0;
        n=n*10+digit;
    }
    *out=n;return 1;
}
static esp_err_t sense_control_post(httpd_req_t *req) {
    char client[8],query[128],action[20];unsigned long id,boot,value=0;
    if(httpd_req_get_hdr_value_str(req,"X-HellzGate-Client",client,sizeof client)!=ESP_OK || strcmp(client,"1"))
        return httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Client header required");
    if(httpd_req_get_url_query_str(req,query,sizeof query)!=ESP_OK ||
       !parse_control_number(query,"id",HG_MAX_NODES-1,&id) ||
       !parse_control_number(query,"boot",UINT32_MAX,&boot) ||
       httpd_query_key_value(query,"action",action,sizeof action)!=ESP_OK)
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid sensor request");
    uint8_t kind;
    if(!strcmp(action,"threshold")) {
        kind=HG_CONTROL_THRESHOLD;
        if(!parse_control_number(query,"value",10000,&value)||!value)
            return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid sensitivity");
    } else if(!strcmp(action,"recalibrate")) kind=HG_CONTROL_RECALIBRATE;
    else return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Unknown sensor action");
    const hg_node_info *node=transport_node((uint8_t)id);
    hg_scan_mode mode=scan_mode_wanted(),applied=scan_mode_node((uint8_t)id);
    if(node->state!=HG_NODE_UP || node->boot_id!=boot || mode.mode!=HG_SCAN_SENSE ||
       applied.mode!=mode.mode || applied.revision!=mode.revision ||
       !sense_master_request((uint8_t)id,(uint32_t)boot,kind,(uint16_t)value))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Sensor unavailable, calibrating or already handling a request");
    return sense_get(req);
}

static esp_err_t sense_page_get(httpd_req_t *req)
{
    extern const char begin[] asm("_binary_sense_page_html_start");
    extern const char end[] asm("_binary_sense_page_html_end");
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, begin, end-begin-1);
}

esp_err_t web_start(void)
{

    start_ap();

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();

    // the default 4096 is not enough. stopping a run settles the held rows and
    // writes them from this task, and that path goes down through fatfs and the
    // sd driver, which are deep
    cfg.stack_size = 8192;
    cfg.lru_purge_enable = true;
    static const httpd_uri_t uris[] = {
        { .uri = "/",            .method = HTTP_GET,  .handler = page_get },
        { .uri = "/api/status",  .method = HTTP_GET,  .handler = status_get },
        { .uri = "/api/start",   .method = HTTP_POST, .handler = start_post },
        { .uri = "/api/stop",    .method = HTTP_POST, .handler = stop_post },
        { .uri = "/api/pause",   .method = HTTP_POST, .handler = pause_post },
        { .uri = "/api/hotspot", .method = HTTP_POST, .handler = hotspot_post },
        { .uri = "/api/scan",    .method = HTTP_POST, .handler = scan_post },
        { .uri = "/api/fan",     .method = HTTP_POST, .handler = fan_post },
        { .uri = "/sense",       .method = HTTP_GET, .handler = sense_page_get },
        { .uri = "/api/sense/control", .method = HTTP_POST, .handler = sense_control_post },
        { .uri = "/api/sense",   .method = HTTP_GET, .handler = sense_get },
        { .uri = "/api/mode",    .method = HTTP_POST, .handler = mode_post },
#ifdef CONFIG_HG_SD
        { .uri = "/api/log.csv", .method = HTTP_GET,  .handler = download_csv },
#endif
    };

    cfg.max_uri_handlers = sizeof uris / sizeof uris[0];
    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(tag, "the server would not start, %s", esp_err_to_name(err));
        return err;
    }

    for (size_t i = 0; i < sizeof uris / sizeof uris[0]; i++) {
        err = httpd_register_uri_handler(server, &uris[i]);
        if (err != ESP_OK) {
            httpd_stop(server);
            return err;
        }
    }

#if CONFIG_HG_WEB_BUTTON_GPIO >= 0
    xTaskCreate(button_task, "webbtn", 2560, NULL, 3, NULL);
    ESP_LOGI(tag, "hold the button on gpio%d for about a third of a second to turn the access point on or off",
             CONFIG_HG_WEB_BUTTON_GPIO);
#endif

    ESP_LOGI(tag, "page is at http://192.168.4.1/ and the json at /api/status");
    return ESP_OK;
}

#else

esp_err_t web_start(void)
{

    ESP_LOGI(tag, "not built in");
    return ESP_ERR_NOT_SUPPORTED;
}

void web_ap_set(int on) { (void)on; }
int web_ap_on(void)     { return 0; }

#endif
