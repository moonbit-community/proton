#if defined(__linux__)

#include "linux_internal.h"
#include "../../proton_config.h"
#include "../../proton_event.h"

#include "../cef_common/bridge_request.h"
#include "../cef_common/bridge_renderer.h"
#include "../cef_common/browser_session.h"
#include "../cef_common/message.h"
#include "../cef_common/page_commands.h"
#include "../cef_common/profile_storage.h"
#include "../cef_common/scheme.h"
#include "../cef_common/strings.h"
#include "../cef_common/view_events.h"

#include "include/cef_api_hash.h"
#include "include/capi/cef_app_capi.h"
#include "include/capi/cef_browser_process_handler_capi.h"
#include "include/capi/cef_browser_capi.h"
#include "include/capi/cef_client_capi.h"
#include "include/capi/cef_command_line_capi.h"
#include "include/capi/cef_display_handler_capi.h"
#include "include/capi/cef_drag_handler_capi.h"
#include "include/capi/cef_download_handler_capi.h"
#include "include/capi/cef_frame_capi.h"
#include "include/capi/cef_life_span_handler_capi.h"
#include "include/capi/cef_load_handler_capi.h"
#include "include/capi/cef_process_message_capi.h"
#include "include/capi/cef_permission_handler_capi.h"
#include "include/capi/cef_render_handler_capi.h"
#include "include/capi/cef_render_process_handler_capi.h"
#include "include/capi/cef_request_handler_capi.h"
#include "include/capi/cef_scheme_capi.h"
#include "include/capi/cef_values_capi.h"
#include "include/capi/cef_v8_capi.h"
#include "include/internal/cef_string.h"

#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>

#include <math.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int proton_engine_x11_is_same_or_descendant(Display *display,
                                                   Window candidate,
                                                   Window ancestor) {
  if (display == NULL || candidate == None || candidate == PointerRoot ||
      ancestor == None) {
    return 0;
  }
  if (candidate == ancestor) {
    return 1;
  }

  GdkDisplay *gdk_display = gdk_x11_lookup_xdisplay(display);
  if (gdk_display != NULL) {
    gdk_x11_display_error_trap_push(gdk_display);
  }
  int matched = 0;
  Window current = candidate;
  while (current != None) {
    if (current == ancestor) {
      matched = 1;
      break;
    }
    Window root = None;
    Window parent = None;
    Window *children = NULL;
    unsigned int child_count = 0;
    const int queried = XQueryTree(display, current, &root, &parent, &children,
                                   &child_count);
    if (children != NULL) {
      XFree(children);
    }
    if (!queried || parent == None || parent == current) {
      break;
    }
    current = parent;
  }
  if (gdk_display != NULL) {
    XSync(display, False);
    if (gdk_x11_display_error_trap_pop(gdk_display) != 0) {
      matched = 0;
    }
  }
  return matched;
}

int proton_engine_x11_window_is_focused(Display *display,
                                        Window browser_window) {
  if (display == NULL || browser_window == None) {
    return 0;
  }
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  return proton_engine_x11_is_same_or_descendant(display, focused,
                                                 browser_window);
}

static int proton_engine_window_x11_target_is_cached_frame(
    const proton_engine_window_t *window, Window target) {
  if (window == NULL || target == None || target == PointerRoot) {
    return 0;
  }
  return (window->x11_top_window != None &&
          target == window->x11_top_window) ||
         (window->x11_browser_host_window != None &&
          target == window->x11_browser_host_window) ||
         (window->x11_gdk_focus_window != None &&
          target == window->x11_gdk_focus_window);
}

void proton_engine_window_configure_x11_focus(proton_engine_window_t *window) {
  if (window == NULL || window->headless || window->window == NULL) {
    return;
  }
  GdkWindow *top_gdk_window = gtk_widget_get_window(window->window);
  if (top_gdk_window == NULL || !GDK_IS_X11_WINDOW(top_gdk_window)) {
    return;
  }
  GdkDisplay *gdk_display = gdk_window_get_display(top_gdk_window);
  Display *display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  if (gdk_display == NULL || display == NULL) {
    return;
  }
  const Window top_xid = GDK_WINDOW_XID(top_gdk_window);
  GdkWindow *host_gdk_window = window->browser_host != NULL
                                   ? gtk_widget_get_window(window->browser_host)
                                   : NULL;
  const Window host_xid =
      (host_gdk_window != NULL && GDK_IS_X11_WINDOW(host_gdk_window))
          ? GDK_WINDOW_XID(host_gdk_window)
          : None;
  window->x11_top_window = top_xid;
  window->x11_browser_host_window = host_xid;
  window->x11_gdk_focus_window = None;

  const Window overlay_input_xid =
      window->overlay_input_window != NULL &&
              GDK_IS_X11_WINDOW(window->overlay_input_window)
          ? GDK_WINDOW_XID(window->overlay_input_window)
          : None;

  gdk_x11_display_error_trap_push(gdk_display);
  // Remove WM_TAKE_FOCUS so window managers assign X11 focus directly to the
  // top-level instead of triggering GDK's redirection to its 1x1 focus window.
  Atom take_focus = XInternAtom(display, "WM_TAKE_FOCUS", False);
  Atom *protocols = NULL;
  int protocol_count = 0;
  if (take_focus != None &&
      XGetWMProtocols(display, top_xid, &protocols, &protocol_count) &&
      protocols != NULL) {
    int has_take_focus = 0;
    for (int i = 0; i < protocol_count; i++) {
      if (protocols[i] == take_focus) {
        has_take_focus = 1;
        break;
      }
    }
    if (has_take_focus) {
      Atom *filtered =
          (Atom *)malloc((size_t)protocol_count * sizeof(*filtered));
      if (filtered != NULL) {
        int filtered_count = 0;
        for (int i = 0; i < protocol_count; i++) {
          if (protocols[i] != take_focus) {
            filtered[filtered_count++] = protocols[i];
          }
        }
        (void)XSetWMProtocols(display, top_xid, filtered, filtered_count);
        free(filtered);
      }
    }
    XFree(protocols);
  }

  XWindowAttributes attributes;
  if (XGetWindowAttributes(display, top_xid, &attributes) &&
      (attributes.your_event_mask & FocusChangeMask) == 0) {
    XSelectInput(display, top_xid, attributes.your_event_mask | FocusChangeMask);
  }

  // Record GDK's 1x1 InputOnly focus window and ensure core FocusChangeMask so
  // focus placed there by gtk_window_present() or a WM still reaches our filter
  // without walking the X11 window tree on unrelated events.
  Window root = None;
  Window parent = None;
  Window *children = NULL;
  unsigned int child_count = 0;
  if (XQueryTree(display, top_xid, &root, &parent, &children, &child_count)) {
    for (unsigned int i = 0; i < child_count; i++) {
      if (children[i] == overlay_input_xid || children[i] == host_xid) {
        continue;
      }
      XWindowAttributes child_attributes;
      if (XGetWindowAttributes(display, children[i], &child_attributes) &&
          child_attributes.class == InputOnly &&
          child_attributes.width == 1 && child_attributes.height == 1) {
        window->x11_gdk_focus_window = children[i];
        if ((child_attributes.your_event_mask & FocusChangeMask) == 0) {
          XSelectInput(display, children[i],
                       child_attributes.your_event_mask | FocusChangeMask);
        }
        break;
      }
    }
    if (children != NULL) {
      XFree(children);
    }
  }
  XSync(display, False);
  gdk_x11_display_error_trap_pop_ignored(gdk_display);
}

static void proton_engine_window_remember_browser_focus(
    proton_engine_window_t *window) {
  if (window == NULL || window->headless || window->browser_host == NULL) {
    return;
  }
  GdkWindow *host_gdk_window = gtk_widget_get_window(window->browser_host);
  if (host_gdk_window == NULL || !GDK_IS_X11_WINDOW(host_gdk_window)) {
    return;
  }
  Display *display = GDK_WINDOW_XDISPLAY(host_gdk_window);
  if (display == NULL) {
    return;
  }
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  if (focused == None || focused == PointerRoot) {
    return;
  }
  for (proton_engine_view_t *view = window->views; view != NULL;
       view = view->next) {
    if (!view->closed && view->xwindow != 0 &&
        proton_engine_x11_is_same_or_descendant(display, focused,
                                                (Window)view->xwindow)) {
      window->focused_view_id = view->native_id;
      return;
    }
  }
  cef_browser_t *main_browser = proton_engine_window_browser(window);
  if (main_browser != NULL) {
    cef_browser_host_t *host = main_browser->get_host(main_browser);
    if (host != NULL) {
      const Window main_xwindow = (Window)host->get_window_handle(host);
      host->base.release((cef_base_ref_counted_t *)host);
      if (main_xwindow != None &&
          proton_engine_x11_is_same_or_descendant(display, focused,
                                                  main_xwindow)) {
        window->focused_view_id = 0;
      }
    }
  }
}

