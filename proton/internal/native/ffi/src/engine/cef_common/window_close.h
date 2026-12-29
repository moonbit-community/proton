#ifndef PROTON_ENGINE_CEF_COMMON_WINDOW_CLOSE_H
#define PROTON_ENGINE_CEF_COMMON_WINDOW_CLOSE_H

// Included after the Windows or Linux window definition. Native frame close
// requests and Alloy DoClose share one pending application decision.
static inline int proton_engine_intercept_close(proton_engine_window_t *window) {
  // Forced destruction releases the public slot. No handler can reply then.
  if (window == NULL || window->destroy_requested || window->closed ||
      !window->close_interception_enabled || window->close_authorized) {
    return 0;
  }
  if (!window->close_request_pending) {
    if (++window->close_request_id == 0) {
      window->close_request_id = 1;
    }
    window->close_request_pending = 1;
    (void)proton_event_publish_window_close_requested(
        window->public_window_id, window->close_request_id);
#if defined(_WIN32)
    proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
#else
    proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
#endif
  }
  return 1;
}

#endif
