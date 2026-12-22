#define _POSIX_C_SOURCE 200809L
#include "https.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static atomic_flag busy = ATOMIC_FLAG_INIT;
typedef struct { uint8_t *bytes; size_t length, limit; } Reply;

bool https_init(void) {
    // Run before spawning actors. Keep TLS defaults and disable key logging.
    return !unsetenv("SSLKEYLOGFILE") && !unsetenv("CURL_SSL_BACKEND") &&
           !unsetenv("SSL_CERT_FILE") && !unsetenv("SSL_CERT_DIR") &&
           curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

static size_t append(char *data, size_t width, size_t count, void *context) {
    Reply *reply = context;
    if (!width || !count || count > (reply->limit - reply->length) / width) return 0;
    if (!reply->bytes && !(reply->bytes = malloc(reply->limit))) return 0;
    size_t n = width * count;
    memcpy(reply->bytes + reply->length, data, n);
    reply->length += n;
    return n;
}

// Only this adapter needs libcurl's variadic ABI and pointer callback.
HttpTransfer https_post(CURL *curl, const char *url, const char *authorization,
                        const char *request, size_t start, size_t length,
                        size_t limit, size_t timeout, size_t connect_timeout) {
    // Reserve the second worker for the editor during a model call.
    if (atomic_flag_test_and_set(&busy)) return (HttpTransfer){0};
    struct curl_slist json = {"Content-Type: application/json", NULL};
    struct curl_slist headers = {(char *)authorization, &json};
    Reply reply = {.limit = limit};
    long status = 0;
    CURLcode result = CURLE_FAILED_INIT;
    if (!curl_easy_setopt(curl, CURLOPT_URL, url) &&
        !curl_easy_setopt(curl, CURLOPT_PROXY, "") &&
        !curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L) &&
        !curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L) &&
        !curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, (long)connect_timeout) &&
        !curl_easy_setopt(curl, CURLOPT_TIMEOUT, (long)timeout) &&
        !curl_easy_setopt(curl, CURLOPT_HTTPHEADER, &headers) &&
        !curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)length) &&
        !curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request + start) &&
        !curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, append) &&
        !curl_easy_setopt(curl, CURLOPT_WRITEDATA, &reply)) {
        result = curl_easy_perform(curl);
        if (result == CURLE_OK && curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status)) status = 0;
    }
    // All borrowed options expire on return, before the caller closes the session.
    curl_easy_reset(curl);
    atomic_flag_clear(&busy);
    return (HttpTransfer){(size_t)status, reply.length, (uintptr_t)reply.bytes, result == CURLE_OPERATION_TIMEDOUT};
}
