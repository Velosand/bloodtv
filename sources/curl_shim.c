// Linux HTTP transfers for bloodtv.sources on libcurl's multi interface.
//
// Blood opens a transfer, then pumps it: each pump waits at most `wait_ms` for socket activity and
// lets curl read what is there into a growing buffer. Blood drains that buffer with
// bloodtv_curl_take (streaming) or reads it whole at the end (one-shot GET), and checks its own
// cancellation between pumps, so no Blood code runs inside a curl callback.
//
// Ephemeral by construction: no cookie engine, no disk cache, no shared handles.
#include <curl/curl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    CURLM *multi;
    CURL *easy;
    struct curl_slist *headers;
    uint8_t *buf;
    uint64_t len;
    uint64_t cap;
    uint64_t max_bytes;   // 0 = unlimited (streaming drains as it goes)
    uint64_t received;    // total bytes curl delivered
    int too_large;
    int done;
    uint32_t result;      // CURLcode once done
} BloodtvCurl;

static int bloodtv_curl_ready = 0;

static size_t on_bytes(char *ptr, size_t size, size_t nmemb, void *ctx) {
    BloodtvCurl *t = (BloodtvCurl *)ctx;
    size_t n = size * nmemb;
    t->received += n;
    if (t->max_bytes != 0 && t->received > t->max_bytes) {
        t->too_large = 1;
        return 0;  // aborts the transfer with CURLE_WRITE_ERROR
    }
    if (t->len + n > t->cap) {
        uint64_t want = t->cap ? t->cap * 2 : 65536;
        while (want < t->len + n) want *= 2;
        uint8_t *grown = (uint8_t *)realloc(t->buf, want);
        if (!grown) return 0;
        t->buf = grown;
        t->cap = want;
    }
    memcpy(t->buf + t->len, ptr, n);
    t->len += n;
    return n;
}

static char *dup_n(const uint8_t *s, uint64_t n) {
    char *out = (char *)malloc(n + 1);
    if (!out) return NULL;
    if (n) memcpy(out, s, n);
    out[n] = 0;
    return out;
}

