/* Bluemote classic daemon (BTstack 1.8.3): Bluetooth HID device, driven by text commands on a local socket */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "btstack_config.h"
#include "btstack_event.h"
#include "btstack_memory.h"
#include "btstack_run_loop.h"
#include "btstack_util.h"
#include "gap.h"
#include "hci.h"
#include "l2cap.h"
#include "btstack_run_loop_posix.h"
#include "btstack_tlv_posix.h"
#include "btstack_control_iphone.h"
#include "classic/btstack_link_key_db_tlv.h"
#include "classic/hid_device.h"
#include "classic/sdp_server.h"
#include "classic/sdp_util.h"

#ifndef DATA_DIR
#define DATA_DIR "/var/mobile/Library/BluemoteClassic"
#endif
#define SOCKET_PATH "/tmp/BluemoteBLE"
#define QUEUE_SIZE 512
#define PASTE_MAX 65536

const hci_transport_t * hci_transport_iphone_instance(void);
void hci_transport_h4_iphone_set_enforce_wake_device(char *path);
void blekbd_step(const char *text);

void blekbd_step(const char *text){
    printf("[bluemote] %s\n", text);
}

static const uint8_t descriptor[] = {
        /* Report ID 1: Mouse (61 bytes): buttons, X, Y, wheel, pan */
        0x05,0x01, 0x09,0x02, 0xa1,0x01, 0x85,0x01,
        0x09,0x01, 0xa1,0x00,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x03, 0x81,0x02,
        0x95,0x05, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x38,
        0x15,0x81, 0x25,0x7f, 0x75,0x08, 0x95,0x03, 0x81,0x06,
        0x05,0x0c, 0x0a,0x38,0x02, 0x95,0x01, 0x81,0x06,      /* horizontal wheel (AC Pan) */
        0xc0, 0xc0,
        /* Report ID 2: Keyboard (65 bytes) */
        0x05,0x01, 0x09,0x06, 0xa1,0x01, 0x85,0x02,
        0x05,0x07, 0x19,0xe0, 0x29,0xe7, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x08, 0x81,0x02,
        0x95,0x01, 0x75,0x08, 0x81,0x01,
        0x95,0x05, 0x75,0x01, 0x05,0x08, 0x19,0x01, 0x29,0x05, 0x91,0x02,
        0x95,0x01, 0x75,0x03, 0x91,0x01,
        0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65,
        0x05,0x07, 0x19,0x00, 0x29,0x65, 0x81,0x00,
        0xc0,
        /* Report ID 3: Consumer Control (25 bytes) */
        0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,0x03,
        0x15,0x00, 0x26,0xff,0x03, 0x19,0x00, 0x2a,0xff,0x03,
        0x75,0x10, 0x95,0x01, 0x81,0x00,
        0xc0,
};

typedef struct { const char *name; uint16_t usage; } media_name_t;

static const media_name_t media_names[] = {
    { "playpause", 0x00cd }, { "play", 0x00b0 }, { "pause", 0x00b1 },
    { "next", 0x00b5 },      { "prev", 0x00b6 }, { "stop", 0x00b7 },
    { "ffwd", 0x00b3 },      { "rewind", 0x00b4 },
    { "volup", 0x00e9 },     { "voldown", 0x00ea }, { "mute", 0x00e2 },
    { "chup", 0x009c },      { "chdown", 0x009d },
    { "home", 0x0223 },      { "back", 0x0224 },    { "menu", 0x0040 },
    { "select", 0x0041 },    { "ok", 0x0041 },
    { NULL, 0 }
};

static int media_by_name(const char *name, uint16_t *usage) {
    for (int i = 0; media_names[i].name; i++) {
        if (strcasecmp(name, media_names[i].name) == 0) {
            *usage = media_names[i].usage;
            return 1;
        }
    }
    char *end;
    long v = strtol(name, &end, 0);
    if (end != name && v > 0 && v < 0x400) {
        *usage = (uint16_t)v;
        return 1;
    }
    return 0;
}

