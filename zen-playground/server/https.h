#ifndef ZEN_PLAYGROUND_HTTPS_H
#define ZEN_PLAYGROUND_HTTPS_H
#include <curl/curl.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct { size_t status, length, address; bool timed_out; } HttpTransfer;
bool https_init(void);
// The caller owns the returned buffer, including after a failed transfer.
HttpTransfer https_post(CURL *curl, const char *url, const char *authorization,
                        const char *request, size_t start, size_t length,
                        size_t limit, size_t timeout, size_t connect_timeout);
#endif