static void proton_engine_window_focus_browser_x11(
    proton_engine_window_t *window, cef_browser_t *browser) {
  if (window == NULL || window->headless || window->window == NULL ||
      browser == NULL) {
    return;
  }
  cef_browser_host_t *host = browser->get_host(browser);
  if (host == NULL) {
    return;
  }
  const Window browser_xid = (Window)host->get_window_handle(host);
  host->base.release((cef_base_ref_counted_t *)host);
  GdkWindow *top_gdk_window = gtk_widget_get_window(window->window);
  if (browser_xid == None || top_gdk_window == NULL ||
      !GDK_IS_X11_WINDOW(top_gdk_window)) {
    return;
  }
  GdkDisplay *gdk_display = gdk_window_get_display(top_gdk_window);
  Display *display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  if (gdk_display == NULL || display == NULL) {
    return;
  }
  gdk_x11_display_error_trap_push(gdk_display);
  XWindowAttributes browser_attrs;
  if (XGetWindowAttributes(display, browser_xid, &browser_attrs) &&
      browser_attrs.map_state == IsViewable) {
    XSetInputFocus(display, browser_xid, RevertToParent, CurrentTime);
  }
  XSync(display, False);
  gdk_x11_display_error_trap_pop_ignored(gdk_display);
}

void proton_engine_window_note_browser_focus(cef_browser_t *browser) {
  proton_engine_window_t *window = NULL;
  proton_engine_view_t *view =
      proton_engine_window_lookup_view_browser(browser);
  if (view != NULL && view->window != NULL) {
    window = view->window;
    window->focused_view_id = view->native_id;
  } else {
    window = proton_engine_window_lookup_browser(browser);
    if (window != NULL) {
      window->focused_view_id = 0;
    }
  }
  if (window == NULL || window->headless || window->closed || window->closing ||
      window->destroy_requested || !window->enabled || window->window == NULL ||
      !gtk_widget_is_sensitive(window->window) ||
      !gtk_widget_get_visible(window->window)) {
    return;
  }
  GtkWidget *grab_widget = gtk_grab_get_current();
  if (grab_widget != NULL && grab_widget != window->window) {
    return;
  }
  GdkWindow *top_gdk_window = gtk_widget_get_window(window->window);
  if (top_gdk_window == NULL || !GDK_IS_X11_WINDOW(top_gdk_window)) {
    return;
  }
  Display *display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  if (display == NULL) {
    return;
  }
  const Window top_xid = GDK_WINDOW_XID(top_gdk_window);
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  if (focused == None ||
      !proton_engine_x11_is_same_or_descendant(display, focused, top_xid)) {
    return;
  }
  cef_browser_host_t *host = browser->get_host(browser);
  if (host == NULL) {
    return;
  }
  const Window browser_xid = (Window)host->get_window_handle(host);
  host->base.release((cef_base_ref_counted_t *)host);
  if (browser_xid != None &&
      !proton_engine_x11_is_same_or_descendant(display, focused, browser_xid)) {
    proton_engine_window_focus_browser_x11(window, browser);
  }
}

cef_browser_t *proton_engine_window_active_browser(
    proton_engine_window_t *window) {
  if (window == NULL) {
    return NULL;
  }
  for (proton_engine_view_t *view = window->views; view != NULL;
       view = view->next) {
    if (view->native_id == window->focused_view_id && !view->closed &&
        view->visible && (window->headless || view->xwindow != 0) &&
        proton_browser_lifecycle_state(view->browser_lifecycle) ==
            PROTON_BROWSER_LIVE) {
      cef_browser_t *view_browser = proton_engine_view_browser(view);
      if (view_browser != NULL) {
        return view_browser;
      }
    }
  }
  return proton_engine_window_browser(window);
}

void proton_engine_window_restore_browser_focus(
    proton_engine_window_t *window) {
  if (window == NULL || window->closed || window->closing ||
      window->destroy_requested || !window->enabled ||
      proton_browser_lifecycle_state(window->browser_lifecycle) !=
          PROTON_BROWSER_LIVE) {
    return;
  }
  if (!window->headless) {
    if (window->window == NULL ||
        !gtk_widget_is_sensitive(window->window) ||
        !gtk_widget_get_visible(window->window)) {
      return;
    }
    GtkWidget *grab_widget = gtk_grab_get_current();
    if (grab_widget != NULL && grab_widget != window->window) {
      return;
    }
  }
  cef_browser_t *browser = proton_engine_window_active_browser(window);
  if (browser != NULL) {
    // Chrome child windows on Linux are hosted via Views without CefWindowX11,
    // so SetFocus(true) alone may leave X11 input focus on the GTK frame on
    // repeated refocuses. Explicitly transfer X11 focus when viewable, then
    // notify CEF so WebContents and IME state stay synchronized.
    proton_engine_window_focus_browser_x11(window, browser);
    cef_browser_host_t *host = browser->get_host(browser);
    if (host != NULL) {
      host->set_focus(host, 1);
      host->base.release((cef_base_ref_counted_t *)host);
    }
  }
}

void proton_engine_window_forward_frame_focus(proton_engine_window_t *window) {
  if (window == NULL || window->headless || window->window == NULL) {
    return;
  }
  GdkWindow *top_gdk_window = gtk_widget_get_window(window->window);
  if (top_gdk_window == NULL || !GDK_IS_X11_WINDOW(top_gdk_window)) {
    return;
  }
  Display *display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  if (display == NULL) {
    return;
  }
  if (window->x11_top_window == None || window->x11_gdk_focus_window == None) {
    proton_engine_window_configure_x11_focus(window);
  }
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  if (!proton_engine_window_x11_target_is_cached_frame(window, focused)) {
    return;
  }
  proton_engine_window_restore_browser_focus(window);
}

static GdkFilterReturn proton_engine_window_focus_x11_filter(
    GdkXEvent *xevent, GdkEvent *event, gpointer user_data) {
  (void)event;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  XEvent *native_event = (XEvent *)xevent;
  if (window == NULL || window->headless || window->window == NULL ||
      native_event == NULL || native_event->type != FocusIn) {
    return GDK_FILTER_CONTINUE;
  }
  const int mode = native_event->xfocus.mode;
  const int detail = native_event->xfocus.detail;
  if (mode == NotifyGrab || detail == NotifyPointer ||
      detail == NotifyVirtual || detail == NotifyNonlinearVirtual) {
    return GDK_FILTER_CONTINUE;
  }
  // Reject unrelated windows using cached XIDs before making any X11 call.
  if (!proton_engine_window_x11_target_is_cached_frame(
          window, native_event->xfocus.window)) {
    return GDK_FILTER_CONTINUE;
  }
  proton_engine_window_forward_frame_focus(window);
  return GDK_FILTER_CONTINUE;
}

static gboolean proton_engine_window_focus_in(GtkWidget *widget,
                                              GdkEventFocus *event,
                                              gpointer user_data) {
  (void)widget;
  (void)event;
  proton_engine_window_forward_frame_focus((proton_engine_window_t *)user_data);
  return FALSE;
}

static void proton_engine_window_mapped(GtkWidget *widget, gpointer user_data) {
  (void)widget;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  proton_engine_window_configure_x11_focus(window);
  proton_engine_window_forward_frame_focus(window);
}

void proton_engine_window_install_focus_handlers(
    proton_engine_window_t *window) {
  if (window == NULL || window->headless || window->window == NULL) {
    return;
  }
  g_signal_connect(window->window, "focus-in-event",
                   G_CALLBACK(proton_engine_window_focus_in), window);
  g_signal_connect_after(window->window, "map",
                         G_CALLBACK(proton_engine_window_mapped), window);
  if (!window->focus_filter_installed) {
    gdk_window_add_filter(NULL, proton_engine_window_focus_x11_filter, window);
    window->focus_filter_installed = 1;
  }
  if (gtk_widget_get_realized(window->window)) {
    proton_engine_window_configure_x11_focus(window);
  }
}

void proton_engine_window_detach_focus_filter(proton_engine_window_t *window) {
  if (window == NULL) {
    return;
  }
  if (window->focus_filter_installed) {
    gdk_window_remove_filter(NULL, proton_engine_window_focus_x11_filter,
                             window);
    window->focus_filter_installed = 0;
  }
  window->x11_top_window = None;
  window->x11_browser_host_window = None;
  window->x11_gdk_focus_window = None;
}

static int32_t g_native_theme_published = 0;
static int32_t g_native_theme_dark_colors = 0;
static int32_t g_native_theme_high_contrast_colors = 0;