// Starts a GET. connect_ms/total_ms of 0 leave curl's default (no total limit). A transfer that
// moves less than 1 byte/s for stall_s seconds fails as a timeout (0 disables). Returns 0 on failure.
uint64_t bloodtv_curl_open(
    const uint8_t *url, uint64_t url_len,
    const uint8_t *ua, uint64_t ua_len,
    const uint8_t *referrer, uint64_t referrer_len,
    uint64_t connect_ms, uint64_t total_ms, uint64_t stall_s, uint64_t max_bytes
) {
    if (!bloodtv_curl_ready) {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 0;
        bloodtv_curl_ready = 1;
    }
    BloodtvCurl *t = (BloodtvCurl *)calloc(1, sizeof *t);
    if (!t) return 0;
    t->max_bytes = max_bytes;
    t->multi = curl_multi_init();
    t->easy = curl_easy_init();
    char *u = dup_n(url, url_len);
    if (!t->multi || !t->easy || !u) {
        free(u);
        if (t->easy) curl_easy_cleanup(t->easy);
        if (t->multi) curl_multi_cleanup(t->multi);
        free(t);
        return 0;
    }
    curl_easy_setopt(t->easy, CURLOPT_URL, u);
    free(u);
    if (ua_len) {
        char *v = dup_n(ua, ua_len);
        if (v) { curl_easy_setopt(t->easy, CURLOPT_USERAGENT, v); free(v); }
    }
    if (referrer_len) {
        char *v = dup_n(referrer, referrer_len);
        if (v) { curl_easy_setopt(t->easy, CURLOPT_REFERER, v); free(v); }
    }
    curl_easy_setopt(t->easy, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(t->easy, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(t->easy, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(t->easy, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(t->easy, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(t->easy, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    if (connect_ms) curl_easy_setopt(t->easy, CURLOPT_CONNECTTIMEOUT_MS, (long)connect_ms);
    if (total_ms) curl_easy_setopt(t->easy, CURLOPT_TIMEOUT_MS, (long)total_ms);
    if (stall_s) {
        curl_easy_setopt(t->easy, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(t->easy, CURLOPT_LOW_SPEED_TIME, (long)stall_s);
    }
    curl_easy_setopt(t->easy, CURLOPT_WRITEFUNCTION, on_bytes);
    curl_easy_setopt(t->easy, CURLOPT_WRITEDATA, t);
    curl_multi_add_handle(t->multi, t->easy);
    return (uint64_t)(uintptr_t)t;
}

// Runs the transfer for up to wait_ms. Returns 1 once finished (see bloodtv_curl_result), else 0.
uint64_t bloodtv_curl_pump(uint64_t h, uint64_t wait_ms) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t) return 1;
    if (t->done) return 1;
    int running = 0;
    curl_multi_perform(t->multi, &running);
    if (running) {
        curl_multi_poll(t->multi, NULL, 0, (int)wait_ms, NULL);
        curl_multi_perform(t->multi, &running);
    }
    int left = 0;
    CURLMsg *m;
    while ((m = curl_multi_info_read(t->multi, &left)) != NULL) {
        if (m->msg == CURLMSG_DONE) {
            t->done = 1;
            t->result = (uint32_t)m->data.result;
        }
    }
    if (!running && !t->done) {
        t->done = 1;
        t->result = (uint32_t)CURLE_OK;
    }
    return (uint64_t)t->done;
}

// CURLcode of a finished transfer; CURLE_FILESIZE_EXCEEDED (63) when max_bytes was passed.
uint64_t bloodtv_curl_result(uint64_t h) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t) return (uint64_t)CURLE_FAILED_INIT;
    if (t->too_large) return (uint64_t)CURLE_FILESIZE_EXCEEDED;
    return (uint64_t)t->result;
}

// HTTP status of the last response (0 before headers arrive).
uint64_t bloodtv_curl_status(uint64_t h) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t) return 0;
    long code = 0;
    curl_easy_getinfo(t->easy, CURLINFO_RESPONSE_CODE, &code);
    return code < 0 ? 0 : (uint64_t)code;
}

// Bytes buffered and not yet taken.
uint64_t bloodtv_curl_pending(uint64_t h) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    return t ? t->len : 0;
}

// Moves up to cap buffered bytes into dst; returns how many.
uint64_t bloodtv_curl_take(uint64_t h, uint8_t *dst, uint64_t cap) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t || !dst || cap == 0) return 0;
    uint64_t n = t->len < cap ? t->len : cap;
    memcpy(dst, t->buf, n);
    memmove(t->buf, t->buf + n, t->len - n);
    t->len -= n;
    return n;
}

// Copies CURLINFO_EFFECTIVE_URL (which = 0) or CURLINFO_CONTENT_TYPE (which = 1) into dst;
// returns its full length (copy is truncated to cap).
uint64_t bloodtv_curl_info(uint64_t h, uint64_t which, uint8_t *dst, uint64_t cap) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t) return 0;
    char *v = NULL;
    curl_easy_getinfo(t->easy, which == 0 ? CURLINFO_EFFECTIVE_URL : CURLINFO_CONTENT_TYPE, &v);
    if (!v) return 0;
    uint64_t n = strlen(v);
    if (dst && cap) memcpy(dst, v, n < cap ? n : cap);
    return n;
}

void bloodtv_curl_close(uint64_t h) {
    BloodtvCurl *t = (BloodtvCurl *)(uintptr_t)h;
    if (!t) return;
    curl_multi_remove_handle(t->multi, t->easy);
    curl_easy_cleanup(t->easy);
    curl_multi_cleanup(t->multi);
    free(t->buf);
    free(t);
}
