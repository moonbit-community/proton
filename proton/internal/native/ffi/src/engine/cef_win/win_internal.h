#ifndef PROTON_ENGINE_CEF_WIN_INTERNAL_H
#define PROTON_ENGINE_CEF_WIN_INTERNAL_H

/* Private contracts shared by the Windows engine translation units. */
#include "../../proton_engine.h"
#include "../../proton_event.h"
#include "../cef_common/bridge_client.h"
#include "../cef_common/browser_lifecycle.h"
#include "../cef_common/browser_session.h"
#include "../cef_common/view_events.h"
#include "../cef_common/window_state.h"
#include "../cef_common/scheme.h"
#include "../cef_common/cookie_cache.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../cef_common/ref_count.h"

#include "win_titlebar.h"

#define PROTON_ENGINE_WINDOW_CLASS L"ProtonNativeWindow"
#define PROTON_ENGINE_WM_DESTROY_SELF (WM_USER + 0x31)
#define PROTON_ENGINE_WM_DESTROY_CHILD (WM_USER + 0x32)
#ifndef WM_ENTERSIZEMODAL
#define WM_ENTERSIZEMODAL 0x0231
#endif
#ifndef WM_EXITSIZEMODAL
#define WM_EXITSIZEMODAL 0x0232
#endif

#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_process_handler_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_drag_handler_capi.h"
#include "include/capi/cef_download_handler_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_permission_handler_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/capi/cef_render_process_handler_capi.h"
#include "include/capi/cef_request_handler_capi.h"
#include "include/capi/cef_scheme_capi.h"

typedef struct proton_engine_client proton_engine_client_t;

struct proton_engine_runtime {
  int owns_cef_runtime;
  int headless;
  int accessibility_mode;
  /* Set once by the first asset document and never changed, so every window
     in a runtime resolves application resources against the same root. */
  proton_engine_bridge_requests_t *bridge_requests;
  proton_engine_resource_requests_t resource_requests;
  proton_cookie_get_state_t *cookie_requests;
  CRITICAL_SECTION wakeup_lock;
  int wakeup_lock_initialized;
  HANDLE wakeup_write;
  int wakeup_active;
  char wakeup_path[256];
  char dialog_ok_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  char dialog_cancel_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  proton_menu_bar_t *menu_definition;
  proton_browser_registry_t *browsers;
};

void proton_engine_runtime_accessibility_requested(
    proton_engine_runtime_t *runtime);

/* Registers PROTON_ENGINE_WINDOW_CLASS with the real window procedure. Window
 * creation calls this on demand; the window-geometry tests call it to drive a
 * synthetic WM_DPICHANGED through that same procedure. */
void proton_engine_register_window_class(void);

struct proton_engine_window {
  HWND hwnd;
  proton_engine_runtime_t *runtime;
  proton_window_id_t public_window_id;
  proton_browser_lifecycle_t *browser_lifecycle;
  proton_engine_bridge_host_t *bridge;
  /* Logical frame dimensions, including fixed-size tracking constraints.
   * HWND/CEF rectangles and saved WINDOWPLACEMENT remain physical pixels. */
  int width;
  int height;
  int headless;
  int headless_hidden;
  int osr_popup_visible;
  cef_rect_t osr_popup_rect;
  int size_hint;
  int resizable;
  int movable;
  int minimizable;
  int maximizable;
  int closable;
  int focusable;
  /* Zero selects the main browser; view ids avoid retaining a closed HWND. */
  uint64_t focused_view_id;
  int fullscreenable;
  int ignore_mouse_events;
  int ignore_mouse_forward;
  int enabled;
  HWND parent_hwnd;
  int modal_parent;
  HICON window_icon;
  /* Taskbar thumbnail-toolbar state. The button slots are claimed once, so the
     engine only needs to remember that they exist and which identifier each
     slot reports back on a click. */
  int thumbar_buttons_added;
  char *thumbar_ids[PROTON_THUMBAR_MAX_BUTTONS];
  int has_background_color;
  uint32_t background_color;
  HBRUSH background_brush;
  int min_width;
  int min_height;
  int max_width;
  int max_height;
  double aspect_ratio;
  int titlebar_overlay;
  proton_win_custom_titlebar_t custom_titlebar;
  HWND titlebar_buttons[3];
  wchar_t titlebar_minimize_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  wchar_t titlebar_maximize_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  wchar_t titlebar_restore_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  wchar_t titlebar_close_label[PROTON_ENGINE_MAX_LABEL_BYTES];
  LRESULT titlebar_hot_button;
  LRESULT titlebar_pressed_button;
  proton_window_theme_preference_t theme_preference;
  proton_window_theme_t current_theme;
  int fullscreen;
  int always_on_top;
  int zoom_percent;
  DWORD windowed_style;
  WINDOWPLACEMENT windowed_placement;
  proton_win_titlebar_region_t *draggable_regions;
  size_t draggable_region_count;
  int draggable_regions_reported;
  int close_interception_enabled;
  int close_authorized;
  int close_request_pending;
  uint64_t close_request_id;
  proton_browser_session_t *browser_session;
  int destroy_requested;
  int closed;
  /* Win32 keeps DispatchMessageW inside its native move/size loop until the
   * pointer is released. CEF still needs one pump per resize in that loop. */
  int sizing_modal_loop;
  struct proton_engine_view *views;
  int finalize_queued;
  HMENU app_menu;
  proton_menu_bar_t *app_menu_definition;
  void *app_menu_bindings;
  size_t app_menu_binding_count;
  struct proton_engine_window *next;
};

