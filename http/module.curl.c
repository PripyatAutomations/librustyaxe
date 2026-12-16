/* SPDX-License-Identifier: MIT */
/* Optional HTTP implementation: the sole libcurl owner for RustyAxe.
 * Do not link this file into librustyaxe1. */
#include <librustyaxe/http.client.h>
#include <librustyaxe/config.h>
#include <curl/curl.h>
#include <glib.h>
#include <string.h>
#include <stdint.h>
#define DEFAULT_MAX_BODY (8u * 1024u * 1024u)

typedef struct { rr_http_response_t *response; size_t max; rr_http_header_fn on_header; void *header_user; } transfer_t;
static size_t write_body(char *ptr, size_t size, size_t nmemb, void *user) {
   transfer_t *ctx = user;
   if (size && nmemb > G_MAXSIZE / size) return 0;
   size_t n = size * nmemb;
   rr_http_response_t *r = ctx->response;
   if (r->length > ctx->max || n > ctx->max - r->length) return 0;
   char *buf = g_realloc(r->body, r->length + n + 1);
   memcpy(buf + r->length, ptr, n);
   r->length += n;
   buf[r->length] = 0;
   r->body = buf;
   return n;
}
static size_t header_line(char *line, size_t size, size_t nmemb, void *user) {
   transfer_t *ctx = user;
   if (size && nmemb > G_MAXSIZE / size) return 0;
   size_t n = size * nmemb;
   if (ctx->on_header) ctx->on_header(line, n, ctx->header_user);
   static const struct { const char *header; size_t len; size_t offset; } names[] = {
      {"etag:", 5, offsetof(rr_http_response_t, etag)},
      {"last-modified:", 14, offsetof(rr_http_response_t, last_modified)},
      {"content-type:", 13, offsetof(rr_http_response_t, content_type)}
   };
   for (size_t i = 0; i < G_N_ELEMENTS(names); ++i) {
      if (n < names[i].len || g_ascii_strncasecmp(line, names[i].header, names[i].len)) continue;
      size_t from = names[i].len;
      while (from < n && (line[from] == ' ' || line[from] == '\t')) ++from;
      size_t end = n;
      while (end > from && (line[end-1] == '\r' || line[end-1] == '\n' || line[end-1] == ' ')) --end;
      char **slot = (char **)((char *)ctx->response + names[i].offset);
      g_free(*slot);
      *slot = g_strndup(line + from, end - from);
   }
   return n;
}
static int check_cancel(void *opaque, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
   (void)a; (void)b; (void)c; (void)d;
   gint *flag = opaque;
   return flag && g_atomic_int_get(flag) != 0;
}
static bool curl_perform_common(const rr_http_request_t *req, rr_http_response_t *res,
                                rr_http_header_fn on_header, void *header_user,
                                const char *pin) {
   if (!req || !req->url || !res) return false;
   const char *method = req->method ? req->method : "GET";
   if (strcmp(method, "GET") && strcmp(method, "POST")) {
      res->error = g_strdup("Unsupported HTTP method");
      return false;
   }
   if (!req->allow_http && !g_str_has_prefix(req->url, "https://")) {
      res->error = g_strdup("HTTPS required");
      return false;
   }
   if (req->allow_http && !g_str_has_prefix(req->url, "https://") &&
       !g_str_has_prefix(req->url, "http://")) {
      res->error = g_strdup("Invalid HTTP scheme");
      return false;
   }
   if (strlen(req->url) > 4096 || req->header_count > 64 ||
       req->body_length > DEFAULT_MAX_BODY) {
      res->error = g_strdup("HTTP request exceeds limits");
      return false;
   }
   if (req->body_length && !req->body) {
      res->error = g_strdup("Invalid POST body");
      return false;
   }
   CURL *curl = curl_easy_init();
   if (!curl) { res->error = g_strdup("Unable to initialize curl"); return false; }
   transfer_t ctx = {res, req->max_body ? req->max_body : DEFAULT_MAX_BODY, on_header, header_user};
   struct curl_slist *headers = NULL;
   bool valid = true;
   for (size_t i = 0; i < req->header_count; i++) {
      const char *h = req->headers ? req->headers[i] : NULL;
      if (!h || strpbrk(h, "\r\n")) { valid = false; break; }
      headers = curl_slist_append(headers, h);
   }
   const char *conditional[] = { req->if_none_match, req->if_modified_since };
   const char *prefix[] = { "If-None-Match: ", "If-Modified-Since: " };
   for (size_t i = 0; i < 2 && valid; i++) {
      if (!conditional[i] || !*conditional[i]) continue;
      if (strpbrk(conditional[i], "\r\n")) { valid = false; break; }
      char *value = g_strconcat(prefix[i], conditional[i], NULL);
      headers = curl_slist_append(headers, value);
      g_free(value);
   }
   if (req->content_type && valid) {
      if (strpbrk(req->content_type, "\r\n")) valid = false;
      else {
         char *value = g_strconcat("Content-Type: ", req->content_type, NULL);
         headers = curl_slist_append(headers, value);
         g_free(value);
      }
   }
   if (!valid) { res->error = g_strdup("Invalid HTTP header"); goto done; }
   curl_easy_setopt(curl, CURLOPT_URL, req->url);
   if (cfg_get_bool("net.ipv6.disable", false))
      curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
#if LIBCURL_VERSION_NUM >= 0x075500
   curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, req->allow_http ? "http,https" : "https");
   curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, req->allow_http ? "http,https" : "https");
