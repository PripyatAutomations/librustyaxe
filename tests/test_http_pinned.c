/* SPDX-License-Identifier: MIT */
#include <librustyaxe/http.client.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>

int main(int argc, char **argv) {
   assert(argc == 3);
   rr_http_request_t req = {
      .url = argv[1], .timeout_ms = 8000, .max_body = 512
   };
   rr_http_response_t res = {0};
   if (!rr_http_perform_pinned(&req, &res, argv[2])) {
      fprintf(stderr, "Correct issuer pin failed: %s\n", res.error ? res.error : "unknown");
      return 1;
   }
   assert(res.status == 200 && res.length > 0 && res.length <= 512);
   rr_http_response_clear(&res);

   assert(!rr_http_perform_pinned(&req, &res,
      "sha256//AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
   assert(res.error);
   rr_http_response_clear(&res);

   /* Self-signed issuer is NOT automatically trusted by ordinary HTTP. */
   assert(!rr_http_perform(&req, &res));
   assert(res.error);
   rr_http_response_clear(&res);
   puts("PASS: pinned issuer TLS, bad pin rejection and strict default TLS");
   return 0;
}
