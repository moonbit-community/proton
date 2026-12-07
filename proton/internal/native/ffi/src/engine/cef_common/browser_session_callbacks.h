#ifndef PROTON_ENGINE_CEF_COMMON_BROWSER_SESSION_CALLBACKS_H
#define PROTON_ENGINE_CEF_COMMON_BROWSER_SESSION_CALLBACKS_H

#include "browser_session.h"

/* Each platform client resolves the browser to its main or child session. */
static proton_browser_session_t *proton_engine_contents_session(cef_browser_t *browser);

static int CEF_CALLBACK proton_engine_on_before_browse(
    cef_request_handler_t *self, cef_browser_t *browser, cef_frame_t *frame,
    cef_request_t *request, int user_gesture, int is_redirect) {
  (void)self;
  return proton_browser_session_before_browse(
      proton_engine_contents_session(browser), frame, request,
      user_gesture, is_redirect);
}

static int CEF_CALLBACK proton_engine_on_open_url_from_tab(
    cef_request_handler_t *self, cef_browser_t *browser, cef_frame_t *frame,
    const cef_string_t *target_url,
    cef_window_open_disposition_t target_disposition, int user_gesture) {
  (void)self;
  (void)frame;
  return proton_browser_session_open_url_from_tab(
      proton_engine_contents_session(browser), target_url,
      target_disposition, user_gesture);
}

static int CEF_CALLBACK proton_engine_on_certificate_error(
    cef_request_handler_t *self, cef_browser_t *browser,
    cef_errorcode_t cert_error, const cef_string_t *request_url,
    cef_sslinfo_t *ssl_info, cef_callback_t *callback) {
  (void)self;
  (void)ssl_info;
  return proton_browser_session_certificate_error(
      proton_engine_contents_session(browser), cert_error,
      request_url, callback);
}

static int CEF_CALLBACK proton_engine_can_download(
    cef_download_handler_t *self, cef_browser_t *browser,
    const cef_string_t *url, const cef_string_t *request_method) {
  (void)self;
  (void)url;
  (void)request_method;
  return proton_browser_session_can_download(
      proton_engine_contents_session(browser));
}

static int CEF_CALLBACK proton_engine_on_before_download(
    cef_download_handler_t *self, cef_browser_t *browser,
    cef_download_item_t *download_item, const cef_string_t *suggested_name,
    cef_before_download_callback_t *callback) {
  (void)self;
  return proton_browser_session_before_download(
      proton_engine_contents_session(browser), download_item,
      suggested_name, callback);
}

static void CEF_CALLBACK proton_engine_on_download_updated(
    cef_download_handler_t *self, cef_browser_t *browser,
    cef_download_item_t *download_item,
    cef_download_item_callback_t *callback) {
  (void)self;
  proton_browser_session_download_updated(
      proton_engine_contents_session(browser), download_item,
      callback);
}

static int CEF_CALLBACK proton_engine_on_media_permission(
    cef_permission_handler_t *self, cef_browser_t *browser,
    cef_frame_t *frame, const cef_string_t *requesting_origin,
    uint32_t requested_permissions, cef_media_access_callback_t *callback) {
  (void)self;
  (void)frame;
  return proton_browser_session_media_permission(
      proton_engine_contents_session(browser), requesting_origin,
      requested_permissions, callback);
}

#endif