static int ascii_to_hid(char c, uint8_t *mod, uint8_t *key) {
    *mod = 0;
    if (c >= 'a' && c <= 'z') { *key = 0x04 + (c - 'a'); return 1; }
    if (c >= 'A' && c <= 'Z') { *mod = 0x02; *key = 0x04 + (c - 'A'); return 1; }
    if (c >= '1' && c <= '9') { *key = 0x1e + (c - '1'); return 1; }
    if (c == '0') { *key = 0x27; return 1; }
    switch (c) {
        case '\n': case '\r': *key = 0x28; return 1;
        case 0x1b: *key = 0x29; return 1;
        case 0x08: case 0x7f: *key = 0x2a; return 1;
        case '\t': *key = 0x2b; return 1;
        case ' ':  *key = 0x2c; return 1;
        case '-':  *key = 0x2d; return 1;
        case '_':  *mod = 0x02; *key = 0x2d; return 1;
        case '=':  *key = 0x2e; return 1;
        case '+':  *mod = 0x02; *key = 0x2e; return 1;
        case '[':  *key = 0x2f; return 1;
        case '{':  *mod = 0x02; *key = 0x2f; return 1;
        case ']':  *key = 0x30; return 1;
        case '}':  *mod = 0x02; *key = 0x30; return 1;
        case '\\': *key = 0x31; return 1;
        case '|':  *mod = 0x02; *key = 0x31; return 1;
        case ';':  *key = 0x33; return 1;
        case ':':  *mod = 0x02; *key = 0x33; return 1;
        case '\'': *key = 0x34; return 1;
        case '"':  *mod = 0x02; *key = 0x34; return 1;
        case '`':  *key = 0x35; return 1;
        case '~':  *mod = 0x02; *key = 0x35; return 1;
        case ',':  *key = 0x36; return 1;
        case '<':  *mod = 0x02; *key = 0x36; return 1;
        case '.':  *key = 0x37; return 1;
        case '>':  *mod = 0x02; *key = 0x37; return 1;
        case '/':  *key = 0x38; return 1;
        case '?':  *mod = 0x02; *key = 0x38; return 1;
        case '!':  *mod = 0x02; *key = 0x1e; return 1;
        case '@':  *mod = 0x02; *key = 0x1f; return 1;
        case '#':  *mod = 0x02; *key = 0x20; return 1;
        case '$':  *mod = 0x02; *key = 0x21; return 1;
        case '%':  *mod = 0x02; *key = 0x22; return 1;
        case '^':  *mod = 0x02; *key = 0x23; return 1;
        case '&':  *mod = 0x02; *key = 0x24; return 1;
        case '*':  *mod = 0x02; *key = 0x25; return 1;
        case '(':  *mod = 0x02; *key = 0x26; return 1;
        case ')':  *mod = 0x02; *key = 0x27; return 1;
    }
    return 0;
}

typedef struct { uint8_t id, len, data[8]; uint16_t delay_ms; } report_t;
static report_t queue[QUEUE_SIZE];
static unsigned head, tail;
static int sending;                         /* a send request or delay timer is pending */

static hci_con_handle_t con_handle = HCI_CON_HANDLE_INVALID;
static int ready, pairing, paused, powered;
static int preferred = -1, last_used = -1;  /* le_device_db indices */
static char status_text[96] = "Ready - waiting for TV";
static uint8_t mouse_buttons;
static int ok_mode, ok_held = -1;
static unsigned paste_gap_ms = 15;

static char *paste_buf;
static int paste_len, paste_pos, paste_wanted, paste_got, paste_active;
static int paste_id;                        /* echoed, so the app can drop stale paste status */

static int listen_fd = -1;
static btstack_data_source_t listen_ds, client_ds;
static int client_fd = -1;
static char line[512];
static unsigned line_len;

static uint8_t sdp_record[400];
static btstack_packet_callback_registration_t hci_registration;
static btstack_timer_source_t send_timer, status_timer, pair_timer, power_timer;
static btstack_tlv_posix_t tlv_context;
static hci_transport_config_uart_t config = {
    HCI_TRANSPORT_CONFIG_UART, 0, 0, 1, "/dev/tty.bluetooth", 0
};
static volatile sig_atomic_t stop_requested;

/* ---------------- report queue ---------------- */
static void pump(void){
    if (sending || head == tail || con_handle == HCI_CON_HANDLE_INVALID) return;
    sending = 1;
    hid_device_request_can_send_now_event(con_handle);
}

