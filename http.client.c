/* SPDX-License-Identifier: MIT */
#include <librustyaxe/http.client.h>
#include <librustyaxe/module.h>
#include <glib.h>
#include <string.h>
#include <stdio.h>
#include <limits.h>

static GMutex backend_lock;
static rr_http_backend_perform_fn active_backend;
static rr_http_backend_perform_extended_fn extended_backend;
static rr_http_backend_perform_pinned_fn pinned_backend;
static gsize autoload_attempted;

bool rr_http_backend_register(uint32_t abi, rr_http_backend_perform_fn fn) {
   if (abi != RR_HTTP_BACKEND_ABI || !fn) return false;
   g_mutex_lock(&backend_lock);
   bool accepted = !active_backend || active_backend == fn;
   if (accepted) active_backend = fn;
   g_mutex_unlock(&backend_lock);
   return accepted;
}

bool rr_http_backend_register_extended(uint32_t abi, rr_http_backend_perform_extended_fn fn) {
   if (abi != RR_HTTP_EXTENDED_ABI || !fn) return false;
   g_mutex_lock(&backend_lock);
   bool accepted = !extended_backend || extended_backend == fn;
   if (accepted) extended_backend = fn;
   g_mutex_unlock(&backend_lock);
   return accepted;
}

bool rr_http_backend_register_pinned(uint32_t abi, rr_http_backend_perform_pinned_fn fn) {
   if (abi != RR_HTTP_PINNED_ABI || !fn) return false;
   g_mutex_lock(&backend_lock);
   bool accepted = !pinned_backend || pinned_backend == fn;
   if (accepted) pinned_backend = fn;
   g_mutex_unlock(&backend_lock);
   return accepted;
}
static bool valid_pin(const char *spki) {
   if (!spki || !g_str_has_prefix(spki, "sha256//")) return false;
   const char *encoded = spki + strlen("sha256//");
   if (strlen(encoded) != 44) return false;
   gsize n = 0;
   guchar *decoded = g_base64_decode(encoded, &n);
   char *canonical = decoded ? g_base64_encode(decoded, n) : NULL;
   bool valid = decoded && n == 32 && canonical && !strcmp(encoded, canonical);
   g_free(decoded);
   g_free(canonical);
   return valid;
}
bool rr_http_perform_pinned(const rr_http_request_t *request,
                            rr_http_response_t *response, const char *sha256_spki) {
   if (!response) return false;
   memset(response, 0, sizeof(*response));
   if (!request || !request->url || !g_str_has_prefix(request->url, "https://") ||
       !valid_pin(sha256_spki)) {
      response->error = g_strdup("Invalid pinned HTTPS request");
      return false;
   }
   g_mutex_lock(&backend_lock);
   rr_http_backend_perform_pinned_fn pinned = pinned_backend;
   g_mutex_unlock(&backend_lock);
   if (!pinned && g_once_init_enter(&autoload_attempted)) {
      rr_autoload_optional_module("librustyaxe-http-curl");
      g_once_init_leave(&autoload_attempted, 1);
   }
   g_mutex_lock(&backend_lock);
   pinned = pinned_backend;
   g_mutex_unlock(&backend_lock);
   if (!pinned) {
      response->error = g_strdup("HTTP backend cannot enforce SPKI pinning; request refused");
      return false;
   }
   return pinned(request, response, sha256_spki);
}

void rr_http_response_clear(rr_http_response_t *response) {
   if (!response) return;
   g_free(response->body);
   g_free(response->content_type);
   g_free(response->etag);
   g_free(response->last_modified);
   g_free(response->error);
   memset(response, 0, sizeof(*response));
}

bool rr_http_perform_extended(const rr_http_request_t *request, rr_http_response_t *response,
                              rr_http_header_fn on_header, void *header_user) {
   if (!response) return false;
   memset(response, 0, sizeof(*response));
   if (!request || !request->url) {
      response->error = g_strdup("Invalid HTTP request");
      return false;
   }
   g_mutex_lock(&backend_lock);
   rr_http_backend_perform_fn backend = active_backend;
   rr_http_backend_perform_extended_fn extended = extended_backend;
   g_mutex_unlock(&backend_lock);
   if (!backend && !extended && g_once_init_enter(&autoload_attempted)) {
      /* Preloaded providers take precedence; curl is the optional default. */
      rr_autoload_optional_module("librustyaxe-http-curl");
      g_once_init_leave(&autoload_attempted, 1);
   }
   g_mutex_lock(&backend_lock);
   backend = active_backend;
   extended = extended_backend;
   g_mutex_unlock(&backend_lock);
   if (extended) return extended(request, response, on_header, header_user);
   if (on_header) {
      response->error = g_strdup("HTTP backend does not support response headers");
      return false;
   }
   if (!backend) {
      response->error = g_strdup("No HTTP backend available (install librustyaxe-http-curl)");
      return false;
   }
   return backend(request, response);
}
bool rr_http_perform(const rr_http_request_t *request, rr_http_response_t *response) {
   return rr_http_perform_extended(request, response, NULL, NULL);
}