int32_t proton_engine_native_theme_query(int32_t *out_dark_colors,
                                         int32_t *out_high_contrast_colors,
                                         char *error,
                                         size_t error_len) {
  if (out_dark_colors == NULL || out_high_contrast_colors == NULL) {
    proton_engine_set_message(error, error_len, "theme outputs are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (!proton_engine_ensure_gtk(error, error_len)) {
    return PROTON_ERR_NOT_INITIALIZED;
  }
  gboolean dark = FALSE;
  gchar *theme_name = NULL;
  GtkSettings *settings = gtk_settings_get_default();
  if (settings == NULL) {
    proton_engine_set_message(error, error_len, "GTK system appearance is unavailable");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  g_object_get(settings, "gtk-application-prefer-dark-theme", &dark,
               "gtk-theme-name", &theme_name, NULL);
  const gboolean high_contrast =
      theme_name != NULL && g_str_has_prefix(theme_name, "HighContrast");
  g_free(theme_name);
  int32_t dark_colors = dark ? 1 : 0;
  *out_dark_colors = dark_colors;
  *out_high_contrast_colors = high_contrast ? 1 : 0;
  return PROTON_OK;
}

// Publish once per observable system appearance
// change. GTK reports a theme or prefer-dark change through the style update
// of every mapped widget, so the snapshot is compared against the last one
// this process published before an event is queued.
static void proton_engine_publish_native_theme_change(void) {
  int32_t dark_colors = 0;
  int32_t high_contrast_colors = 0;
  char error[256] = {0};
  if (proton_engine_native_theme_query(&dark_colors, &high_contrast_colors,
                                       error, sizeof(error)) !=
      PROTON_OK) {
    return;
  }
  if (!g_native_theme_published) {
    g_native_theme_published = 1;
    g_native_theme_dark_colors = dark_colors;
    g_native_theme_high_contrast_colors = high_contrast_colors;
    return;
  }
  if (g_native_theme_published && dark_colors == g_native_theme_dark_colors &&
      high_contrast_colors == g_native_theme_high_contrast_colors) {
    return;
  }
  proton_event_t *event =
      proton_event_create(PROTON_EVENT_NATIVE_THEME_CHANGED);
  if (event == NULL) {
    return;
  }
  event->dark_colors = dark_colors != 0 ? 1 : 0;
  event->high_contrast_colors = high_contrast_colors != 0 ? 1 : 0;
  if (!proton_event_publish(event)) {
    return;
  }
  g_native_theme_published = 1;
  g_native_theme_dark_colors = dark_colors;
  g_native_theme_high_contrast_colors = high_contrast_colors;
  proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
}

static proton_window_theme_t proton_engine_window_effective_theme(
    const proton_engine_window_t *window) {
  if (window != NULL) {
    switch (window->theme_preference) {
    case PROTON_WINDOW_THEME_PREFERENCE_LIGHT:
      return PROTON_WINDOW_THEME_LIGHT;
    case PROTON_WINDOW_THEME_PREFERENCE_DARK:
      return PROTON_WINDOW_THEME_DARK;
    case PROTON_WINDOW_THEME_PREFERENCE_SYSTEM:
      break;
    }
  }
  gboolean dark = FALSE;
  GtkSettings *settings = gtk_settings_get_default();
  if (settings != NULL) {
    g_object_get(settings, "gtk-application-prefer-dark-theme", &dark, NULL);
  }
  return dark ? PROTON_WINDOW_THEME_DARK : PROTON_WINDOW_THEME_LIGHT;
}

static void proton_engine_apply_size_constraints(
    proton_engine_window_t *window) {
  if (window == NULL || window->window == NULL || window->headless) {
    return;
  }
  GdkGeometry geometry = {0};
  GdkWindowHints hints = 0;
  if (window->min_width > 0) {
    geometry.min_width = window->min_width;
    geometry.min_height = window->min_height;
    hints = (GdkWindowHints)(hints | GDK_HINT_MIN_SIZE);
  }
  if (window->max_width > 0) {
    geometry.max_width = window->max_width;
    geometry.max_height = window->max_height;
    hints = (GdkWindowHints)(hints | GDK_HINT_MAX_SIZE);
  }
  if (window->aspect_ratio > 0.0) {
    geometry.min_aspect = window->aspect_ratio;
    geometry.max_aspect = window->aspect_ratio;
    hints = (GdkWindowHints)(hints | GDK_HINT_ASPECT);
  }
  gtk_window_set_geometry_hints(GTK_WINDOW(window->window), NULL,
                                hints == 0 ? NULL : &geometry, hints);
}

static gboolean proton_engine_on_window_delete(GtkWidget *widget,
                                               GdkEvent *event,
                                               gpointer user_data) {
  (void)widget;
  (void)event;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  if (window == NULL || window->closed) {
    return FALSE;
  }
  if (window->closing) {
    return FALSE;
  }
  if (window->close_interception_enabled &&
      !window->close_authorized) {
    if (!window->close_request_pending) {
      window->close_request_id++;
      if (window->close_request_id == 0) {
        window->close_request_id = 1;
      }
      window->close_request_pending = 1;
      (void)proton_event_publish_window_close_requested(
          window->public_window_id, window->close_request_id);
      proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
    }
    return TRUE;
  }
  if (proton_engine_window_browser(window) != NULL) {
    cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
    if (host != NULL) {
      int allow_close = 0;
      if (host->is_ready_to_be_closed != NULL &&
          host->is_ready_to_be_closed(host)) {
        allow_close = 1;
        window->closing = 1;
      } else if (host->try_close_browser != NULL) {
        allow_close = host->try_close_browser(host);
        if (allow_close) {
          window->closing = 1;
        }
      } else {
        host->close_browser(host, 0);
      }
      host->base.release((cef_base_ref_counted_t *)host);
      proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
      return allow_close ? FALSE : TRUE;
    }
  }
  proton_engine_window_mark_closed(window);
  return FALSE;
}

static void proton_engine_on_window_destroy(GtkWidget *widget,
                                            gpointer user_data) {
  (void)widget;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  if (window != NULL) {
    window->window = NULL;
    window->root_box = NULL;
    window->menu_bar = NULL;
    window->browser_host = NULL;
    window->overlay_controls = NULL;
    if (window->menu_accel_group != NULL) {
      g_object_unref(window->menu_accel_group);
      window->menu_accel_group = NULL;
    }
    proton_engine_overlay_release_input_windows(window);
    proton_engine_window_detach_focus_filter(window);
  }
  if (window != NULL && !window->closed) {
    if (proton_engine_window_browser(window) == NULL) {
      proton_engine_window_mark_closed(window);
    }
  }
}

static proton_engine_titlebar_area_t
proton_engine_window_titlebar_area(
    proton_engine_window_t *window) {
  proton_engine_titlebar_area_t area = {
      .zoom_percent =
          window != NULL && window->zoom_percent > 0 ? window->zoom_percent
                                                     : 100,
  };
  if (window == NULL || !window->titlebar_overlay || window->window == NULL ||
      window->browser_host == NULL || window->overlay_controls == NULL) {
    return area;
  }
  GdkWindow *gdk_window = gtk_widget_get_window(window->window);
  if (gdk_window == NULL ||
      (gdk_window_get_state(gdk_window) & GDK_WINDOW_STATE_FULLSCREEN) != 0) {
    return area;
  }
  int viewport_width = gtk_widget_get_allocated_width(window->browser_host);
  int viewport_height = gtk_widget_get_allocated_height(window->browser_host);
  int controls_x = 0;
  int controls_y = 0;
  int controls_width =
      gtk_widget_get_allocated_width(window->overlay_controls);
  int controls_height =
      gtk_widget_get_allocated_height(window->overlay_controls);
  if (viewport_width <= 0 || viewport_height <= 0 || controls_width <= 0 ||
      controls_height <= 0 ||
      !gtk_widget_translate_coordinates(window->overlay_controls,
                                        window->browser_host, 0, 0,
                                        &controls_x, &controls_y)) {
    return area;
  }
  int left_margin = MAX(0, controls_x);
  int right_margin =
      MAX(0, viewport_width - controls_x - controls_width);
  int left_space = controls_x;
  int right_space = viewport_width - controls_x - controls_width;
  if (left_space >= right_space) {
    area.x = 0;
    area.width = MAX(0, controls_x - right_margin);
  } else {
    area.x = MIN(viewport_width,
                 controls_x + controls_width + left_margin);
    area.width = MAX(0, viewport_width - area.x);
  }
  area.y = 0;
  area.height = MIN(
      viewport_height, MAX(0, controls_y * 2 + controls_height));
  return area;
}

int32_t proton_engine_window_get_titlebar_area(
    proton_engine_window_t *window, int32_t *out_x, int32_t *out_y,
    int32_t *out_width, int32_t *out_height, int32_t *out_zoom_percent,
    char *error, size_t error_len) {
  if (window == NULL || out_x == NULL || out_y == NULL ||
      out_width == NULL || out_height == NULL || out_zoom_percent == NULL) {
    proton_engine_set_message(error, error_len, "window and outputs are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_engine_titlebar_area_t area =
      proton_engine_window_titlebar_area(window);
  *out_x = area.x;
  *out_y = area.y;
  *out_width = area.width;
  *out_height = area.height;
  *out_zoom_percent = area.zoom_percent;
  return PROTON_OK;
}

void proton_engine_sync_browser_bounds(proton_engine_window_t *window) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    return;
  }
  if (window->headless) {
    cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
    if (host != NULL) {
      if (host->was_resized != NULL) {
        host->was_resized(host);
      }
      host->base.release((cef_base_ref_counted_t *)host);
    }
    return;
  }
  if (window->browser_host == NULL) {
    return;
  }
  GdkWindow *parent_gdk_window = gtk_widget_get_window(window->browser_host);
  if (parent_gdk_window == NULL) {
    return;
  }
  Display *display = GDK_WINDOW_XDISPLAY(parent_gdk_window);
  XWindowAttributes attributes;
  if (display == NULL ||
      !XGetWindowAttributes(display, GDK_WINDOW_XID(parent_gdk_window),
                            &attributes) ||
      attributes.width <= 0 || attributes.height <= 0) {
    return;
  }
  cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
  if (host == NULL) {
    return;
  }
  const cef_window_handle_t browser_handle = host->get_window_handle(host);
  if (browser_handle != 0) {
    GdkDisplay *gdk_display = gdk_window_get_display(parent_gdk_window);
    XWindowAttributes browser_attributes;
    gdk_x11_display_error_trap_push(gdk_display);
    const int browser_window_valid =
        XGetWindowAttributes(display, (Window)browser_handle,
                             &browser_attributes) != 0;
    if (browser_window_valid) {
      XMoveResizeWindow(display, (Window)browser_handle, 0, 0,
                        (unsigned int)attributes.width,
                        (unsigned int)attributes.height);
    }
    XSync(display, False);
    gdk_x11_display_error_trap_pop_ignored(gdk_display);
  }
  if (host->was_resized != NULL) {
    host->was_resized(host);
  }
  host->base.release((cef_base_ref_counted_t *)host);
  if (window->overlay_controls != NULL) {
    GdkWindow *controls_window =
        gtk_widget_get_window(window->overlay_controls);
    if (controls_window != NULL) {
      gdk_window_raise(controls_window);
    }
  }
}

static void proton_engine_browser_host_size_allocate(GtkWidget *widget,
                                                      GtkAllocation *allocation,
                                                      gpointer user_data) {
  (void)widget;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  if (window == NULL || allocation == NULL) {
    return;
  }
  window->width = allocation->width;
  window->height = allocation->height;
  proton_engine_overlay_update_input_shape(window);
  proton_engine_sync_browser_bounds(window);
}

static gboolean proton_engine_window_configure(GtkWidget *widget,
                                               GdkEventConfigure *event,
                                               gpointer user_data) {
  (void)widget;
  (void)event;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  proton_engine_sync_browser_bounds(window);
  if (window != NULL && proton_engine_window_browser(window) != NULL) {
    cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
    if (host != NULL) {
      if (host->notify_move_or_resize_started != NULL) {
        host->notify_move_or_resize_started(host);
      }
      host->base.release((cef_base_ref_counted_t *)host);
    }
  }
  proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
  return FALSE;
}

static void proton_engine_window_state_notify(GObject *object,
                                              GParamSpec *parameter,
                                              gpointer user_data) {
  (void)object;
  (void)parameter;
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  if (window != NULL) {
    proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
  }
}

static void proton_engine_window_active_notify(GObject *object,
                                               GParamSpec *parameter,
                                               gpointer user_data) {
  proton_engine_window_t *window = (proton_engine_window_t *)user_data;
  if (gtk_window_is_active(GTK_WINDOW(object))) {
    gtk_window_set_urgency_hint(GTK_WINDOW(object), FALSE);
    proton_engine_window_forward_frame_focus(window);
  }
  proton_engine_window_state_notify(object, parameter, user_data);
}

static void proton_engine_window_screen_changed(GtkWidget *widget,
                                                GdkScreen *previous,
                                                gpointer user_data) {
  (void)widget;
  (void)previous;
  proton_engine_window_state_notify(NULL, NULL, user_data);
}

static void proton_engine_window_style_updated(GtkWidget *widget,
                                               gpointer user_data) {
  (void)widget;
  proton_engine_window_state_notify(NULL, NULL, user_data);
  proton_engine_publish_native_theme_change();
}

static void proton_engine_theme_settings_notify(GObject *object,
                                                GParamSpec *parameter,
                                                gpointer user_data) {
  (void)object;
  (void)parameter;
  (void)user_data;
  proton_engine_publish_native_theme_change();
}

static void proton_engine_use_default_x11_visual(GtkWidget *widget) {
  if (widget == NULL) {
    return;
  }
  GdkScreen *screen = gtk_widget_get_screen(widget);
  if (screen == NULL || !GDK_IS_X11_SCREEN(screen)) {
    return;
  }
  Display *display = GDK_SCREEN_XDISPLAY(screen);
  Visual *default_visual =
      DefaultVisual(display, GDK_SCREEN_XNUMBER(screen));
  if (default_visual == NULL) {
    return;
  }
  GList *visuals = gdk_screen_list_visuals(screen);
  for (GList *cursor = visuals; cursor != NULL; cursor = cursor->next) {
    GdkVisual *visual = GDK_VISUAL(cursor->data);
    Visual *xvisual = gdk_x11_visual_get_xvisual(visual);
    if (xvisual != NULL && xvisual->visualid == default_visual->visualid) {
      gtk_widget_set_visual(widget, visual);
      break;
    }
  }
  g_list_free(visuals);
}

int proton_engine_ensure_gtk(char *error, size_t error_len) {
  static int initialized = 0;
  static int available = 0;
  if (initialized) {
    if (!available) {
      proton_engine_set_message(error, error_len,
                                "GTK X11 initialization failed");
    }
    return available;
  }
  int argc = 0;
  char **argv = NULL;
  g_setenv("GDK_BACKEND", "x11", TRUE);
  gdk_set_allowed_backends("x11");
  available = gtk_init_check(&argc, &argv) ? 1 : 0;
  if (available) {
    GdkDisplay *display = gdk_display_get_default();
    if (display == NULL || !GDK_IS_X11_DISPLAY(display)) {
      available = 0;
    }
  }
  initialized = 1;
  if (available) {
    // GtkSettings owns the appearance snapshot, and it changes before any
    // window exists, so the process observes it directly instead of relying on
    // a mapped widget. The per-window style update stays as a second trigger.
    proton_engine_publish_native_theme_change();
    GtkSettings *settings = gtk_settings_get_default();
    if (settings != NULL) {
      g_signal_connect(settings, "notify::gtk-theme-name",
                       G_CALLBACK(proton_engine_theme_settings_notify), NULL);
      g_signal_connect(settings, "notify::gtk-application-prefer-dark-theme",
                       G_CALLBACK(proton_engine_theme_settings_notify), NULL);
    }
  }
  if (!available) {
    proton_engine_set_message(error, error_len,
                              "GTK X11 initialization failed");
  }
  return available;
}

static int32_t proton_engine_window_create_browser(
    proton_engine_window_t *window,
    const char *initial_url,
    char *error,
    size_t error_len) {
  cef_window_info_t window_info;
  cef_browser_settings_t browser_settings;
  cef_string_t url = {0};
  memset(&window_info, 0, sizeof(window_info));
  memset(&browser_settings, 0, sizeof(browser_settings));
  window_info.size = sizeof(window_info);
  // Leave browser shortcuts to the application and the focused page (#590).
  window_info.runtime_style = CEF_RUNTIME_STYLE_ALLOY;
  browser_settings.size = sizeof(browser_settings);
  if (window == NULL ||
      proton_browser_lifecycle_client(window->browser_lifecycle) == NULL ||
      (!window->headless &&
       (window->browser_host == NULL ||
        gtk_widget_get_window(window->browser_host) == NULL))) {
    proton_engine_set_message(error, error_len,
                              "window is not ready for browser creation");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  int browser_width = window->width;
  int browser_height = window->height;
  if (window->headless) {
    window_info.windowless_rendering_enabled = 1;
  } else {
    GdkWindow *top_gdk_window = gtk_widget_get_window(window->browser_host);
    window_info.parent_window =
        (cef_window_handle_t)GDK_WINDOW_XID(top_gdk_window);
    XWindowAttributes parent_attributes;
    memset(&parent_attributes, 0, sizeof(parent_attributes));
    Display *display = GDK_WINDOW_XDISPLAY(top_gdk_window);
    if (display != NULL) {
      (void)XGetWindowAttributes(
          display, GDK_WINDOW_XID(gtk_widget_get_window(window->browser_host)),
          &parent_attributes);
    }
    browser_width =
        parent_attributes.width > 0 ? parent_attributes.width : window->width;
    browser_height = parent_attributes.height > 0 ? parent_attributes.height
                                                  : window->height;
  }
  window_info.bounds.x = 0;
  window_info.bounds.y = 0;
  window_info.bounds.width = browser_width;
  window_info.bounds.height = browser_height;
  proton_engine_set_string(&window_info.window_name, "Proton");
  proton_engine_set_string(&url,
                           initial_url != NULL && initial_url[0] != '\0'
                               ? initial_url
                               : "about:blank");

  cef_dictionary_value_t *extra_info =
      proton_engine_bridge_host_renderer_info(window->bridge);
  cef_browser_t *created_browser = cef_browser_host_create_browser_sync(
      &window_info, proton_browser_lifecycle_client(window->browser_lifecycle), &url, &browser_settings,
      extra_info, NULL);
  cef_string_clear(&window_info.window_name);
  cef_string_clear(&url);
  if (created_browser == NULL) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    proton_engine_set_message(error, error_len, "browser creation failed");
    return PROTON_ERR_ENGINE;
  }
  proton_browser_lifecycle_adopt_created(window->browser_lifecycle,
                                         created_browser);
  proton_engine_window_list_add(window);
  proton_engine_sync_browser_bounds(window);
  proton_engine_window_forward_frame_focus(window);
  return PROTON_OK;
}

int32_t proton_engine_window_create(
    proton_engine_runtime_t *runtime,
    const proton_engine_window_config_t *input_config,
    proton_engine_window_t **out_window, char *error, size_t error_len) {
  if (out_window == NULL) {
    proton_engine_set_message(error, error_len, "out_window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  *out_window = NULL;
  if (runtime == NULL || input_config == NULL ||
      !proton_engine_runtime_initialized()) {
    proton_engine_set_message(error, error_len, "runtime is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  proton_engine_window_config_t config = *input_config;
  int32_t status = PROTON_OK;
  if (runtime->headless && config.titlebar_overlay) {
    proton_engine_set_message(
        error, error_len,
        "titlebar overlay is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (!runtime->headless && config.theme_preference !=
                                PROTON_WINDOW_THEME_PREFERENCE_SYSTEM) {
    proton_engine_set_message(
        error, error_len,
        "explicit window themes are not supported on Linux");
    return PROTON_ERR_UNSUPPORTED;
  }

  proton_engine_window_t *window =
      (proton_engine_window_t *)calloc(1, sizeof(*window));
  if (window == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to allocate window state");
    return PROTON_ERR_ENGINE;
  }
  window->runtime = runtime;
  window->public_window_id = config.public_window;
  window->width = config.width;
  window->height = config.height;
  window->min_width = config.size_hint == 2 ? config.width : 0;
  window->min_height = config.size_hint == 2 ? config.height : 0;
  window->max_width = config.size_hint == 3 ? config.width : 0;
  window->max_height = config.size_hint == 3 ? config.height : 0;
  window->headless = runtime->headless;
  window->size_hint = config.size_hint;
  window->titlebar_overlay = config.titlebar_overlay;
  window->theme_preference = config.theme_preference;
  snprintf(window->titlebar_minimize_label,
           sizeof(window->titlebar_minimize_label), "%s",
           config.titlebar_minimize_label);
  snprintf(window->titlebar_maximize_label,
           sizeof(window->titlebar_maximize_label), "%s",
           config.titlebar_maximize_label);
  snprintf(window->titlebar_restore_label,
           sizeof(window->titlebar_restore_label), "%s",
           config.titlebar_restore_label);
  snprintf(window->titlebar_close_label,
           sizeof(window->titlebar_close_label), "%s",
           config.titlebar_close_label);
  window->zoom_percent = 100;
  window->fullscreenable = 1;
  window->enabled = 1;
  window->bridge = proton_engine_bridge_host_create(
      runtime, config.public_window, config.bridge_config);
  window->browser_session = proton_browser_session_create(
      &config.browser_policy, config.web_request_config,
      proton_engine_browser_signal, NULL);
  window->browser_lifecycle = proton_browser_lifecycle_create(
      runtime->browsers, PROTON_BROWSER_ROLE_MAIN, window, NULL);
  if (window->bridge == NULL || window->browser_session == NULL ||
      window->browser_lifecycle == NULL) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    proton_engine_bridge_host_destroy(window->bridge);
    proton_browser_session_destroy(window->browser_session);
    free(window);
    proton_engine_set_message(error, error_len,
                              "failed to allocate browser state");
    return PROTON_ERR_ENGINE;
  }
  proton_browser_session_bind_contents(window->browser_session,
                                     config.public_window, 0);
  proton_browser_session_bind_lifecycle(window->browser_session,
                                        window->browser_lifecycle);
  proton_engine_client_t *client = proton_engine_client_create(
      window->browser_lifecycle, config.web_request_config);
  if (client == NULL) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
    proton_browser_session_destroy(window->browser_session);
    proton_engine_bridge_host_destroy(window->bridge);
    free(window);
    proton_engine_set_message(error, error_len, "failed to allocate client");
    return PROTON_ERR_ENGINE;
  }
  client->contents_window_id = config.public_window;
  proton_browser_lifecycle_set_client(window->browser_lifecycle,
                                      &client->client);

  if (!window->headless) {
    window->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    if (window->window == NULL) {
      proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
      proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
      proton_browser_session_destroy(window->browser_session);
      proton_engine_bridge_host_destroy(window->bridge);
      free(window);
      proton_engine_set_message(error, error_len, "window creation failed");
      return PROTON_ERR_PLATFORM;
    }
    window->root_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    if (window->root_box == NULL) {
      gtk_widget_destroy(window->window);
      proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
      proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
      proton_browser_session_destroy(window->browser_session);
      proton_engine_bridge_host_destroy(window->bridge);
      free(window);
      proton_engine_set_message(error, error_len,
                                "window root container creation failed");
      return PROTON_ERR_PLATFORM;
    }
    proton_engine_use_default_x11_visual(window->window);
    gtk_window_set_title(GTK_WINDOW(window->window),
                         config.title[0] != '\0' ? config.title : "Proton");
    gtk_window_set_default_size(GTK_WINDOW(window->window), config.width,
                                config.height);
    if (config.size_hint == 1) {
      gtk_window_set_resizable(GTK_WINDOW(window->window), FALSE);
    }
    proton_engine_apply_size_constraints(window);
    if (window->titlebar_overlay) {
      gtk_window_set_decorated(GTK_WINDOW(window->window), FALSE);
      window->overlay = gtk_overlay_new();
      if (window->overlay == NULL) {
        gtk_widget_destroy(window->window);
        proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
        proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
        proton_browser_session_destroy(window->browser_session);
        proton_engine_bridge_host_destroy(window->bridge);
        free(window);
        proton_engine_set_message(error, error_len,
                                  "overlay container creation failed");
        return PROTON_ERR_PLATFORM;
      }
    }
    window->browser_host = gtk_drawing_area_new();
    if (window->browser_host == NULL) {
      gtk_widget_destroy(window->window);
      proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
      proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
      proton_browser_session_destroy(window->browser_session);
      proton_engine_bridge_host_destroy(window->bridge);
      free(window);
      proton_engine_set_message(error, error_len,
                                "browser host widget creation failed");
      return PROTON_ERR_PLATFORM;
    }
    proton_engine_use_default_x11_visual(window->browser_host);
    if (window->titlebar_overlay) {
      gtk_container_add(GTK_CONTAINER(window->overlay), window->browser_host);
      if (!proton_engine_overlay_create_controls(window)) {
        gtk_widget_destroy(window->window);
        proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
        proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
        proton_browser_session_destroy(window->browser_session);
        proton_engine_bridge_host_destroy(window->bridge);
        free(window);
        proton_engine_set_message(error, error_len,
                                  "overlay window controls creation failed");
        return PROTON_ERR_PLATFORM;
      }
      gtk_box_pack_end(GTK_BOX(window->root_box), window->overlay, TRUE, TRUE,
                       0);
    } else {
      gtk_box_pack_end(GTK_BOX(window->root_box), window->browser_host, TRUE,
                       TRUE, 0);
    }
    gtk_container_add(GTK_CONTAINER(window->window), window->root_box);
    if (runtime->menu_definition != NULL) {
      status = proton_engine_window_install_menu(
          window, runtime->menu_definition, error, error_len);
      if (status != PROTON_OK) {
        gtk_widget_destroy(window->window);
        proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
        proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
        proton_browser_session_destroy(window->browser_session);
        proton_engine_bridge_host_destroy(window->bridge);
        free(window);
        return status;
      }
    }
    g_signal_connect(window->window, "delete-event",
                     G_CALLBACK(proton_engine_on_window_delete), window);
    g_signal_connect(window->window, "destroy",
                     G_CALLBACK(proton_engine_on_window_destroy), window);
    g_signal_connect(window->window, "configure-event",
                     G_CALLBACK(proton_engine_window_configure), window);
    g_signal_connect(window->window, "notify::is-active",
                     G_CALLBACK(proton_engine_window_active_notify), window);
    g_signal_connect(window->window, "notify::scale-factor",
                     G_CALLBACK(proton_engine_window_state_notify), window);
    g_signal_connect(window->window, "screen-changed",
                     G_CALLBACK(proton_engine_window_screen_changed), window);
    g_signal_connect(window->window, "style-updated",
                     G_CALLBACK(proton_engine_window_style_updated), window);
    g_signal_connect(window->browser_host, "size-allocate",
                     G_CALLBACK(proton_engine_browser_host_size_allocate),
                     window);
    if (window->titlebar_overlay) {
      g_signal_connect(window->window, "window-state-event",
                       G_CALLBACK(proton_engine_overlay_window_state), window);
    }
    proton_engine_window_install_focus_handlers(window);
    gtk_widget_realize(window->window);
    gtk_widget_realize(window->browser_host);
    gtk_widget_show_all(window->window);
    proton_engine_window_configure_x11_focus(window);
    if (window->titlebar_overlay) {
      proton_engine_overlay_update_maximize_button(window);
      proton_engine_overlay_update_input_shape(window);
      const int resize_handle = proton_engine_overlay_resize_handle(window);
    }
  }

  status = proton_engine_window_create_browser(window, config.initial_url, error,
                                               error_len);
  if (status != PROTON_OK) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    proton_engine_window_detach_focus_filter(window);
    if (window->window != NULL) {
      gtk_widget_destroy(window->window);
    }
    proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
    proton_browser_session_destroy(window->browser_session);
    proton_engine_bridge_host_destroy(window->bridge);
    free(window);
    return status;
  }
  *out_window = window;
  return PROTON_OK;
}

int32_t proton_engine_window_destroy(proton_engine_window_t *window,
                                     char *error,
                                     size_t error_len) {
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_engine_dialog_cancel_window(window);
  if (window->closed && proton_engine_window_browser(window) == NULL) {
    window->destroy_requested = 1;
    proton_engine_window_close_views(window);
    proton_engine_window_detach_focus_filter(window);
    if (window->window != NULL) {
      g_signal_handlers_disconnect_by_data(window->window, window);
      gtk_widget_destroy(window->window);
      window->window = NULL;
      window->browser_host = NULL;
    }
    proton_engine_window_finalize_if_ready(window);
    return PROTON_OK;
  }
  if (proton_engine_window_browser(window) != NULL) {
    proton_engine_bridge_pending_remove_browser(
        window->runtime,
        proton_browser_lifecycle_browser_id(window->browser_lifecycle));
    window->destroy_requested = 1;
    window->closing = 1;
    proton_engine_window_detach_focus_filter(window);
    proton_engine_window_close_views(window);
    proton_browser_lifecycle_request_close(window->browser_lifecycle, 1);
    return PROTON_OK;
  }
  window->closed = 1;
  window->destroy_requested = 1;
  proton_engine_window_close_views(window);
  proton_engine_window_detach_focus_filter(window);
  if (window->window != NULL) {
    g_signal_handlers_disconnect_by_data(window->window, window);
    gtk_widget_destroy(window->window);
    window->window = NULL;
    window->browser_host = NULL;
  }
  proton_engine_window_finalize_if_ready(window);
  return PROTON_OK;
}

int32_t proton_engine_window_show(proton_engine_window_t *window,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    window->headless_hidden = 0;
    if (proton_engine_window_browser(window) != NULL) {
      cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
      if (host != NULL) {
        host->was_hidden(host, 0);
        host->base.release((cef_base_ref_counted_t *)host);
      }
    }
  } else {
    gtk_widget_show_all(window->window);
    proton_engine_window_configure_x11_focus(window);
    gtk_window_present(GTK_WINDOW(window->window));
    proton_engine_window_forward_frame_focus(window);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_show_inactive(proton_engine_window_t *window,
                                           char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) return proton_engine_window_show(window, error, error_len);
  gtk_widget_show_all(window->window);
  proton_engine_window_configure_x11_focus(window);
  return PROTON_OK;
}

int32_t proton_engine_window_hide(proton_engine_window_t *window,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    window->headless_hidden = 1;
    if (proton_engine_window_browser(window) != NULL) {
      cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
      if (host != NULL) {
        host->was_hidden(host, 1);
        host->base.release((cef_base_ref_counted_t *)host);
      }
    }
  } else {
    gtk_widget_hide(window->window);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_close(proton_engine_window_t *window,
                                   char *error,
                                   size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless && window->close_interception_enabled &&
      !window->close_authorized) {
    if (!window->close_request_pending) {
      window->close_request_id++;
      if (window->close_request_id == 0) {
        window->close_request_id = 1;
      }
      window->close_request_pending = 1;
      (void)proton_event_publish_window_close_requested(
          window->public_window_id, window->close_request_id);
      proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
    }
    return PROTON_OK;
  }
  if (!window->headless) {
    gtk_window_close(GTK_WINDOW(window->window));
    return PROTON_OK;
  }
  if (proton_engine_window_browser(window) != NULL) {
    cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
    if (host == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser host is not available for close");
      return PROTON_ERR_ENGINE;
    }
    host->close_browser(host, 0);
    host->base.release((cef_base_ref_counted_t *)host);
  } else {
    proton_engine_window_mark_closed(window);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_is_closed(proton_engine_window_t *window) {
  return window == NULL || window->closed;
}

int32_t proton_engine_window_focus(proton_engine_window_t *window,
                                   char *error,
                                   size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (!window->headless) {
    proton_engine_window_remember_browser_focus(window);
    gtk_window_present(GTK_WINDOW(window->window));
  }
  proton_engine_window_restore_browser_focus(window);
  return PROTON_OK;
}

int32_t proton_engine_window_set_title(proton_engine_window_t *window,
                                       const char *title,
                                       char *error,
                                       size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window title is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  gtk_window_set_title(GTK_WINDOW(window->window), title != NULL ? title : "");
  return PROTON_OK;
}

int32_t proton_engine_window_set_icon(proton_engine_window_t *window,
                                      const char *path, char *error,
                                      size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (path == NULL || path[0] == '\0') {
    proton_engine_set_message(error, error_len, "icon path is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window icon is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  GError *load_error = NULL;
  gtk_window_set_icon_from_file(GTK_WINDOW(window->window), path, &load_error);
  if (load_error != NULL) {
    proton_engine_set_message(error, error_len, load_error->message);
    g_error_free(load_error);
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_parent(proton_engine_window_t *window,
                                        proton_engine_window_t *parent,
                                        int32_t modal, char *error,
                                        size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (modal != 0 && modal != 1) {
    proton_engine_set_message(error, error_len, "modal must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window parenting is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  GtkWindow *parent_window = parent != NULL && parent->window != NULL
                                 ? GTK_WINDOW(parent->window)
                                 : NULL;
  gtk_window_set_transient_for(GTK_WINDOW(window->window), parent_window);
  gtk_window_set_modal(GTK_WINDOW(window->window),
                       parent_window != NULL && modal != 0);
  return PROTON_OK;
}

int32_t proton_engine_window_set_size(proton_engine_window_t *window,
                                      int32_t width,
                                      int32_t height,
                                      char *error,
                                      size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (width <= 0 || height <= 0) {
    proton_engine_set_message(error, error_len,
                              "width and height must be positive");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  window->width = width;
  window->height = height;
  if (window->headless) {
    proton_engine_sync_browser_bounds(window);
  } else {
    gtk_window_resize(GTK_WINDOW(window->window), width, height);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_content_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (width <= 0 || height <= 0) {
    proton_engine_set_message(error, error_len, "width and height must be positive");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    window->width = width;
    window->height = height;
    proton_engine_sync_browser_bounds(window);
    return PROTON_OK;
  }
  GtkAllocation allocation;
  gtk_widget_get_allocation(window->browser_host, &allocation);
  int outer_width = 0;
  int outer_height = 0;
  gtk_window_get_size(GTK_WINDOW(window->window), &outer_width, &outer_height);
  int target_outer_width = outer_width + width - allocation.width;
  int target_outer_height = outer_height + height - allocation.height;
  gtk_window_resize(GTK_WINDOW(window->window), target_outer_width,
                    target_outer_height);
  return PROTON_OK;
}

int32_t proton_engine_window_get_content_size(
    proton_engine_window_t *window, int32_t *out_width, int32_t *out_height,
    char *error, size_t error_len) {
  if (window == NULL || out_width == NULL || out_height == NULL) {
    proton_engine_set_message(error, error_len, "window and outputs are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    *out_width = window->width;
    *out_height = window->height;
    return PROTON_OK;
  }
  GtkAllocation allocation;
  gtk_widget_get_allocation(window->browser_host, &allocation);
  *out_width = allocation.width > 0 ? allocation.width : window->width;
  *out_height = allocation.height > 0 ? allocation.height : window->height;
  return PROTON_OK;
}

int32_t proton_engine_window_set_minimum_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window size constraints are not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (width > 0 && window->max_width > 0 &&
      (width > window->max_width || height > window->max_height)) {
    proton_engine_set_message(error, error_len,
                              "minimum size exceeds maximum size");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  window->min_width = width;
  window->min_height = height;
  proton_engine_apply_size_constraints(window);
  return PROTON_OK;
}

int32_t proton_engine_window_set_maximum_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window size constraints are not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (width > 0 && window->min_width > 0 &&
      (width < window->min_width || height < window->min_height)) {
    proton_engine_set_message(error, error_len,
                              "maximum size is below minimum size");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  window->max_width = width;
  window->max_height = height;
  proton_engine_apply_size_constraints(window);
  return PROTON_OK;
}

int32_t proton_engine_window_set_aspect_ratio(
    proton_engine_window_t *window, double aspect_ratio, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (isnan(aspect_ratio) || aspect_ratio < 0.0) {
    proton_engine_set_message(error, error_len,
                              "aspect ratio must be non-negative");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window aspect ratio is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  window->aspect_ratio = aspect_ratio;
  proton_engine_apply_size_constraints(window);
  return PROTON_OK;
}

int32_t proton_engine_window_set_movable(proton_engine_window_t *window,
                                         int32_t movable, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (movable != 0 && movable != 1) {
    proton_engine_set_message(error, error_len,
                              "movable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window movement is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron's Linux backend intentionally treats setMovable as a no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_opacity(proton_engine_window_t *window,
                                         double opacity, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (isnan(opacity)) {
    proton_engine_set_message(error, error_len,
                              "opacity must not be NaN");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window opacity is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  const double bounded_opacity = opacity < 0.0 ? 0.0 : (opacity > 1.0 ? 1.0 : opacity);
  gtk_widget_set_opacity(window->window, bounded_opacity);
  return PROTON_OK;
}

int32_t proton_engine_window_set_skip_taskbar(proton_engine_window_t *window,
                                              int32_t skip, char *error,
                                              size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (skip != 0 && skip != 1) {
    proton_engine_set_message(error, error_len, "skip must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "taskbar visibility is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron's Linux implementation intentionally treats setSkipTaskbar as
  // a successful no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_content_protection(
    proton_engine_window_t *window, int32_t enabled, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (enabled != 0 && enabled != 1) {
    proton_engine_set_message(error, error_len, "enabled must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "content protection is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron exposes this API on macOS and Windows only; Linux is a success no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_minimizable(
    proton_engine_window_t *window, int32_t minimizable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (minimizable != 0 && minimizable != 1) {
    proton_engine_set_message(error, error_len, "minimizable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window minimizability is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron exposes this setter on macOS and Windows; Linux is a success no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_maximizable(
    proton_engine_window_t *window, int32_t maximizable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (maximizable != 0 && maximizable != 1) {
    proton_engine_set_message(error, error_len, "maximizable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window maximizability is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron exposes this setter on macOS and Windows; Linux is a success no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_closable(
    proton_engine_window_t *window, int32_t closable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (closable != 0 && closable != 1) {
    proton_engine_set_message(error, error_len, "closable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window closability is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron exposes this setter on macOS and Windows; Linux is a success no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_button_position(
    proton_engine_window_t *window, int32_t custom, int32_t x, int32_t y,
    char *error, size_t error_len) {
  (void)window;
  (void)custom;
  (void)x;
  (void)y;
  (void)error;
  (void)error_len;
  return PROTON_OK;
}
int32_t proton_engine_window_get_button_position(
    proton_engine_window_t *window, int32_t *custom, int32_t *x, int32_t *y,
    char *error, size_t error_len) {
  (void)window;
  (void)error;
  (void)error_len;
  *custom = 0;
  *x = 0;
  *y = 0;
  return PROTON_OK;
}

int32_t proton_engine_window_set_button_visibility(
    proton_engine_window_t *window, int32_t visible, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (visible != 0 && visible != 1) {
    proton_engine_set_message(error, error_len, "visible must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window buttons are not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_focusable(
    proton_engine_window_t *window, int32_t focusable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (focusable != 0 && focusable != 1) {
    proton_engine_set_message(error, error_len, "focusable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window focusability is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Electron exposes this setter on macOS and Windows; Linux is a success no-op.
  return PROTON_OK;
}

int32_t proton_engine_window_set_fullscreenable(
    proton_engine_window_t *window, int32_t fullscreenable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (fullscreenable != 0 && fullscreenable != 1) {
    proton_engine_set_message(error, error_len,
                              "fullscreenable must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window fullscreenability is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  window->fullscreenable = fullscreenable;
  return PROTON_OK;
}

int32_t proton_engine_window_set_has_shadow(
    proton_engine_window_t *window, int32_t has_shadow, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (has_shadow != 0 && has_shadow != 1) {
    proton_engine_set_message(error, error_len, "has_shadow must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window shadow is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_ignore_mouse_events(
    proton_engine_window_t *window, int32_t ignore, int32_t forward,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if ((ignore != 0 && ignore != 1) || (forward != 0 && forward != 1)) {
    proton_engine_set_message(error, error_len,
                              "ignore and forward must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "mouse event handling is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // Linux window-manager input-shape support varies; keep this API a stable
  // successful no-op until a compositor-independent implementation exists.
  return PROTON_OK;
}

int32_t proton_engine_window_set_background_color(
    proton_engine_window_t *window, uint32_t color, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window background is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  GdkRGBA native_color = {
      .red = (double)((color >> 16) & 0xff) / 255.0,
      .green = (double)((color >> 8) & 0xff) / 255.0,
      .blue = (double)(color & 0xff) / 255.0,
      .alpha = (double)((color >> 24) & 0xff) / 255.0,
  };
  const char *provider_key = "proton-window-background";
  GtkCssProvider *provider =
      g_object_get_data(G_OBJECT(window->window), provider_key);
  if (provider == NULL) {
    provider = gtk_css_provider_new();
    // The widget owns this reference; its style contexts retain their own.
    // Reuse the provider so repeated color changes do not accumulate providers.
    g_object_set_data_full(G_OBJECT(window->window), provider_key, provider,
                           g_object_unref);
    gtk_style_context_add_provider(
        gtk_widget_get_style_context(window->window),
        GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    gtk_style_context_add_provider(
        gtk_widget_get_style_context(window->root_box),
        GTK_STYLE_PROVIDER(provider), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  }
  char *rgba = gdk_rgba_to_string(&native_color);
  char *css = g_strdup_printf("* { background-color: %s; }", rgba);
  gtk_css_provider_load_from_data(provider, css, -1, NULL);
  g_free(css);
  g_free(rgba);
  return PROTON_OK;
}

int32_t proton_engine_window_set_titlebar_overlay(
    proton_engine_window_t *window, int32_t height, uint32_t background,
    uint32_t symbol, char *error, size_t error_len) {
  (void)window;
  (void)height;
  (void)background;
  (void)symbol;
  proton_engine_set_message(error, error_len,
                            "custom titlebar overlay requires Windows");
  return PROTON_ERR_UNSUPPORTED;
}

int32_t proton_engine_window_set_theme(
    proton_engine_window_t *window,
    proton_window_theme_preference_t theme_preference, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (theme_preference < PROTON_WINDOW_THEME_PREFERENCE_SYSTEM ||
      theme_preference > PROTON_WINDOW_THEME_PREFERENCE_DARK) {
    proton_engine_set_message(error, error_len, "window theme is invalid");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window theme is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (theme_preference != PROTON_WINDOW_THEME_PREFERENCE_SYSTEM) {
    proton_engine_set_message(
        error, error_len,
        "explicit window themes are not supported on Linux");
    return PROTON_ERR_UNSUPPORTED;
  }
  window->theme_preference = theme_preference;
  proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
  return PROTON_OK;
}

int32_t proton_engine_window_set_visible_on_all_workspaces(
    proton_engine_window_t *window, int32_t visible, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (visible != 0 && visible != 1) {
    proton_engine_set_message(error, error_len, "visible must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "workspace visibility is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (visible) {
    gtk_window_stick(GTK_WINDOW(window->window));
  } else {
    gtk_window_unstick(GTK_WINDOW(window->window));
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_enabled(proton_engine_window_t *window,
                                         int32_t enabled, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (enabled != 0 && enabled != 1) {
    proton_engine_set_message(error, error_len, "enabled must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) return PROTON_OK;
  gtk_widget_set_sensitive(window->window, enabled != 0);
  window->enabled = enabled;
  return PROTON_OK;
}

int32_t proton_engine_window_set_progress_bar(
    proton_engine_window_t *window, double progress, int32_t mode, char *error,
    size_t error_len) {
  (void)progress;
  (void)mode;
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_engine_set_message(
      error, error_len,
      "window progress is not implemented on Linux");
  return PROTON_ERR_UNSUPPORTED;
}

// Electron marks the taskbar overlay icon and the thumbnail tooltip as Windows
// only and does nothing elsewhere, so these calls report success without
// touching the window.
int32_t proton_engine_window_set_overlay_icon(
    proton_engine_window_t *window, proton_engine_image_t *overlay,
    const char *description, char *error, size_t error_len) {
  (void)overlay;
  (void)description;
  (void)error;
  (void)error_len;
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_thumbnail_tooltip(
    proton_engine_window_t *window, const char *tooltip, char *error,
    size_t error_len) {
  (void)tooltip;
  (void)error;
  (void)error_len;
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_thumbar_buttons(
    proton_engine_window_t *window,
    const proton_engine_thumbar_button_t *buttons, int32_t button_count,
    int32_t *out_applied, char *error, size_t error_len) {
  (void)buttons;
  if (out_applied == NULL) {
    proton_engine_set_message(error, error_len, "out_applied is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  *out_applied = 0;
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (button_count < 0 || button_count > PROTON_THUMBAR_MAX_BUTTONS) {
    proton_engine_set_message(error, error_len,
                              "thumbar button limit is 7");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  // Electron marks the thumbnail toolbar as Windows only and reports that the
  // buttons were not applied instead of failing.
  return PROTON_OK;
}

int32_t proton_engine_window_flash_frame(
    proton_engine_window_t *window, int32_t flash, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (flash != 0 && flash != 1) {
    proton_engine_set_message(error, error_len, "flash must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window attention is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  gboolean urgent =
      flash != 0 && !gtk_window_is_active(GTK_WINDOW(window->window));
  gtk_window_set_urgency_hint(GTK_WINDOW(window->window), urgent);
  return PROTON_OK;
}

int32_t proton_engine_window_apply(
    proton_engine_window_t *window,
    const proton_engine_window_action_t *action,
    char *error,
    size_t error_len) {
  if (window == NULL || action == NULL ||
      (!window->headless && window->window == NULL)) {
    proton_engine_set_message(error, error_len,
                              "window and action are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (action->kind == PROTON_ENGINE_WINDOW_SET_ZOOM_PERCENT) {
    if (proton_engine_window_browser(window) == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser is not initialized");
      return PROTON_ERR_NOT_INITIALIZED;
    }
    cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
    if (host == NULL) {
      proton_engine_set_message(error, error_len,
                                "browser host is not available");
      return PROTON_ERR_ENGINE;
    }
    const double factor = (double)action->value / 100.0;
    host->set_zoom_level(host, log(factor) / log(1.2));
    host->base.release((cef_base_ref_counted_t *)host);
    window->zoom_percent = action->value;
    proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
    return PROTON_OK;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "native window operation is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  switch (action->kind) {
  case PROTON_ENGINE_WINDOW_MINIMIZE:
    gtk_window_iconify(GTK_WINDOW(window->window));
    break;
  case PROTON_ENGINE_WINDOW_MAXIMIZE:
    gtk_window_maximize(GTK_WINDOW(window->window));
    break;
  case PROTON_ENGINE_WINDOW_RESTORE:
    gtk_window_unfullscreen(GTK_WINDOW(window->window));
    gtk_window_unmaximize(GTK_WINDOW(window->window));
    gtk_window_deiconify(GTK_WINDOW(window->window));
    break;
  case PROTON_ENGINE_WINDOW_SET_FULLSCREEN:
  case PROTON_ENGINE_WINDOW_SET_KIOSK:
    if (action->value != 0 &&
        (action->kind == PROTON_ENGINE_WINDOW_SET_KIOSK ||
         window->fullscreenable)) {
      gtk_window_fullscreen(GTK_WINDOW(window->window));
    } else if (action->value == 0) {
      gtk_window_unfullscreen(GTK_WINDOW(window->window));
    }
    break;
  case PROTON_ENGINE_WINDOW_SET_POSITION:
    gtk_window_move(GTK_WINDOW(window->window), action->x, action->y);
    break;
  case PROTON_ENGINE_WINDOW_SET_ALWAYS_ON_TOP:
    gtk_window_set_keep_above(GTK_WINDOW(window->window),
                              action->value != 0);
    window->always_on_top = action->value != 0;
    break;
  case PROTON_ENGINE_WINDOW_SET_RESIZABLE:
    gtk_window_set_resizable(GTK_WINDOW(window->window), action->value != 0);
    break;
  default:
    proton_engine_set_message(error, error_len, "unknown window action");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
  return PROTON_OK;
}

int32_t proton_engine_window_get_state(
    proton_engine_window_t *window,
    proton_engine_window_state_t *out_state,
    char *error,
    size_t error_len) {
  if (window == NULL || out_state == NULL) {
    proton_engine_set_message(error, error_len,
                              "window and out_state are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  memset(out_state, 0, sizeof(*out_state));
  out_state->zoom_percent =
      window->zoom_percent > 0 ? window->zoom_percent : 100;
  out_state->scale_factor_percent = 100;
  out_state->theme = proton_engine_window_effective_theme(window);
  if (window->headless) {
    out_state->width = window->width;
    out_state->height = window->height;
    out_state->visible = !window->headless_hidden;
    return PROTON_OK;
  }
  if (window->window == NULL) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  gtk_window_get_position(GTK_WINDOW(window->window), &out_state->x,
                          &out_state->y);
  gtk_window_get_size(GTK_WINDOW(window->window), &out_state->width,
                      &out_state->height);
  GdkWindow *gdk_window = gtk_widget_get_window(window->window);
  if (gdk_window != NULL) {
    GdkDisplay *display = gdk_window_get_display(gdk_window);
    GdkMonitor *monitor =
        gdk_display_get_monitor_at_window(display, gdk_window);
    if (monitor != NULL) {
      GdkRectangle geometry = {0};
      GdkRectangle work = {0};
      gdk_monitor_get_geometry(monitor, &geometry);
      gdk_monitor_get_workarea(monitor, &work);
      out_state->monitor_x = geometry.x;
      out_state->monitor_y = geometry.y;
      out_state->monitor_width = geometry.width;
      out_state->monitor_height = geometry.height;
      out_state->work_x = work.x;
      out_state->work_y = work.y;
      out_state->work_width = work.width;
      out_state->work_height = work.height;
    }
    out_state->scale_factor_percent =
        gdk_window_get_scale_factor(gdk_window) * 100;
    GdkWindowState state = gdk_window_get_state(gdk_window);
    out_state->minimized =
        (state & GDK_WINDOW_STATE_ICONIFIED) != 0 ? 1 : 0;
    out_state->maximized =
        (state & GDK_WINDOW_STATE_MAXIMIZED) != 0 ? 1 : 0;
    out_state->fullscreen =
        (state & GDK_WINDOW_STATE_FULLSCREEN) != 0 ? 1 : 0;
  }
  out_state->visible = gtk_widget_get_visible(window->window) ? 1 : 0;
  out_state->focused =
      gtk_window_has_toplevel_focus(GTK_WINDOW(window->window)) ? 1 : 0;
  out_state->always_on_top = window->always_on_top;
  return PROTON_OK;
}

int32_t proton_engine_window_set_close_interception(
    proton_engine_window_t *window, int32_t enabled, char *error,
    size_t error_len) {
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  window->close_interception_enabled = enabled != 0;
  if (window->close_interception_enabled) {
    window->close_authorized = 0;
  }
  if (!window->close_interception_enabled) {
    window->close_request_pending = 0;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_respond_close_request(
    proton_engine_window_t *window, uint64_t request_id, int32_t allow,
    char *error, size_t error_len) {
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (!window->close_request_pending ||
      window->close_request_id != request_id) {
    proton_engine_set_message(error, error_len,
                              "window close request is no longer pending");
    return PROTON_ERR_STALE_WINDOW_REQUEST;
  }
  window->close_request_pending = 0;
  if (allow && !window->closed) {
    window->close_authorized = 1;
    if (window->headless) {
      return proton_engine_window_close(window, error, error_len);
    }
    if (window->window != NULL) {
      gtk_window_close(GTK_WINDOW(window->window));
    }
  } else if (!allow) {
    window->close_authorized = 0;
  }
  proton_engine_signal_wait_source(PROTON_WAIT_PLATFORM);
  return PROTON_OK;
}

int32_t proton_engine_window_load_url(proton_engine_window_t *window,
                                      const char *url,
                                      char *error,
                                      size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_load_url(
      proton_engine_window_browser(window), url != NULL ? url : "about:blank",
      error, error_len);
}

int32_t proton_engine_window_eval(proton_engine_window_t *window,
                                  const char *script,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_eval(
      proton_engine_window_browser(window), script, "proton://eval.js",
      error, error_len);
}

int32_t proton_engine_window_get_browser_focus_state(
    proton_engine_window_t *window, int32_t *out_focused,
    char *error, size_t error_len) {
  if (window == NULL || window->browser_session == NULL ||
      proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  if (out_focused == NULL) {
    proton_engine_set_message(error, error_len, "focus output is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    return proton_browser_headless_is_focused(
        proton_engine_window_browser(window), out_focused, error, error_len);
  }
  cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
  if (host == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser host is not available");
    return PROTON_ERR_ENGINE;
  }
  const Window browser_window = (Window)host->get_window_handle(host);
  host->base.release((cef_base_ref_counted_t *)host);
  GdkWindow *host_window = window->browser_host == NULL
                               ? NULL
                               : gtk_widget_get_window(window->browser_host);
  Display *display = host_window == NULL ? NULL
                                         : GDK_WINDOW_XDISPLAY(host_window);
  if (display == NULL || browser_window == None) {
    proton_engine_set_message(error, error_len,
                              "browser window is not available");
    return PROTON_ERR_ENGINE;
  }
  *out_focused =
      proton_engine_x11_window_is_focused(display, browser_window);
  return PROTON_OK;
}

int32_t proton_engine_window_get_devtools_state(
    proton_engine_window_t *window, int32_t *out_opened,
    char *error, size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_is_devtools_opened(
      proton_engine_window_browser(window), out_opened, error, error_len);
}

int32_t proton_engine_window_get_navigation_state(
    proton_engine_window_t *window, int32_t *out_can_go_back,
    int32_t *out_can_go_forward, char *error, size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_navigation_state(
      proton_engine_window_browser(window), out_can_go_back, out_can_go_forward, error, error_len);
}

int32_t proton_engine_window_set_audio_muted(
    proton_engine_window_t *window, int32_t muted, char *error,
    size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_set_audio_muted(
      proton_engine_window_browser(window), muted, error, error_len);
}

int32_t proton_engine_window_is_audio_muted(
    proton_engine_window_t *window, int32_t *out_muted, char *error,
    size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_is_audio_muted(
      proton_engine_window_browser(window), out_muted, error, error_len);
}

int32_t proton_engine_window_emit_bridge_event_json(
    proton_engine_window_t *window, const char *event_json,
    char *error, size_t error_len) {
  return proton_engine_bridge_host_emit(
      proton_engine_window_bridge_host(window),
      window != NULL ? proton_engine_window_browser(window) : NULL,
      event_json, error, error_len);
}

proton_window_id_t
proton_engine_window_public_id(proton_engine_window_t *window) {
  return window != NULL ? window->public_window_id : PROTON_INVALID_HANDLE;
}

#endif