static void push(uint8_t id, const uint8_t *data, uint8_t len, uint16_t delay_ms){
    if (!ready || head - tail >= QUEUE_SIZE) return;
    report_t *r = &queue[head++ % QUEUE_SIZE];
    r->id = id;
    r->len = len;
    r->delay_ms = delay_ms;
    memcpy(r->data, data, len);
}

static void keyboard(uint8_t mod, uint8_t key, uint16_t delay_ms){
    uint8_t d[8] = { mod, 0, key };
    push(2, d, 8, delay_ms);
}

static void consumer(uint16_t usage, uint16_t delay_ms){
    uint8_t d[2] = { (uint8_t)usage, (uint8_t)(usage >> 8) };
    push(3, d, 2, delay_ms);
}

static int clamp(int v){ return v < -127 ? -127 : v > 127 ? 127 : v; }

static void mouse(uint8_t buttons, int x, int y, int wheel, int pan, uint16_t delay_ms){
    uint8_t d[5] = { buttons, (uint8_t)clamp(x), (uint8_t)clamp(y), (uint8_t)clamp(wheel), (uint8_t)clamp(pan) };
    push(1, d, 5, delay_ms);
}

/* merge with the last unsent motion report, so the pointer does not lag behind the finger */
static void motion(int x, int y, int wheel){
    if (ready && head != tail){
        report_t *r = &queue[(head - 1) % QUEUE_SIZE];
        if (r->id == 1 && !r->delay_ms && r->data[0] == mouse_buttons && !r->data[4]){
            int nx = (int8_t)r->data[1] + x, ny = (int8_t)r->data[2] + y, nw = (int8_t)r->data[3] + wheel;
            if (nx == clamp(nx) && ny == clamp(ny) && nw == clamp(nw)){
                r->data[1] = (uint8_t)nx;
                r->data[2] = (uint8_t)ny;
                r->data[3] = (uint8_t)nw;
                return;
            }
        }
    }
    mouse(mouse_buttons, x, y, wheel, 0, 0);
}

static void key_tap(uint8_t mod, uint8_t key, uint16_t after_ms){
    keyboard(mod, key, 8);
    keyboard(0, 0, after_ms);
}

static void type_text(const char *text, uint8_t extra_mod){
    for (; *text; text++){
        uint8_t mod = 0, key = 0;
        if (ascii_to_hid(*text, &mod, &key)) key_tap(mod | extra_mod, key, 0);
    }
}

static void swipe(int dx, int dy){
    int i;
    mouse(1, 0, 0, 0, 0, 40);
    for (i = 0; i < 20; i++) mouse(1, dx / 20, dy / 20, 0, 0, 9);
    mouse(0, 0, 0, 0, 0, 40);
    for (i = 0; i < 20; i++) mouse(0, -(dx / 20), -(dy / 20), 0, 0, 3);
    mouse_buttons = 0;
}

static void ok_down(void){
    if (ok_held >= 0) return;
    ok_held = ok_mode;
    if (ok_held == 0) consumer(0x0041, 10);
    else              keyboard(0, 0x28, 10);
}

static void ok_up(void){
    if (ok_held == 0) consumer(0, 0);
    if (ok_held == 1) keyboard(0, 0, 0);
    ok_held = -1;
}

/* ---------------- paste ---------------- */
static void paste_stop(void){
    free(paste_buf);
    paste_buf = NULL;
    paste_active = paste_wanted = paste_got = 0;
}

static void paste_refill(void){
    while (paste_active && head - tail < 8){
        if (paste_pos >= paste_len){
            if (head == tail) paste_stop();
            return;
        }
        char ch = paste_buf[paste_pos++];
        uint8_t mod = 0, key = 0;
        if (ch == '\r' && paste_pos < paste_len && paste_buf[paste_pos] == '\n') continue;   /* CRLF is one break */
        if (!ascii_to_hid(ch, &mod, &key)) continue;
        if (ch == '\n' || ch == '\r') mod = 0x02;       /* Shift+Enter: new line without sending in chat boxes */
        if (mod) keyboard(mod, 0, 8);       /* shift goes down first */
        key_tap(mod, key, (ch == '\n' || ch == '\r') ? 120 : (uint16_t)paste_gap_ms);
    }
}

static void release_all(void){
    head = tail = 0;
    mouse_buttons = 0;
    ok_held = -1;
    keyboard(0, 0, 0);
    mouse(0, 0, 0, 0, 0, 0);
    consumer(0, 0);
}

