#ifndef PROTON_ENGINE_CEF_COMMON_PAGE_COMMANDS_H
#define PROTON_ENGINE_CEF_COMMON_PAGE_COMMANDS_H

#include "browser_session.h"
#include "message.h"
#include "window_state.h"

/* Compiled once by the active platform's window implementation. The platform
   owns the window and view layouts. A page command borrows their browser and
   session only for this synchronous call, inside a local pool on macOS. */
#ifdef __OBJC__
#define PROTON_PAGE_AUTORELEASE_POOL @autoreleasepool
#else
#define PROTON_PAGE_AUTORELEASE_POOL
#endif

static cef_browser_t *proton_page_browser(void *target, int32_t is_view) {
  return is_view ? proton_engine_view_browser(target)
                 : proton_engine_window_browser(target);
}

static cef_browser_t *proton_page_live_browser(void *target, int32_t is_view) {
  if (is_view && target != NULL && ((proton_engine_view_t *)target)->closed) {
    return NULL;
  }
  return proton_page_browser(target, is_view);
}

static proton_browser_session_t *proton_page_session(void *target, int32_t is_view) {
  if (target == NULL) return NULL;
  return is_view ? ((proton_engine_view_t *)target)->browser_session
                 : ((proton_engine_window_t *)target)->browser_session;
}

int32_t proton_engine_contents_eval(
    void *target, int32_t is_view,
    const char *script, const char *source_url, char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_live_browser(target, is_view);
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
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_live_browser(target, is_view);
    proton_browser_session_t *session = proton_page_session(target, is_view);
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
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_live_browser(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_stop_find_in_page(browser, clear_selection, error, error_len);
  }
}

int32_t proton_engine_contents_perform_browser_operation(
    void *target, int32_t is_view, int32_t operation,
    char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_live_browser(target, is_view);
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (browser == NULL || session == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_perform_browser_operation(
        session, browser, operation, error, error_len);
  }
}

int32_t proton_engine_contents_cancel_download(
    void *target, int32_t is_view, int32_t download_id,
    char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_live_browser(target, is_view);
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (browser == NULL || session == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_cancel_download(session, download_id, error, error_len);
  }
}

int32_t proton_engine_contents_download_url(
    void *target, int32_t is_view, const char *url, char *error,
    size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_download_url(browser, url, error, error_len);
  }
}

int32_t proton_engine_contents_print(
    void *target, int32_t is_view, char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_print(browser, error, error_len);
  }
}

int32_t proton_engine_contents_print_to_pdf(
    void *target, int32_t is_view, const char *path, int32_t landscape,
    int32_t print_background, double scale, double paper_width,
    double paper_height, int32_t prefer_css_page_size, int32_t margin_type,
    double margin_top, double margin_right, double margin_bottom,
    double margin_left, const char *page_ranges,
    int32_t display_header_footer, const char *header_template,
    const char *footer_template, int32_t generate_tagged_pdf,
    int32_t generate_document_outline, int32_t *out_request_id,
    char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    cef_browser_t *browser = proton_page_browser(target, is_view);
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (browser == NULL) {
      proton_engine_set_message(error, error_len, "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_print_to_pdf(
        session, browser, path, landscape,
        print_background, scale, paper_width, paper_height,
        prefer_css_page_size, margin_type, margin_top, margin_right,
        margin_bottom, margin_left, page_ranges, display_header_footer,
        header_template, footer_template, generate_tagged_pdf,
        generate_document_outline, out_request_id, error, error_len);
  }
}

int32_t proton_engine_contents_get_browser_url(
    void *target, int32_t is_view, char *buffer, int32_t buffer_len,
    int32_t *out_required_len, char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (session == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser session is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    int32_t status = proton_browser_session_copy_url(
        session, buffer, buffer_len, out_required_len);
    if (status != PROTON_OK) {
      proton_engine_set_message(error, error_len,
                                "browser URL buffer is too small");
    }
    return status;
  }
}

int32_t proton_engine_contents_get_browser_title(
    void *target, int32_t is_view, char *buffer, int32_t buffer_len,
    int32_t *out_required_len, char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (session == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser session is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    int32_t status = proton_browser_session_copy_title(
        session, buffer, buffer_len, out_required_len);
    if (status != PROTON_OK) {
      proton_engine_set_message(error, error_len,
                                "browser title buffer is too small");
    }
    return status;
  }
}

int32_t proton_engine_contents_get_browser_loading(
    void *target, int32_t is_view, int32_t *out_is_loading, char *error,
    size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (session == NULL || out_is_loading == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser session and loading output are required");
      return PROTON_ERR_INVALID_ARGUMENT;
    }
    *out_is_loading = proton_browser_session_is_loading(session);
    return PROTON_OK;
  }
}

int32_t proton_engine_contents_respond_browser_request(
    void *target, int32_t is_view, uint64_t request_id, const char *action,
    const char *path,
    char *error, size_t error_len) {
  PROTON_PAGE_AUTORELEASE_POOL {
    proton_browser_session_t *session = proton_page_session(target, is_view);
    if (session == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser session is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    return proton_browser_session_respond(session, request_id,
                                          action, path, error, error_len);
  }
}

#undef PROTON_PAGE_AUTORELEASE_POOL

#endif