void proton_engine_dialog_cancel_runtime(proton_engine_runtime_t *runtime);
void proton_engine_dialog_cancel_window(proton_engine_window_t *window);
void proton_engine_signal_wait_source(proton_engine_runtime_t *runtime,
                                      uint32_t ready_mask);
void proton_engine_browser_signal(void *user_data);
int proton_engine_browser_id(cef_browser_t *browser);
proton_browser_lifecycle_t *proton_engine_browser_lifecycle(
    cef_browser_t *browser);
void proton_engine_window_defer_free(proton_engine_window_t *window);
int proton_engine_browser_hwnd_is_focused(HWND browser_hwnd);
void proton_win_menu_dispatch_command(proton_engine_window_t *window,
                                      UINT command_id);
int32_t proton_win_menu_apply_to_window(
    proton_engine_window_t *window, const proton_menu_bar_t *menu_bar,
    char *error, size_t error_len);
void proton_win_menu_cleanup_window(proton_engine_window_t *window);

cef_life_span_handler_t *CEF_CALLBACK
proton_engine_client_get_life_span_handler(cef_client_t *self);
cef_load_handler_t *CEF_CALLBACK
proton_engine_client_get_load_handler(cef_client_t *self);
cef_display_handler_t *CEF_CALLBACK
proton_engine_client_get_display_handler(cef_client_t *self);
cef_render_handler_t *CEF_CALLBACK
proton_engine_client_get_render_handler(cef_client_t *self);

void proton_engine_view_handlers_init(void);
int CEF_CALLBACK proton_engine_do_close(cef_life_span_handler_t *self,
                                        cef_browser_t *browser);
void CEF_CALLBACK proton_engine_on_title_change(
    cef_display_handler_t *self,
    cef_browser_t *browser,
    const cef_string_t *title);
void proton_engine_window_finalize_if_ready(proton_engine_window_t *window);
void proton_engine_view_finalize_if_ready(proton_engine_view_t *view);
void proton_engine_window_close_views(proton_engine_window_t *window);
void proton_engine_window_collect_views(proton_engine_window_t *window);
void proton_engine_window_free_views(proton_engine_window_t *window);
void proton_engine_window_layout_views(proton_engine_window_t *window);

typedef struct {
  cef_app_t app;
  proton_engine_ref_counted_t refs;
} proton_engine_app_t;

