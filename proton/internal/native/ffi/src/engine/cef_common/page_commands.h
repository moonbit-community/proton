#ifndef PROTON_ENGINE_CEF_COMMON_PAGE_COMMANDS_H
#define PROTON_ENGINE_CEF_COMMON_PAGE_COMMANDS_H

#include "browser_session.h"
#include "message.h"
#include "window_state.h"

/* Compiled once by the active platform's window implementation. The platform
   owns the window and view layouts. A page command borrows their browser and
   session only for this synchronous call, inside a local pool on macOS. */
static cef_browser_t *proton_page_browser(void *target, int32_t is_view) {
  if (is_view) {
    proton_engine_view_t *view = target;
    return view->closed ? NULL : proton_engine_view_browser(view);
  }
  return proton_engine_window_browser(target);
}

int32_t proton_engine_contents_eval(
    void *target, int32_t is_view,
    const char *script, const char *source_url, char *error, size_t error_len) {
#ifdef __OBJC__
  @autoreleasepool
#endif
  {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_eval(browser, script, source_url, error, error_len);
  }
}

int32_t proton_engine_contents_find_in_page(
    void *target, int32_t is_view,
    const char *text, int32_t forward, int32_t match_case,
    int32_t find_next, int32_t *out_request_id, char *error, size_t error_len) {
#ifdef __OBJC__
  @autoreleasepool
#endif
  {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    proton_browser_session_t *session =
        is_view ? ((proton_engine_view_t *)target)->browser_session
                : ((proton_engine_window_t *)target)->browser_session;
    if (browser == NULL || session == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_find_in_page(session, browser, text, forward, match_case,
                                      find_next, out_request_id, error, error_len);
  }
}

int32_t proton_engine_contents_stop_find_in_page(
    void *target, int32_t is_view,
    int32_t clear_selection, char *error, size_t error_len) {
#ifdef __OBJC__
  @autoreleasepool
#endif
  {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_stop_find_in_page(browser, clear_selection, error, error_len);
  }
}

#endif
