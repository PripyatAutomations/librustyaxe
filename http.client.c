/* SPDX-License-Identifier: MIT */
#include <librustyaxe/http.client.h>
#include <librustyaxe/module.h>
#include <glib.h>
#include <string.h>

static GMutex backend_lock;
static rr_http_backend_perform_fn active_backend;
static rr_http_backend_perform_extended_fn extended_backend;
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
