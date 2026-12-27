/* App side of the BLE version: the public API, forwarded to BluemoteDaemon over a local socket */
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "bluemote_core.h"

#define SOCKET_PATH "/tmp/BluemoteBLE"
#define MAX_SAVED 16

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int fd = -1, started;
static int connected, pairing, paste_on, paste_pos, paste_total, saved_count, paste_id;
static char status_text[96] = "Starting Bluetooth service...";
static char saved[MAX_SAVED][18], current[18];
static char ok_line[32], pace_line[32], io_line[32];
static int pin_state, io_state = 3;
static char names[MAX_SAVED][48], name_addr[MAX_SAVED][18];        /* settings, replayed after a reconnect */

static void write_all(const char *p, size_t n){         /* call with the lock held */
    while (fd >= 0 && n){
        ssize_t w = write(fd, p, n);
        if (w <= 0) return;
        p += w;
        n -= (size_t)w;
    }
}

static void open_socket(void){
    struct sockaddr_un sa;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0) return;
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
    memset(&sa, 0, sizeof(sa));
    sa.sun_family = AF_UNIX;
    strncpy(sa.sun_path, SOCKET_PATH, sizeof(sa.sun_path) - 1);
    if (connect(s, (struct sockaddr *)&sa, sizeof(sa))){ close(s); return; }
    pthread_mutex_lock(&lock);
    fd = s;
    write_all(ok_line, strlen(ok_line));
    write_all(pace_line, strlen(pace_line));
    write_all(io_line, strlen(io_line));
    pthread_mutex_unlock(&lock);
}

static void parse(char *text){
    int c, p, id, a, pos, total, n, used = 0, i;
    char *bar = strchr(text, '|');
    if (!bar) return;
    *bar = 0;
    if (text[0] == 'P'){ sscanf(text, "P %d %d", &pin_state, &io_state); return; }
    if (text[0] == 'N'){
        for (i = 0; i < MAX_SAVED - 1 && name_addr[i][0] && strcmp(name_addr[i], text + 2); i++);
        snprintf(name_addr[i], 18, "%s", text + 2);
        snprintf(names[i], 48, "%s", bar + 1);
        return;
    }
    if (sscanf(text, "S %d %d %d %d %d %d %d%n", &c, &p, &id, &a, &pos, &total, &n, &used) < 7) return;
    char *q = text + used;
    connected = c;
    pairing = p;
    if (id == paste_id){
        paste_on = a;
        paste_pos = pos;
        paste_total = total;
    }
    for (i = 0; i < n && i < MAX_SAVED; i++){
        if (sscanf(q, " %17s%n", saved[i], &used) < 1) return;
        q += used;
    }
    saved_count = i;
    char cur[18] = "";
    sscanf(q, " %17s", cur);
    snprintf(current, sizeof(current), "%s", strcmp(cur, "-") ? cur : "");
    snprintf(status_text, sizeof(status_text), "%s", bar + 1);
}

static void *reader(void *arg){
    char buf[1024];
    size_t len = 0;
    (void)arg;
    for (;;){
        if (fd < 0){
            len = 0;
            open_socket();
            if (fd < 0){ sleep(1); continue; }
        }
        ssize_t n = read(fd, buf + len, sizeof(buf) - 1 - len);
        if (n <= 0){
            pthread_mutex_lock(&lock);
            close(fd);
            fd = -1;
            pthread_mutex_unlock(&lock);
            connected = pairing = paste_on = 0;
            snprintf(status_text, sizeof(status_text), "Bluetooth service restarting...");
            sleep(1);
            continue;
        }
        len += (size_t)n;
        buf[len] = 0;
        char *nl;
        while ((nl = strchr(buf, '\n'))){
            *nl = 0;
            parse(buf);
            len -= (size_t)(nl + 1 - buf);
            memmove(buf, nl + 1, len + 1);
        }
        if (len >= sizeof(buf) - 1) len = 0;
    }
    return NULL;
}

void bluemote_set_data_dir(const char *dir){ (void)dir; }      /* the daemon keeps the pairing keys */

int bluemote_start(void){
    pthread_t t;
    if (started) return 0;
    open_socket();
    if (pthread_create(&t, NULL, reader, NULL)) return -1;
    pthread_detach(t);
    started = 1;
    return 0;
}

void bluemote_send(const char *line){
    if (!line) return;
    pthread_mutex_lock(&lock);
    if (!strncmp(line, "OKMODE ", 7)) snprintf(ok_line, sizeof(ok_line), "%s\n", line);
    if (!strncmp(line, "PACE ", 5)) snprintf(pace_line, sizeof(pace_line), "%s\n", line);
    if (!strncmp(line, "IOCAP ", 6)) snprintf(io_line, sizeof(io_line), "%s\n", line);
    write_all(line, strlen(line));
    write_all("\n", 1);
    pthread_mutex_unlock(&lock);
}

void bluemote_sendf(const char *fmt, ...){
    char b[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    bluemote_send(b);
}

int bluemote_is_connected(void){ return connected; }
const char *bluemote_status(void){ return status_text; }
int bluemote_pairing_mode(void){ return pairing; }
int bluemote_io_mode(void){ return io_state; }
int bluemote_pin_request(void){ return pin_state; }
int bluemote_saved_count(void){ return saved_count; }
const char *bluemote_saved_addr(int i){ return (i >= 0 && i < saved_count) ? saved[i] : ""; }
const char *bluemote_saved_last(void){ return bluemote_saved_addr(0); }
const char *bluemote_connected_addr(void){ return current; }
const char *bluemote_device_name(const char *addr_str){
    for (int i = 0; i < MAX_SAVED; i++) if (!strcmp(name_addr[i], addr_str)) return names[i];
    return "";
}

int bluemote_paste_begin(const char *text, int len){
    char header[24];
    if (paste_on || !text || len <= 0 || len > 65536 || fd < 0 || !connected) return -1;
    pthread_mutex_lock(&lock);
    snprintf(header, sizeof(header), "PASTE %d %d\n", len, ++paste_id);
    paste_on = 1;
    paste_pos = 0;
    paste_total = len;
    write_all(header, strlen(header));
    write_all(text, (size_t)len);
    pthread_mutex_unlock(&lock);
    return 0;
}

void bluemote_paste_cancel(void){ bluemote_send("PASTECANCEL"); }
int bluemote_paste_active(void){ return paste_on; }
int bluemote_paste_progress(void){ return paste_pos; }
int bluemote_paste_total(void){ return paste_total; }
