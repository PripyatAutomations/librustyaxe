/* SPDX-License-Identifier: MIT */
#include <librustyaxe/http.client.h>
#include <glib.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
static unsigned requests;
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
   rr_http_request_t request = {.url = "https://example.invalid/catalog"};
   rr_http_response_t result = {0};
   assert(rr_http_perform(&request, &result));
   assert(result.status == 200 && result.length == 12);
   assert(!strcmp(result.etag, "\"generation-1\""));
   rr_http_response_clear(&result);
   assert(!result.body && !result.etag);
   assert(rr_http_perform(&request, &result));
   assert(requests == 2);
   rr_http_response_clear(&result);
   puts("PASS: backend-neutral HTTP ABI, response ownership and registration");
}
