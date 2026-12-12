/* SPDX-License-Identifier: MIT */
/* Nonblocking HTTP request ownership, independent of curl or any backend.
 * The caller may poll/release on an audio event loop without joining. */
#include <librustyaxe/http.client.h>
#include <glib.h>
#include <string.h>

struct rr_http_async {
   rr_http_request_t request;
   rr_http_response_t response;
   gint refs, done, cancelled;
   bool success;
};

static void destroy_job(rr_http_async_t *job) {
   if (!job) return;
   g_free((void *)job->request.url);
   g_free((void *)job->request.method);
   g_free((void *)job->request.body);
   g_free((void *)job->request.content_type);
   g_free((void *)job->request.user_agent);
   g_free((void *)job->request.proxy);
   g_free((void *)job->request.ca_file);
   g_free((void *)job->request.if_none_match);
   g_free((void *)job->request.if_modified_since);
   if (job->request.headers) {
      for (size_t i = 0; i < job->request.header_count; i++)
         g_free((void *)job->request.headers[i]);
      g_free((void *)job->request.headers);
   }
   rr_http_response_clear(&job->response);
   g_free(job);
}
static void release_job(rr_http_async_t *job) {
   if (g_atomic_int_dec_and_test(&job->refs)) destroy_job(job);
}
static gpointer worker(gpointer data) {
   rr_http_async_t *job = data;
   job->success = rr_http_perform(&job->request, &job->response);
   g_atomic_int_set(&job->done, 1);
   release_job(job);
   return NULL;
}
rr_http_async_t *rr_http_async_start(const rr_http_request_t *request) {
   if (!request || !request->url || strlen(request->url) > 4096 ||
       request->header_count > 64 || request->body_length > 8u * 1024u * 1024u ||
       (request->body_length && !request->body) ||
       (request->header_count && !request->headers)) return NULL;
   rr_http_async_t *job = g_new0(rr_http_async_t, 1);
   job->refs = 2; /* owner + detached worker */
   job->request = *request;
   job->request.url = g_strdup(request->url);
   job->request.method = g_strdup(request->method);
   job->request.content_type = g_strdup(request->content_type);
   job->request.user_agent = g_strdup(request->user_agent);
   job->request.proxy = g_strdup(request->proxy);
   job->request.ca_file = g_strdup(request->ca_file);
   job->request.if_none_match = g_strdup(request->if_none_match);
   job->request.if_modified_since = g_strdup(request->if_modified_since);
   job->request.body = request->body_length ? g_memdup2(request->body, request->body_length) : NULL;
   if (request->header_count) {
      char **headers = g_new0(char *, request->header_count);
      for (size_t i = 0; i < request->header_count; i++) {
         if (!request->headers[i] || strpbrk(request->headers[i], "\r\n")) {
            job->request.headers = (const char *const *)headers;
            job->request.header_count = i;
            job->refs = 1;
            release_job(job);
            return NULL;
         }
         headers[i] = g_strdup(request->headers[i]);
      }
      job->request.headers = (const char *const *)headers;
   }
   job->request.cancelled = &job->cancelled;
   GError *error = NULL;
   GThread *thread = g_thread_try_new("axe-http", worker, job, &error);
   if (!thread) {
      g_clear_error(&error);
      job->refs = 1;
      release_job(job);
      return NULL;
   }
   g_thread_unref(thread); /* never join on a media/event-loop thread */
   return job;
}
bool rr_http_async_ready(const rr_http_async_t *job) {
   return job && g_atomic_int_get(&((rr_http_async_t *)job)->done) != 0;
}
void rr_http_async_cancel(rr_http_async_t *job) {
   if (job) g_atomic_int_set(&job->cancelled, 1);
}
void rr_http_async_dispose(rr_http_async_t *job) {
   if (!job) return;
   rr_http_async_cancel(job);
   release_job(job); /* worker owns remaining reference until finished */
}
bool rr_http_async_take(rr_http_async_t *job, rr_http_response_t *response, bool *success) {
   if (!job || !response || !rr_http_async_ready(job)) return false;
   *response = job->response;
   memset(&job->response, 0, sizeof(job->response));
   if (success) *success = job->success;
   release_job(job);
   return true;
}