static void send_next(void){
    sending = 0;
    if (head == tail || con_handle == HCI_CON_HANDLE_INVALID) return;
    sending = 1;
    hid_device_request_can_send_now_event(con_handle);
}

static void send_timeout(btstack_timer_source_t *ts){
    UNUSED(ts);
    send_next();
}

static void can_send(void){
    if (head == tail){ sending = 0; return; }
    report_t r = queue[tail++ % QUEUE_SIZE];
    uint8_t msg[10] = { 0xa1, r.id };
    memcpy(msg + 2, r.data, r.len);
    hid_device_send_interrupt_message(con_handle, msg, r.len + 2);
    paste_refill();
    if (r.delay_ms){
        btstack_run_loop_set_timer_handler(&send_timer, &send_timeout);
        btstack_run_loop_set_timer(&send_timer, r.delay_ms);
        btstack_run_loop_add_timer(&send_timer);
    } else {
        send_next();
    }
}

/* ---------------- saved devices, most recently used first ---------------- */
#define MAX_SAVED NVM_NUM_LINK_KEYS
typedef struct { bd_addr_t addr; char name[48]; } device_t;
static device_t devices[MAX_SAVED];
static int device_count, active = 1, want_link, attempts, pin, iocap = 3, connecting;
static bd_addr_t peer, pin_addr;
static uint16_t pending_cid;
static btstack_timer_source_t link_timer;

static void set_status(const char *t){ snprintf(status_text, sizeof(status_text), "%s", t); }
static void devices_save(void){
    FILE *f = fopen(DATA_DIR "/devices", "wb");
    if (!f) return;
    fwrite(devices, sizeof(device_t), device_count, f);
    fclose(f);
}
static void devices_load(void){
    FILE *f = fopen(DATA_DIR "/devices", "rb");
    if (!f) return;
    device_count = (int)fread(devices, sizeof(device_t), MAX_SAVED, f);
    fclose(f);
}
static int find(const bd_addr_t a){
    for (int i = 0; i < device_count; i++) if (!memcmp(devices[i].addr, a, 6)) return i;
    return -1;
}
static void forget(int i){
    gap_drop_link_key_for_bd_addr(devices[i].addr);
    memmove(&devices[i], &devices[i + 1], (--device_count - i) * sizeof(device_t));
    devices_save();
}
static void touch(const bd_addr_t a){
    device_t d;
    int i = find(a);
    memset(&d, 0, sizeof(d));
    if (i >= 0) d = devices[i];
    else {
        if (device_count == MAX_SAVED) forget(MAX_SAVED - 1);
        i = device_count++;
    }
    memcpy(d.addr, a, 6);
    memmove(&devices[1], &devices[0], i * sizeof(device_t));
    devices[0] = d;
    devices_save();
}
static void disconnect(void){
    if (con_handle != HCI_CON_HANDLE_INVALID) hid_device_disconnect(con_handle);
    else if (connecting) hid_device_disconnect(pending_cid);
}

/* ---- connect / automatic reconnect: after 2, 5, 15 s, then every 30 s, 12 attempts ---- */
static void link_tick(btstack_timer_source_t *ts);
static void link_arm(uint32_t ms){
    btstack_run_loop_remove_timer(&link_timer);
    btstack_run_loop_set_timer_handler(&link_timer, &link_tick);
    btstack_run_loop_set_timer(&link_timer, ms);
    btstack_run_loop_add_timer(&link_timer);
}
static void link_start(uint32_t ms){ want_link = 1; attempts = 0; link_arm(ms); }
static void link_tick(btstack_timer_source_t *ts){
    static const uint16_t wait[] = { 2000, 5000, 15000, 30000 };
    UNUSED(ts);
    if (ready || pairing || !want_link || !active || client_fd < 0 || !device_count) return;
    if (hci_get_state() != HCI_STATE_WORKING){ link_arm(500); return; }
    if (connecting){ hid_device_disconnect(pending_cid); connecting = 0; link_arm(2000); return; }
    if (attempts >= 12){ set_status("Device not reachable - tap Reconnect"); return; }
    set_status("Connecting...");
    if (hid_device_connect(devices[0].addr, &pending_cid) == ERROR_CODE_SUCCESS) connecting = 1;
    link_arm(wait[attempts < 3 ? attempts : 3]);
    attempts++;
}

