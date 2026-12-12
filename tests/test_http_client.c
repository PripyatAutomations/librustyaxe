/* SPDX-License-Identifier: MIT */
#include <librustyaxe/http.client.h>
#include <glib.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static unsigned requests;
static unsigned headers_seen;
static void check_header(const char *line, size_t len, void *user) {
   (void)user;
   assert(len && line);
   headers_seen++;
}
static bool mock(const rr_http_request_t *r, rr_http_response_t *out);
static bool mock_extended(const rr_http_request_t *request, rr_http_response_t *response,
                          rr_http_header_fn on_header, void *user) {
   if (on_header) on_header("ETag: \"generation-1\"\\r\\n", 24, user);
   return mock(request, response);
}

static bool mock(const rr_http_request_t *r, rr_http_response_t *out) {
   assert(r && r->url && !strcmp(r->url, "https://example.invalid/catalog"));
   out->body = g_strdup("{\"schema\":1}");
   out->length = strlen(out->body);
   out->status = 200;
   out->etag = g_strdup("\"generation-1\"");
   requests++;
   return true;
}
int main(void) {
   assert(!rr_http_backend_register(RR_HTTP_BACKEND_ABI + 1, mock));
   assert(rr_http_backend_register(RR_HTTP_BACKEND_ABI, mock));
   assert(rr_http_backend_register_extended(RR_HTTP_EXTENDED_ABI, mock_extended));
   rr_http_request_t request = {.url = "https://example.invalid/catalog"};
   rr_http_response_t result = {0};
   assert(rr_http_perform(&request, &result));
   assert(result.status == 200 && result.length == 12);
   assert(!strcmp(result.etag, "\"generation-1\""));
   rr_http_response_clear(&result);
   assert(!result.body && !result.etag);
   assert(rr_http_perform(&request, &result));
   assert(requests == 2);
   assert(rr_http_perform_extended(&request, &result, check_header, NULL));
   assert(headers_seen == 1);
   assert(requests == 3);
   rr_http_response_clear(&result);
   assert(rr_http_parse_date("Sun, 06 Nov 1994 08:49:37 GMT") == 784111777LL);
   assert(rr_http_parse_date("Sunday, 06-Nov-94 08:49:37 GMT") == 784111777LL);
   assert(rr_http_parse_date("Sun Nov  6 08:49:37 1994") == 784111777LL);
   assert(rr_http_parse_date("bogus") == -1);
   assert(!rr_http_perform_pinned(&request, &result, "invalid"));
   assert(result.error && strstr(result.error, "Invalid pinned"));
   rr_http_response_clear(&result);
   assert(!rr_http_perform_pinned(&request, &result, "sha256//AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
   assert(result.error && strstr(result.error, "cannot enforce"));
   rr_http_response_clear(&result);
   rr_http_async_t *pending = rr_http_async_start(&request);
   assert(pending);
   for (unsigned i = 0; i < 2000 && !rr_http_async_ready(pending); ++i)
      g_usleep(1000);
   assert(rr_http_async_ready(pending));
   bool succeeded = false;
   assert(rr_http_async_take(pending, &result, &succeeded));
   assert(succeeded && result.status == 200 && result.length == 12);
   rr_http_response_clear(&result);
   pending = rr_http_async_start(&request);
   assert(pending);
   rr_http_async_dispose(pending); /* must not block or use freed memory */
   puts("PASS: backend-neutral HTTP ABI, response ownership and registration");
}
