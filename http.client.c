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