#else
   curl_easy_setopt(curl, CURLOPT_PROTOCOLS, req->allow_http ? CURLPROTO_HTTP | CURLPROTO_HTTPS : CURLPROTO_HTTPS);
   curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, req->allow_http ? CURLPROTO_HTTP | CURLPROTO_HTTPS : CURLPROTO_HTTPS);
#endif
   curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
   curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
   curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, req->connect_timeout_ms > 0 ? req->connect_timeout_ms : 8000L);
   curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, req->timeout_ms > 0 ? req->timeout_ms : 25000L);
   curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
   curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
   if (pin) {
      /* Mesh bootstrap can use a self-signed issuer, but MUST authenticate
       * the exact SPKI. If the backend cannot pin, refuse the request. */
      if (curl_easy_setopt(curl, CURLOPT_PINNEDPUBLICKEY, pin) != CURLE_OK ||
          curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L) != CURLE_OK ||
          curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L) != CURLE_OK) {
         valid = false;
         res->error = g_strdup("Pinned issuer TLS not supported by this HTTP provider");
         goto done;
      }
   }
   curl_easy_setopt(curl, CURLOPT_USERAGENT, req->user_agent ? req->user_agent : "RustyAxe-HTTP/1");
   curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
   if (req->proxy) curl_easy_setopt(curl, CURLOPT_PROXY, req->proxy);
   if (req->ca_file && *req->ca_file) curl_easy_setopt(curl, CURLOPT_CAINFO, req->ca_file);
   curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
   curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_body);
   curl_easy_setopt(curl, CURLOPT_WRITEDATA, &ctx);
   curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_line);
   curl_easy_setopt(curl, CURLOPT_HEADERDATA, &ctx);
   curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
   curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, check_cancel);
   curl_easy_setopt(curl, CURLOPT_XFERINFODATA, req->cancelled);
   if (!strcmp(method, "POST")) {
      curl_easy_setopt(curl, CURLOPT_POST, 1L);
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, req->body ? req->body : "");
      curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)req->body_length);
   }
   char error[CURL_ERROR_SIZE] = {0};
   curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, error);
   res->transport_code = (int)curl_easy_perform(curl);
   curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &res->status);
   if (res->transport_code)
      res->error = g_strdup(*error ? error : curl_easy_strerror((CURLcode)res->transport_code));
done:
   curl_slist_free_all(headers);
   curl_easy_cleanup(curl);
   return valid && res->transport_code == 0;
}
static bool curl_perform_extended(const rr_http_request_t *req, rr_http_response_t *res,
                                  rr_http_header_fn on_header, void *header_user) {
   return curl_perform_common(req, res, on_header, header_user, NULL);
}
static bool curl_perform_pinned(const rr_http_request_t *req, rr_http_response_t *res,
                                const char *pin) {
   return curl_perform_common(req, res, NULL, NULL, pin);
}
static bool curl_perform(const rr_http_request_t *req, rr_http_response_t *res) {
   return curl_perform_extended(req, res, NULL, NULL);
}
bool rr_module_init(void) {
   if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return false;
   return rr_http_backend_register(RR_HTTP_BACKEND_ABI, curl_perform) &&
          rr_http_backend_register_extended(RR_HTTP_EXTENDED_ABI, curl_perform_extended) &&
          rr_http_backend_register_pinned(RR_HTTP_PINNED_ABI, curl_perform_pinned);
}
/* Keep the backend mapped: concurrent requests may still hold code pointers. */
bool rr_module_can_unload(void) { return false; }