static void pairing_set(int on){
    pairing = on;
    pin = 0;
    gap_discoverable_control(on);
    gap_ssp_set_auto_accept(on && iocap == 3);
    btstack_run_loop_remove_timer(&pair_timer);
}
static void pair_timeout(btstack_timer_source_t *ts){
    UNUSED(ts);
    pairing_set(0);
    set_status(ready ? "Connected" : "Ready - use the Pair tab to pair");
}
static void pair_start(void){
    disconnect();
    pairing_set(1);
    btstack_run_loop_set_timer_handler(&pair_timer, &pair_timeout);
    btstack_run_loop_set_timer(&pair_timer, 120000);
    btstack_run_loop_add_timer(&pair_timer);
    set_status("Pairing (2 min): on the TV add \"Bluemote Classic\"");
}
static int filter(bd_addr_t a, hci_link_type_t type){
    UNUSED(type);
    if (ready) return !memcmp(a, peer, 6);
    return pairing || find(a) >= 0;
}

/* ---------------- commands ---------------- */
static void command(char *text){
    char *rest = strchr(text, ' ');
    if (rest) *rest++ = 0; else rest = text + strlen(text);
    int a = 0, b = 0, c = 0, n;

    if (!strcasecmp(text, "PAIR")){ want_link = 0; pair_start(); return; }
    if (!strcasecmp(text, "PAIRSTOP")){ pair_timeout(NULL); if (!ready) link_start(300); return; }
    if (!strcasecmp(text, "FORGET")){
        want_link = 0;
        disconnect();
        while (device_count) forget(0);
        set_status("Saved devices forgotten. Tap Pair new device.");
        return;
    }
    if (!strcasecmp(text, "CONNECT") || !strcasecmp(text, "FORGETDEV")){
        if (sscanf(rest, "%d", &a) < 1 || a < 0 || a >= device_count) return;
        int same = ready && !memcmp(devices[a].addr, peer, 6);
        if (!strcasecmp(text, "FORGETDEV")){
            if (same){ want_link = 0; disconnect(); }
            forget(a);
        } else if (!same){
            bd_addr_t target;
            memcpy(target, devices[a].addr, 6);
            pairing_set(0);
            touch(target);
            disconnect();
            link_start(500);
        }
        return;
    }
    if (!strcasecmp(text, "RECONNECT")){ link_start(100); return; }
    if (!strcasecmp(text, "DISCONNECT")){ want_link = 0; disconnect(); set_status("Disconnected"); return; }
    if (!strcasecmp(text, "ACTIVE")){ active = atoi(rest); if (active && want_link) link_start(300); return; }
    if (!strcasecmp(text, "IOCAP")){
        iocap = atoi(rest) == 2 ? 2 : 3;
        gap_ssp_set_io_capability(iocap == 2 ? SSP_IO_CAPABILITY_KEYBOARD_ONLY : SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
        gap_ssp_set_authentication_requirement(iocap == 2 ? SSP_IO_AUTHREQ_MITM_PROTECTION_REQUIRED_GENERAL_BONDING
                                                          : SSP_IO_AUTHREQ_MITM_PROTECTION_NOT_REQUIRED_GENERAL_BONDING);
        gap_ssp_set_auto_accept(pairing && iocap == 3);
        return;
    }
    if (!strcasecmp(text, "PIN")){
        if (pin == 1) gap_pin_code_response(pin_addr, rest);
        if (pin == 2) gap_ssp_passkey_response(pin_addr, (uint32_t)strtoul(rest, NULL, 10));
        pin = 0;
        return;
    }
    if (!strcasecmp(text, "PINCANCEL")){
        if (pin == 1) gap_pin_code_negative(pin_addr);
        if (pin == 2) gap_ssp_passkey_negative(pin_addr);
        pin = 0;
        return;
    }
    if (!strcasecmp(text, "OKMODE")){ ok_mode = atoi(rest) == 1; return; }
    if (!strcasecmp(text, "PACE")){
        if (sscanf(rest, "%d", &a) == 1 && a >= 0 && a <= 200000) paste_gap_ms = (unsigned)a / 1000;
        return;
    }
    if (!strcasecmp(text, "PASTE")){
        if (sscanf(rest, "%d %d", &a, &b) != 2 || a <= 0 || a > PASTE_MAX) return;
        paste_id = b;
        paste_stop();
        paste_buf = malloc((size_t)a);
        if (!paste_buf) return;
        paste_wanted = paste_len = a;
        paste_pos = 0;
        return;
    }
    if (!strcasecmp(text, "PASTECANCEL")){ paste_stop(); release_all(); pump(); return; }
    if (!ready) return;

    if (!strcasecmp(text, "OKD")) ok_down();
    else if (!strcasecmp(text, "OKU")) ok_up();
    else if (!strcasecmp(text, "OK")){ ok_down(); ok_up(); }
    else if (!strcasecmp(text, "M")){
        n = sscanf(rest, "%d %d %d", &a, &b, &c);
        if (n >= 2) motion(clamp(a), clamp(b), n >= 3 ? clamp(c) : 0);
    } else if (!strcasecmp(text, "MB")){
        if (sscanf(rest, "%i", &a) >= 1){ mouse_buttons = (uint8_t)(a & 7); mouse(mouse_buttons, 0, 0, 0, 0, 0); }
    } else if (!strcasecmp(text, "CLICK")){
        a = 1;
        sscanf(rest, "%i", &a);
        mouse((uint8_t)(a & 7), 0, 0, 0, 0, 10);
        mouse(0, 0, 0, 0, 0, 0);
        mouse_buttons = 0;
    } else if (!strcasecmp(text, "W")){
        if (sscanf(rest, "%d", &a) >= 1) motion(0, 0, clamp(a));
    } else if (!strcasecmp(text, "HW")){
        if (sscanf(rest, "%d", &a) >= 1) mouse(mouse_buttons, 0, 0, 0, a, 0);
    } else if (!strcasecmp(text, "SWIPE")){
        if (sscanf(rest, "%d %d", &a, &b) >= 2) swipe(a, b);
    } else if (!strcasecmp(text, "KEY")){
        n = sscanf(rest, "%i %i", &a, &b);
        if (n >= 1) key_tap(n >= 2 ? (uint8_t)b : 0, (uint8_t)a, 0);
    } else if (!strcasecmp(text, "KD")){
        n = sscanf(rest, "%i %i", &a, &b);
        if (n >= 1) keyboard(n >= 2 ? (uint8_t)b : 0, (uint8_t)a, 0);
    } else if (!strcasecmp(text, "KU")) keyboard(0, 0, 0);
    else if (!strcasecmp(text, "TYPE")) type_text(rest, 0);
    else if (!strcasecmp(text, "TYPEMOD")){
        char *p;
        long m = strtol(rest, &p, 0);
        if (*p == ' ') p++;
        type_text(p, (uint8_t)m);
    } else if (!strcasecmp(text, "MEDIA")){
        uint16_t usage;
        if (media_by_name(rest, &usage)){ consumer(usage, 10); consumer(0, 0); }
    }
    pump();
}

/* ---------------- radio power ---------------- */
static void power_try(btstack_timer_source_t *ts){
    if (client_fd < 0) return;
    alarm(40);                      /* launchd restarts us if the chip never comes up */
    if (hci_power_control(HCI_POWER_ON) == 0){
        powered = 1;
        return;
    }
    alarm(0);
    set_status("Cannot start Bluetooth. Turn the iOS Bluetooth switch off.");
    btstack_run_loop_set_timer_handler(ts, &power_try);
    btstack_run_loop_set_timer(ts, 3000);
    btstack_run_loop_add_timer(ts);
}

/* ---------------- client socket ---------------- */
static void client_close(void){
    if (client_fd < 0) return;
    btstack_run_loop_remove_data_source(&client_ds);
    close(client_fd);
    client_fd = -1;
    line_len = 0;
    paste_stop();
    btstack_run_loop_remove_timer(&link_timer);
    want_link = connecting = 0;
    btstack_run_loop_remove_timer(&power_timer);
    alarm(0);
    head = tail = 0;
    pairing_set(0);
    if (powered) hci_power_control(HCI_POWER_OFF);      /* gives the chip back to iOS */
    powered = 0;
}

static void client_read(btstack_data_source_t *ds, btstack_data_source_callback_type_t type){
    UNUSED(ds);
    UNUSED(type);
    char buf[512];
    int n = (int)read(client_fd, buf, sizeof(buf)), i;
    if (n <= 0){ client_close(); return; }
    for (i = 0; i < n; i++){
        if (paste_wanted){
            paste_buf[paste_got++] = buf[i];
            if (--paste_wanted == 0){
                if (ready){ paste_active = 1; paste_refill(); pump(); }
                else paste_stop();
            }
        } else if (buf[i] == '\n'){
            line[line_len] = 0;
            line_len = 0;
            command(line);
        } else if (line_len < sizeof(line) - 1){
            line[line_len++] = buf[i];
        }
    }
}

static void client_accept(btstack_data_source_t *ds, btstack_data_source_callback_type_t type){
    UNUSED(ds);
    UNUSED(type);
    int fd = accept(listen_fd, NULL, NULL);
    if (fd < 0) return;
    if (client_fd >= 0){ close(fd); return; }           /* one client at a time */
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    client_fd = fd;
    active = 1;
    set_status("Ready - use the Pair tab to pair");
    btstack_run_loop_set_data_source_fd(&client_ds, fd);
    btstack_run_loop_set_data_source_handler(&client_ds, &client_read);
    btstack_run_loop_enable_data_source_callbacks(&client_ds, DATA_SOURCE_CALLBACK_READ);
    btstack_run_loop_add_data_source(&client_ds);
    power_try(&power_timer);
    link_start(500);
}

/* one line: S connected pairing paste_active pos total count addr... current|status */
static void status_tick(btstack_timer_source_t *ts){
    if (stop_requested){
        client_close();
        if (!hci_get_state()){ unlink(SOCKET_PATH); exit(0); }
    }
    if (client_fd >= 0){
        char out[2048];
        int len = snprintf(out, sizeof(out), "P %d %d|\n", pin, iocap), i;
        for (i = 0; i < device_count; i++)
            if (devices[i].name[0]) len += snprintf(out + len, sizeof(out) - len, "N %s|%s\n", bd_addr_to_str(devices[i].addr), devices[i].name);
        len += snprintf(out + len, sizeof(out) - len, "S %d %d %d %d %d %d %d", ready, pairing, paste_id,
                        paste_active || paste_wanted > 0, paste_pos, paste_len, device_count);
        for (i = 0; i < device_count; i++) len += snprintf(out + len, sizeof(out) - len, " %s", bd_addr_to_str(devices[i].addr));
        len += snprintf(out + len, sizeof(out) - len, " %s|%s\n", ready ? bd_addr_to_str(peer) : "-",
                        powered ? status_text : "Cannot start Bluetooth. Turn the iOS Bluetooth switch off.");
        if (write(client_fd, out, len) < 0){ /* a full buffer only skips one update */ }
    }
    btstack_run_loop_set_timer(ts, 150);
    btstack_run_loop_add_timer(ts);
}

/* ---------------- Bluetooth events ---------------- */
static void packet_handler(uint8_t type, uint16_t channel, uint8_t *packet, uint16_t size){
    UNUSED(channel);
    UNUSED(size);
    if (type != HCI_EVENT_PACKET) return;

    switch (hci_event_packet_get_type(packet)){
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING){
                alarm(0);
                blekbd_step("chip working");
            }
            break;
        case HCI_EVENT_PIN_CODE_REQUEST:
            hci_event_pin_code_request_get_bd_addr(packet, pin_addr);
            if (pairing){ pin = 1; set_status("Enter the PIN shown on the TV"); }
            else gap_pin_code_negative(pin_addr);
            break;
        case HCI_EVENT_USER_PASSKEY_REQUEST:
            reverse_bd_addr(&packet[2], pin_addr);
            if (pairing){ pin = 2; set_status("Enter the passkey shown on the TV"); }
            else gap_ssp_passkey_negative(pin_addr);
            break;
        case HCI_EVENT_LINK_KEY_NOTIFICATION:
            if (!pairing) break;
            reverse_bd_addr(&packet[2], pin_addr);
            touch(pin_addr);
            pairing_set(0);
            set_status("Paired - waiting for the device");
            link_start(3000);
            break;
        case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE: {
            bd_addr_t a;
            reverse_bd_addr(&packet[3], a);
            int i = find(a);
            if (packet[2] || i < 0) break;
            snprintf(devices[i].name, sizeof(devices[i].name), "%.47s", (const char *)&packet[9]);
            devices_save();
            break;
        }
        case HCI_EVENT_HID_META:
            switch (hci_event_hid_meta_get_subevent_code(packet)){
                case HID_SUBEVENT_CONNECTION_OPENED:
                    connecting = 0;
                    if (hid_subevent_connection_opened_get_status(packet)) break;
                    con_handle = hid_subevent_connection_opened_get_hid_cid(packet);
                    hid_subevent_connection_opened_get_bd_addr(packet, peer);
                    ready = want_link = 1;
                    touch(peer);
                    pairing_set(0);
                    btstack_run_loop_remove_timer(&link_timer);
                    set_status("Connected");
                    gap_remote_name_request(peer, 0, 0);
                    break;
                case HID_SUBEVENT_CONNECTION_CLOSED:
                    con_handle = HCI_CON_HANDLE_INVALID;
                    ready = sending = connecting = 0;
                    head = tail = 0;
                    mouse_buttons = 0;
                    ok_held = -1;
                    paste_stop();
                    btstack_run_loop_remove_timer(&send_timer);
                    if (want_link && !pairing) link_start(2000);
                    break;
                case HID_SUBEVENT_CAN_SEND_NOW:
                    can_send();
                    break;
                default: break;
            }
            break;
        default:
            break;
    }
}