/* HTTP-date is English and always UTC; avoid process locale/timezone changes. */
gint64 rr_http_parse_date(const char *value) {
   if (!value) return -1;
   int day = 0, year = 0, hour = 0, minute = 0, second = 0;
   char weekday[20] = {0}, month[4] = {0}, zone[8] = {0};
   const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun",
                                  "Jul","Aug","Sep","Oct","Nov","Dec"};
   int n = sscanf(value, "%19[^,], %d %3s %d %d:%d:%d %7s",
                  weekday, &day, month, &year, &hour, &minute, &second, zone);
   if (n != 8 || strcmp(zone, "GMT")) {
      memset(weekday, 0, sizeof(weekday));
      n = sscanf(value, "%19[^,], %d-%3s-%d %d:%d:%d %7s",
                 weekday, &day, month, &year, &hour, &minute, &second, zone);
      if (n == 8 && !strcmp(zone, "GMT") && year < 100)
         year += year < 70 ? 2000 : 1900;
      else if (n != 8 || strcmp(zone, "GMT")) {
         memset(weekday, 0, sizeof(weekday));
         memset(zone, 0, sizeof(zone));
         n = sscanf(value, "%19s %3s %d %d:%d:%d %d",
                    weekday, month, &day, &hour, &minute, &second, &year);
         if (n != 7) return -1;
      }
   }
   int m = 0;
   for (int i = 0; i < 12; i++)
      if (!g_ascii_strcasecmp(month, months[i])) { m = i + 1; break; }
   if (!m || year < 1 || year > 9999 || hour < 0 || hour > 23 ||
       minute < 0 || minute > 59 || second < 0 || second > 59) return -1;
   GDateTime *date = g_date_time_new_utc(year, m, day, hour, minute, second);
   if (!date) return -1;
   gint64 timestamp = g_date_time_to_unix(date);
   g_date_time_unref(date);
   return timestamp;
}

typedef struct {
   GPtrArray *lines;
   char *location;
   size_t bytes;
   bool overflow;
} redirect_headers_t;

static void redirect_header(const char *line, size_t n, void *opaque) {
   redirect_headers_t *h = opaque;
   if (n >= 5 && !memcmp(line, "HTTP/", 5)) {
      g_ptr_array_set_size(h->lines, 0);
      g_clear_pointer(&h->location, g_free);
      h->bytes = 0;
   }
   if (n > 65536 || h->bytes > 65536 - n) {
      h->overflow = true;
      return;
   }
   h->bytes += n;
   g_ptr_array_add(h->lines, g_strndup(line, n));
   if (n >= 9 && !g_ascii_strncasecmp(line, "Location:", 9)) {
      g_free(h->location);
      h->location = g_strstrip(g_strndup(line + 9, n - 9));
   }
}

bool rr_http_perform_redirects(const rr_http_request_t *request,
    rr_http_response_t *response, unsigned max_redirects,
    rr_http_header_fn on_header, void *header_user) {
   if (!response) return false;
   memset(response, 0, sizeof(*response));
   if (!request || !request->url || (request->method && strcmp(request->method, "GET")) ||
       request->header_count || request->body_length || request->content_type ||
       max_redirects > 10) {
      response->error = g_strdup("Invalid public GET redirect request");
      return false;
   }
   rr_http_request_t req = *request;
   char *url = g_strdup(req.url);
   const gint64 start = g_get_monotonic_time();
   const long budget = req.timeout_ms > 0 ? req.timeout_ms : 25000;
   bool ok = false;
   redirect_headers_t h = { .lines = g_ptr_array_new_with_free_func(g_free) };
   for (unsigned hop = 0;; hop++) {
      GUri *uri = g_uri_parse(url, G_URI_FLAGS_NONE, NULL);
      const char *scheme = uri ? g_uri_get_scheme(uri) : NULL;
      bool https = !g_strcmp0(scheme, "https");
      bool valid = uri && g_uri_get_host(uri) && !g_uri_get_userinfo(uri) &&
                   (https || (req.allow_http && !g_strcmp0(scheme, "http"))) &&
                   strlen(url) <= 4096;
      if (uri) g_uri_unref(uri);
      gint64 elapsed = (g_get_monotonic_time() - start) / 1000;
      if (!valid || elapsed >= budget) {
         response->error = g_strdup("Invalid redirect target or timeout");
         break;
      }
      if (https) req.allow_http = false;
      req.url = url;
      req.timeout_ms = budget - elapsed;
      g_ptr_array_set_size(h.lines, 0);
      g_clear_pointer(&h.location, g_free);
      h.bytes = 0;
      h.overflow = false;
      ok = rr_http_perform_extended(&req, response, redirect_header, &h);
      if (!ok) break;
      if (h.overflow) {
         ok = false;
         response->error = g_strdup("HTTP response headers exceed limit");
         break;
      }
      long status = response->status;
      if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) {
         if (on_header) for (guint i = 0; i < h.lines->len; i++) {
            const char *line = g_ptr_array_index(h.lines, i);
            on_header(line, strlen(line), header_user);
         }
         break;
      }
      if (hop >= max_redirects || !h.location || !*h.location) {
         ok = false;
         response->error = g_strdup("HTTP redirect limit or missing Location");
         break;
      }
      char *next = g_uri_resolve_relative(url, h.location, G_URI_FLAGS_NONE, NULL);
      rr_http_response_clear(response);
      if (!next) {
         ok = false;
         response->error = g_strdup("Invalid HTTP Location");
         break;
      }
      /* Validators belong to the previous URL, not the redirect target. */
      req.if_none_match = NULL;
      req.if_modified_since = NULL;
      g_free(url);
      url = next;
      ok = false;
   }
   g_ptr_array_unref(h.lines);
   g_free(h.location);
   g_free(url);
   return ok;
}
