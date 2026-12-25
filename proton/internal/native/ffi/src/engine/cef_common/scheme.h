#ifndef PROTON_ENGINE_CEF_COMMON_SCHEME_H
#define PROTON_ENGINE_CEF_COMMON_SCHEME_H

#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_request_capi.h"
#include "include/capi/cef_resource_handler_capi.h"
#include "include/capi/cef_scheme_capi.h"

#include "../../proton_engine.h"
#include "window_state.h"

#include <stddef.h>

typedef struct proton_engine_resource_handler proton_engine_resource_handler_t;
/* Runtime-owned; includes handlers awaiting open. The resource lock guards
   both the list and detachment. CEF references may outlive this owner. */
typedef struct {
  proton_engine_resource_handler_t *head;
  int closed;
} proton_engine_resource_requests_t;

proton_engine_resource_requests_t *proton_engine_runtime_resource_requests(
    proton_engine_runtime_t *runtime);
/* Called with the window lock held; the result is borrowed. */
proton_engine_resource_requests_t *proton_engine_contents_resource_requests(
    proton_engine_window_t *window, proton_engine_view_t *view);

/* Application resources are requested by CEF's IO thread and resolved by the
   MoonBit runtime. The handler retains CEF's continuation while the request is
   pending; native callbacks only enqueue events and never enter MoonBit. */

cef_resource_handler_t *CEF_CALLBACK proton_engine_scheme_create(
    cef_scheme_handler_factory_t *self,
    cef_browser_t *browser,
    cef_frame_t *frame,
    const cef_string_t *scheme_name,
    cef_request_t *request);

/* Completes one pending request. The handler copies `mime_type` and `data`
   before resuming CEF, so the caller retains ownership of both buffers. */
int32_t proton_engine_complete_resource_request(
    proton_engine_runtime_t *runtime, int64_t request_id, int32_t status,
    const char *mime_type, const void *data, size_t data_len);
/* Completes one pending request by streaming a validated regular file directly
   from an OS file handle into CEF's read buffers without full-file intermediate
   heap copies, emitting HTTP ETag/Cache-Control headers and answering matching
   conditional If-None-Match requests with 304 Not Modified. */
int32_t proton_engine_complete_resource_file(
    proton_engine_runtime_t *runtime, int64_t request_id,
    const char *mime_type, const char *file_path);
void proton_engine_cancel_resource_requests(proton_engine_runtime_t *runtime);

/* Declares proton:// to Chromium. Call from on_register_custom_schemes; the
   HTTPS origin needs no declaration because https is already standard. */
void proton_engine_register_app_custom_schemes(
    cef_scheme_registrar_t *registrar);

/* Binds `factory` to proton:// and to the HTTPS application origin. Returns 0
   if either registration is refused. */
int proton_engine_register_app_scheme_factory(
    cef_scheme_handler_factory_t *factory);

#endif