/* ---------------- start ---------------- */
static void on_signal(int sig){
    (void)sig;
    if (stop_requested) _exit(1);
    stop_requested = 1;
    alarm(5);
}

int main(void){
    setvbuf(stdout, NULL, _IOLBF, 0);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    btstack_memory_init();
    btstack_run_loop_init(btstack_run_loop_posix_get_instance());
    hci_init(hci_transport_iphone_instance(), &config);
    hci_set_control(&btstack_control_iphone);
    if (btstack_control_iphone_power_management_supported()){
        hci_transport_h4_iphone_set_enforce_wake_device("/dev/btwake");
    }

    mkdir(DATA_DIR, 0700);
    const btstack_tlv_t *tlv = btstack_tlv_posix_init_instance(&tlv_context, DATA_DIR "/bonds.tlv");
    btstack_tlv_set_instance(tlv, &tlv_context);
    hci_set_link_key_db(btstack_link_key_db_tlv_get_instance(tlv, &tlv_context));
    devices_load();

    gap_set_local_name("Bluemote Classic");
    gap_set_class_of_device(0x0025C0);
    gap_set_default_link_policy_settings(LM_LINK_POLICY_ENABLE_ROLE_SWITCH | LM_LINK_POLICY_ENABLE_SNIFF_MODE);
    gap_set_allow_role_switch(true);
    gap_connectable_control(1);
    gap_discoverable_control(0);
    gap_register_classic_connection_filter(&filter);
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_auto_accept(0);

    l2cap_init();
    sdp_init();
    const hid_sdp_record_t hid = { 0xC0, 0, 1, 1, 1, false, false, 1600, 3200, 3200,
                                   descriptor, sizeof(descriptor), "Bluemote Classic" };
    hid_create_sdp_record(sdp_record, sdp_create_service_record_handle(), &hid);
    sdp_register_service(sdp_record);
    hid_device_init(false, sizeof(descriptor), descriptor);

    hci_registration.callback = &packet_handler;
    hci_add_event_handler(&hci_registration);
    hid_device_register_packet_handler(packet_handler);

    struct sockaddr_un sa;
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    strncpy(sa.sun_path, SOCKET_PATH, sizeof(sa.sun_path) - 1);
    unlink(SOCKET_PATH);
    listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_fd < 0 || bind(listen_fd, (struct sockaddr *)&sa, sizeof(sa)) || listen(listen_fd, 2)){
        perror("socket");
        return 1;
    }
    chmod(SOCKET_PATH, 0666);
    btstack_run_loop_set_data_source_fd(&listen_ds, listen_fd);
    btstack_run_loop_set_data_source_handler(&listen_ds, &client_accept);
    btstack_run_loop_enable_data_source_callbacks(&listen_ds, DATA_SOURCE_CALLBACK_READ);
    btstack_run_loop_add_data_source(&listen_ds);

    btstack_run_loop_set_timer_handler(&status_timer, &status_tick);
    btstack_run_loop_set_timer(&status_timer, 150);
    btstack_run_loop_add_timer(&status_timer);

    btstack_run_loop_execute();
    return 0;
}
