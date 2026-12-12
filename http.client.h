/* SPDX-License-Identifier: MIT */
#ifndef LIBRUSTYAXE_HTTP_CLIENT_H
#define LIBRUSTYAXE_HTTP_CLIENT_H
#include <glib.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define RR_HTTP_BACKEND_ABI 1u

typedef struct rr_http_request {
   const char *url;                   /* http(s), validated again by backend */
   const char *method;                /* NULL/GET or POST */
   const void *body;
   size_t body_length;
   const char *content_type;
   const char *user_agent;
   const char *proxy;                 /* NULL: system policy, "": disable */
   const char *ca_file;               /* optional trusted CA override */
   const char *if_none_match;
   const char *if_modified_since;
   const char *const *headers;
   size_t header_count;
   long connect_timeout_ms;          /* 0 => safe default */
   long timeout_ms;                  /* 0 => safe default */
   size_t max_body;                  /* 0 => 8 MiB */
   gint *cancelled;                  /* optional atomic cancellation flag */
   bool allow_http;                  /* default HTTPS-only */
} rr_http_request_t;

typedef struct rr_http_response {
   char *body;                       /* g_free(), NUL terminated if present */
   size_t length;                    /* binary-safe length */
   long status;                      /* HTTP code (304 is successful transfer) */
   char *content_type;
   char *etag;
   char *last_modified;
   char *error;
   int transport_code;               /* 0: transport completed */
} rr_http_response_t;

/* Backends register an ABI-compatible function pointer when their optional
 * module is loaded. First registered backend wins; modules must remain loaded. */
typedef bool (*rr_http_backend_perform_fn)(
    const rr_http_request_t *, rr_http_response_t *);
bool rr_http_backend_register(uint32_t abi, rr_http_backend_perform_fn fn);

/* Optional v2 header stream. Existing ABI-1 request/response struct sizes
 * are unchanged; backends that cannot provide headers fail explicitly. */
#define RR_HTTP_EXTENDED_ABI 2u
typedef void (*rr_http_header_fn)(const char *line, size_t length, void *user);
typedef bool (*rr_http_backend_perform_extended_fn)(
    const rr_http_request_t *, rr_http_response_t *,
    rr_http_header_fn, void *header_user);
bool rr_http_backend_register_extended(
    uint32_t abi, rr_http_backend_perform_extended_fn fn);
bool rr_http_perform_extended(
    const rr_http_request_t *request, rr_http_response_t *response,
    rr_http_header_fn on_header, void *header_user);


/* Synchronous, thread-safe; callers do not hold the GUI/event loop.
 * Returns false on transport/backend failure, not on HTTP 4xx/5xx.
 * Always initialize the output with {0}, then rr_http_response_clear().
 * A missing optional backend is a reported error, not a disabled feature. */
bool rr_http_perform(const rr_http_request_t *request, rr_http_response_t *response);
void rr_http_response_clear(rr_http_response_t *response);

/* RFC 7231 HTTP-date parser (IMF-fixdate, RFC 850, asctime).
 * UTC Unix timestamp or -1 for an invalid date; no libcurl dependency. */
gint64 rr_http_parse_date(const char *value);
#endif