typedef struct {
  cef_browser_process_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_browser_process_handler_t;

typedef struct {
  cef_render_process_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_render_process_handler_t;

typedef struct {
  cef_v8_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_v8_handler_t;

typedef struct {
  cef_load_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_load_handler_t;

typedef struct {
  cef_life_span_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_life_span_handler_t;

typedef struct {
  cef_drag_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_drag_handler_t;

typedef struct {
  cef_request_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_request_handler_t;

typedef struct {
  cef_download_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_download_handler_t;

typedef struct {
  cef_permission_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_permission_handler_t;

typedef struct {
  cef_render_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_render_handler_t;

typedef struct {
  cef_display_handler_t handler;
  proton_engine_ref_counted_t refs;
} proton_engine_display_handler_t;

typedef struct {
  cef_scheme_handler_factory_t factory;
  proton_engine_ref_counted_t refs;
} proton_engine_scheme_factory_t;

struct proton_engine_client {
  cef_client_t client;
  proton_engine_ref_counted_t refs;
  proton_browser_lifecycle_t *browser_lifecycle;
  // Immutable startup rules; retained independently of the UI owner.
  proton_web_request_config_t *web_request_config;
  proton_window_id_t contents_window_id;
  proton_view_id_t contents_view_id;
};

/* A web contents view: an extra child browser hosted inside a window's client
   area, positioned in top-left client coordinates. The struct is owned by the
   window's view list and freed only from proton_engine_window_free, so native
   ABI view slots can never hold a dangling pointer regardless of how the view
   was closed. */
struct proton_engine_view {
  proton_engine_window_t *window;
  proton_browser_lifecycle_t *browser_lifecycle;
  HWND hwnd;
  int32_t x;
  int32_t y;
  int32_t width;
  int32_t height;
  int32_t z_order;
  int32_t zoom_percent;
  int audio_muted;
  int visible;
  uint64_t native_id;
  char initial_url[PROTON_ENGINE_MAX_URL_BYTES];
  proton_browser_session_t *browser_session;
  proton_view_events_t *events;
  int has_background_color;
  uint32_t background_color;
  int finalize_after_browser_close;
  int finalized;
  int released;
  int closed;
  struct proton_engine_view *next;
};

void proton_engine_set_scheduled_pump_delay_ms(int64_t delay_ms);
void proton_engine_pump_cef_message_loop(void);
int proton_engine_runtime_initialized(void);
int32_t proton_engine_runtime_remote_debugging_port(void);
const proton_engine_runtime_config_t *proton_engine_initializing_config(void);
proton_engine_window_t *proton_engine_windows_head(void);
void proton_engine_window_list_add(proton_engine_window_t *window);
void proton_engine_window_list_remove(proton_engine_window_t *window);
void proton_engine_init_app(void);
cef_app_t *proton_engine_cef_app(void);
void proton_engine_check_cef_api_hash(void);
void proton_engine_set_command_line_paths(
    const proton_engine_runtime_config_t *config);
int proton_engine_register_scheme_factory(void);
void proton_engine_free_closed_windows(void);
int proton_engine_closed_windows_ready_for_shutdown(void);
void proton_engine_overlay_subclass_browser(proton_engine_window_t *window,
                                           HWND browser_hwnd);
void proton_engine_overlay_clip_browser(proton_engine_window_t *window,
                                       HWND browser_hwnd);
int proton_engine_overlay_frame_top_thickness(HWND hwnd);
HRESULT proton_engine_overlay_apply_frame(proton_engine_window_t *window);
int proton_engine_overlay_controls_rect(const proton_engine_window_t *window,
                                        RECT *out);
void proton_engine_custom_titlebar_layout(proton_engine_window_t *window);
int proton_engine_custom_titlebar_click(proton_engine_window_t *window,
                                        HWND button);
int proton_engine_custom_titlebar_mouse(proton_engine_window_t *window,
                                        UINT msg, WPARAM wparam, LPARAM lparam);
void proton_engine_custom_titlebar_relayout(proton_engine_window_t *window);
LRESULT proton_engine_overlay_hit_test(HWND hwnd, LPARAM lparam);
void proton_engine_resize_browser(proton_engine_window_t *window,
                                  int width,
                                  int height);
proton_engine_client_t *proton_engine_client_new(
    proton_browser_lifecycle_t *browser_lifecycle,
    proton_web_request_config_t *web_request_config);
cef_client_t *proton_engine_browser_client_factory(
    void *context, proton_browser_lifecycle_t *browser_lifecycle);
int CEF_CALLBACK proton_engine_client_release(cef_base_ref_counted_t *base);
int proton_engine_utf8_to_wide(const char *value,
                               wchar_t *buffer,
                               int buffer_len);

#endif
