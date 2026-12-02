#if defined(_WIN32)

#include "win_internal.h"
#include "win_geometry.h"
#include "../../proton_config.h"
#include "../../proton_event.h"

#include "../cef_common/bridge_request.h"
#include "../cef_common/bridge_renderer.h"
#include "../cef_common/browser_session.h"
#include "../cef_common/message.h"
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

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shobjidl.h>
#include <windowsx.h>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

#define PROTON_WINDOWS_DARK_MODE_MIN_BUILD 17763
#define PROTON_WINDOWS_DARK_MODE_ATTRIBUTE_TRANSITION_BUILD 18985
#define PROTON_DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1 19
#define PROTON_DWMWA_USE_IMMERSIVE_DARK_MODE 20
// The taskbar reports a thumbnail-toolbar click through WM_COMMAND with this
// notification code, and the button id in the low word of wParam. The base id
// is the value Electron uses so a click maps back to one button slot.
#define PROTON_THUMBAR_CLICKED 0x1800
#define PROTON_THUMBAR_BUTTON_ID_BASE 40001

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int proton_engine_browser_hwnd_is_focused(HWND browser_hwnd) {
  const HWND focused = GetFocus();
  return browser_hwnd != NULL && focused != NULL &&
         (focused == browser_hwnd || IsChild(browser_hwnd, focused));
}

static DWORD proton_engine_windows_build_number(void) {
  static int initialized = 0;
  static DWORD build_number = 0;
  if (!initialized) {
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll != NULL) {
      typedef LONG(WINAPI * proton_rtl_get_version_proc)(OSVERSIONINFOW *);
      proton_rtl_get_version_proc get_version =
          (proton_rtl_get_version_proc)GetProcAddress(ntdll, "RtlGetVersion");
      if (get_version != NULL) {
        OSVERSIONINFOW version = {0};
        version.dwOSVersionInfoSize = sizeof(version);
        if (get_version(&version) == 0) {
          build_number = version.dwBuildNumber;
        }
      }
    }
    initialized = 1;
  }
  return build_number;
}

static int proton_engine_windows_high_contrast(void) {
  HIGHCONTRASTW high_contrast = {0};
  high_contrast.cbSize = sizeof(high_contrast);
  return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(high_contrast),
                               &high_contrast, 0) &&
         (high_contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

static proton_window_theme_t proton_engine_windows_system_theme(void) {
  DWORD light = 1;
  DWORD size = sizeof(light);
  LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
  return status == ERROR_SUCCESS && light == 0 &&
                 !proton_engine_windows_high_contrast()
             ? PROTON_WINDOW_THEME_DARK
             : PROTON_WINDOW_THEME_LIGHT;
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
  HIGHCONTRASTW contrast = {0};
  contrast.cbSize = sizeof(contrast);
  if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)) {
    proton_engine_set_message(error, error_len, "failed to read system contrast");
    return PROTON_ERR_PLATFORM;
  }
  DWORD light = 1;
  DWORD size = sizeof(light);
  LSTATUS status = RegGetValueW(
      HKEY_CURRENT_USER,
      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
      L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
  if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND &&
      status != ERROR_PATH_NOT_FOUND) {
    proton_engine_set_message(error, error_len, "failed to read system color scheme");
    return PROTON_ERR_PLATFORM;
  }
  *out_dark_colors = light == 0 ? 1 : 0;
  *out_high_contrast_colors = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
  return PROTON_OK;
}

// Publish once per observable system appearance
// change. The snapshot is compared against the last one this process
// published, so the system-wide WM_SETTINGCHANGE broadcast, repeated window
// messages collapse to one event.
// `runtime` only selects the wait source that wakes the application loop.
static void proton_engine_publish_native_theme_change(
    proton_engine_runtime_t *runtime) {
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
  proton_engine_signal_wait_source(runtime, PROTON_WAIT_PLATFORM);
}

static proton_window_theme_t
proton_engine_window_effective_theme(const proton_engine_window_t *window) {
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
  return proton_engine_windows_system_theme();
}

static void proton_engine_window_refresh_non_client_theme(
    proton_engine_window_t *window, int redraw) {
  if (window == NULL) {
    return;
  }
  window->current_theme = proton_engine_window_effective_theme(window);
  DWORD build_number = proton_engine_windows_build_number();
  if (build_number < PROTON_WINDOWS_DARK_MODE_MIN_BUILD) {
    window->current_theme = PROTON_WINDOW_THEME_LIGHT;
    return;
  }
  if (window->hwnd == NULL) {
    return;
  }
  DWORD attribute =
      build_number <= PROTON_WINDOWS_DARK_MODE_ATTRIBUTE_TRANSITION_BUILD
          ? PROTON_DWMWA_USE_IMMERSIVE_DARK_MODE_BEFORE_20H1
          : PROTON_DWMWA_USE_IMMERSIVE_DARK_MODE;
  const BOOL use_dark_caption =
      window->current_theme == PROTON_WINDOW_THEME_DARK;
  (void)DwmSetWindowAttribute(window->hwnd, attribute, &use_dark_caption,
                              sizeof(use_dark_caption));
  if (redraw && window->custom_titlebar.height > 0) {
    InvalidateRect(window->hwnd, NULL, FALSE);
  } else if (redraw) {
    BOOL active = GetActiveWindow() == window->hwnd;
    DefWindowProcW(window->hwnd, WM_NCACTIVATE, active ? FALSE : TRUE, 0);
    DefWindowProcW(window->hwnd, WM_NCACTIVATE, active ? TRUE : FALSE, 0);
  }
}

static void proton_engine_window_remember_browser_focus(
    proton_engine_window_t *window) {
  HWND focused = GetFocus();
  if (focused == NULL || !IsChild(window->hwnd, focused)) {
    return;
  }
  window->focused_view_id = 0;
  for (proton_engine_view_t *view = window->views; view != NULL;
       view = view->next) {
    if (!view->closed && view->hwnd != NULL &&
        (focused == view->hwnd || IsChild(view->hwnd, focused))) {
      window->focused_view_id = view->native_id;
      break;
    }
  }
}

static void proton_engine_window_restore_browser_focus(
    proton_engine_window_t *window) {
  if (window == NULL || !window->focusable || window->closed ||
      window->destroy_requested || !IsWindowEnabled(window->hwnd) ||
      proton_browser_lifecycle_state(window->browser_lifecycle) !=
          PROTON_BROWSER_LIVE) {
    return;
  }
  cef_browser_t *browser = proton_engine_window_browser(window);
  for (proton_engine_view_t *view = window->views; view != NULL;
       view = view->next) {
    if (view->native_id == window->focused_view_id && !view->closed &&
        view->visible && view->hwnd != NULL &&
        proton_browser_lifecycle_state(view->browser_lifecycle) ==
            PROTON_BROWSER_LIVE) {
      browser = proton_engine_view_browser(view);
      break;
    }
  }
  if (browser != NULL) {
    cef_browser_host_t *host = browser->get_host(browser);
    if (host != NULL) {
      host->set_focus(host, 1);
      host->base.release((cef_base_ref_counted_t *)host);
    }
  }
}

static LRESULT CALLBACK proton_engine_window_proc(HWND hwnd,
                                                  UINT msg,
                                                  WPARAM wparam,
                                                  LPARAM lparam) {
  proton_engine_window_t *window =
      (proton_engine_window_t *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
  const int custom_titlebar = window != NULL && window->titlebar_overlay &&
                             window->custom_titlebar.height > 0;
  if (custom_titlebar &&
      proton_engine_custom_titlebar_mouse(window, msg, wparam, lparam)) {
    return 0;
  }
  switch (msg) {
  case PROTON_ENGINE_WM_DESTROY_SELF:
    // Self-destruction deferred from OnBeforeClose; the owning engine window
    // may already be freed, so only the HWND is touched here.
    DestroyWindow(hwnd);
    return 0;
  case PROTON_ENGINE_WM_DESTROY_CHILD: {
    HWND child = (HWND)lparam;
    if (child != NULL && IsWindow(child) && GetParent(child) == hwnd) {
      DestroyWindow(child);
    }
    return 0;
  }
  case WM_NCCREATE: {
    CREATESTRUCTW *create = (CREATESTRUCTW *)lparam;
    window = (proton_engine_window_t *)create->lpCreateParams;
    if (window != NULL) {
      window->hwnd = hwnd;
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)window);
    }
    break;
  }
  case WM_GETOBJECT:
    if (window != NULL && (LONG)lparam == OBJID_CLIENT) {
      proton_engine_runtime_accessibility_requested(window->runtime);
    }
    break;
  case WM_NCCALCSIZE:
    if (window != NULL && window->titlebar_overlay && wparam == TRUE &&
        !(custom_titlebar && window->fullscreen)) {
      NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lparam;
      LONG proposed_top = params->rgrc[0].top;
      LRESULT result = DefWindowProcW(hwnd, msg, wparam, lparam);
      if (result != 0) {
        return result;
      }
      params->rgrc[0].top =
          proposed_top +
          (IsZoomed(hwnd) ? proton_engine_overlay_frame_top_thickness(hwnd)
                          : 0);
      return 0;
    }
    break;
  case WM_NCACTIVATE:
    if (custom_titlebar && !IsIconic(hwnd)) {
      // Keep activation behavior without repainting the system caption.
      return DefWindowProcW(hwnd, msg, wparam, -1);
    }
    break;
  case WM_MOUSEACTIVATE:
    if (window != NULL && !window->focusable) {
      return MA_NOACTIVATE;
    }
    break;
  case WM_NCHITTEST:
    if (window != NULL && window->titlebar_overlay) {
      return proton_engine_overlay_hit_test(hwnd, lparam);
    }
    break;
  case WM_GETMINMAXINFO:
    if (window != NULL) {
      bool handled = false;
      UINT dpi = proton_win_window_dpi(hwnd);
      MINMAXINFO *minmax = (MINMAXINFO *)lparam;
      if (window->titlebar_overlay) {
      HMONITOR monitor =
          MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
      MONITORINFO monitor_info;
      memset(&monitor_info, 0, sizeof(monitor_info));
      monitor_info.cbSize = sizeof(monitor_info);
      if (monitor != NULL && GetMonitorInfoW(monitor, &monitor_info)) {
        minmax->ptMaxPosition.x =
            monitor_info.rcWork.left - monitor_info.rcMonitor.left;
        minmax->ptMaxPosition.y =
            monitor_info.rcWork.top - monitor_info.rcMonitor.top;
        minmax->ptMaxSize.x =
            monitor_info.rcWork.right - monitor_info.rcWork.left;
        minmax->ptMaxSize.y =
            monitor_info.rcWork.bottom - monitor_info.rcWork.top;
          handled = true;
        }
      }
      if (proton_win_tracking_sizes(
              window->resizable, window->width, window->height,
              window->min_width, window->min_height, window->max_width,
              window->max_height, dpi, minmax)) {
        handled = true;
      }
      if (handled) {
        return 0;
      }
    }
    break;
  case WM_DPICHANGED:
    if (window != NULL) {
      proton_engine_signal_wait_source(window->runtime,
                                       PROTON_WAIT_PLATFORM);
    }
    if (window != NULL) {
      RECT *suggested = (RECT *)lparam;
      SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                   suggested->right - suggested->left,
                   suggested->bottom - suggested->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      if (window->titlebar_overlay) {
        proton_engine_overlay_apply_frame(window);
      }
      if (custom_titlebar) {
        proton_engine_custom_titlebar_relayout(window);
      } else {
        RECT client;
        if (GetClientRect(hwnd, &client)) {
          proton_engine_resize_browser(window, client.right - client.left,
                                       client.bottom - client.top);
        }
        proton_engine_window_layout_views(window);
      }
      return 0;
    }
    break;
  case WM_PARENTNOTIFY:
    if (window != NULL && window->titlebar_overlay &&
        LOWORD(wparam) == WM_CREATE) {
      proton_engine_overlay_subclass_browser(window, (HWND)lparam);
    }
    break;
  case WM_SETFOCUS:
    // CEF must restore native input/IME focus as well as DOM focus.
    proton_engine_window_restore_browser_focus(window);
    return 0;
  case WM_ACTIVATE:
    if (window != NULL && LOWORD(wparam) == WA_INACTIVE) {
      proton_engine_window_remember_browser_focus(window);
    }
    if (window != NULL) {
      proton_engine_signal_wait_source(window->runtime,
                                       PROTON_WAIT_PLATFORM);
    }
    if (window != NULL && window->titlebar_overlay) {
      proton_engine_overlay_apply_frame(window);
      RECT client;
      if (GetClientRect(hwnd, &client)) {
        proton_engine_resize_browser(window, client.right - client.left,
                                     client.bottom - client.top);
      }
    }
    break;
  case WM_ENTERSIZEMODAL:
    if (window != NULL) {
      window->sizing_modal_loop = 1;
    }
    return 0;
  case WM_EXITSIZEMODAL:
    if (window != NULL) {
      window->sizing_modal_loop = 0;
    }
    return 0;
  case WM_SIZE:
    if (window != NULL) {
      proton_engine_resize_browser(window, LOWORD(lparam), HIWORD(lparam));
      if (custom_titlebar) {
        proton_engine_custom_titlebar_layout(window);
        InvalidateRect(hwnd, NULL, FALSE);
      }
      proton_engine_signal_wait_source(window->runtime,
                                       PROTON_WAIT_PLATFORM);
      if (window->sizing_modal_loop) {
        proton_engine_pump_cef_message_loop();
      }
    }
    return 0;
  case WM_SIZING:
    if (window != NULL && window->aspect_ratio > 0.0 &&
        window->resizable && lparam != 0) {
      RECT *rect = (RECT *)lparam;
      const int edge = (int)wparam;
      RECT current_window;
      RECT current_client;
      int frame_width = 0;
      int frame_height = 0;
      if (GetWindowRect(hwnd, &current_window) &&
          GetClientRect(hwnd, &current_client)) {
        frame_width = (current_window.right - current_window.left) -
                      (current_client.right - current_client.left);
        frame_height = (current_window.bottom - current_window.top) -
                       (current_client.bottom - current_client.top);
      }
      int client_width = (rect->right - rect->left) - frame_width;
      int client_height = (rect->bottom - rect->top) - frame_height;
      if (client_width > 0 && client_height > 0) {
        if (edge == WMSZ_LEFT || edge == WMSZ_RIGHT) {
          client_height = (int)lround((double)client_width /
                                      window->aspect_ratio);
        } else if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM) {
          client_width = (int)lround((double)client_height *
                                     window->aspect_ratio);
        } else {
          int height_from_width = (int)lround((double)client_width /
                                              window->aspect_ratio);
          int width_from_height = (int)lround((double)client_height *
                                              window->aspect_ratio);
          if (abs(height_from_width - client_height) <=
              abs(width_from_height - client_width)) {
            client_height = height_from_width;
          } else {
            client_width = width_from_height;
          }
        }
        const int outer_width = client_width + frame_width;
        const int outer_height = client_height + frame_height;
        if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT ||
            edge == WMSZ_BOTTOMLEFT) {
          rect->left = rect->right - outer_width;
        } else {
          rect->right = rect->left + outer_width;
        }
        if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT ||
            edge == WMSZ_TOPRIGHT) {
          rect->top = rect->bottom - outer_height;
        } else {
          rect->bottom = rect->top + outer_height;
        }
      }
      return TRUE;
    }
    break;
  case WM_MOVING:
    if (window != NULL && !window->movable) {
      // Electron blocks manual frame movement by restoring the current rect.
      // Programmatic SetWindowPos calls do not enter this message path.
      GetWindowRect(hwnd, (RECT *)lparam);
      return TRUE;
    }
    break;
  case WM_MOVE:
  case WM_DISPLAYCHANGE:
    if (window != NULL) {
      if (window->theme_preference ==
          PROTON_WINDOW_THEME_PREFERENCE_SYSTEM) {
        proton_engine_window_refresh_non_client_theme(window, 0);
      }
      proton_engine_signal_wait_source(window->runtime,
                                       PROTON_WAIT_PLATFORM);
    }
    break;
  case WM_THEMECHANGED:
  case WM_SETTINGCHANGE:
    if (window != NULL) {
      if (window->theme_preference ==
          PROTON_WINDOW_THEME_PREFERENCE_SYSTEM) {
        proton_engine_window_refresh_non_client_theme(window, 0);
      }
      proton_engine_publish_native_theme_change(window->runtime);
      proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
    }
    break;
  case WM_STYLECHANGED:
    if (custom_titlebar && (int)wparam == GWL_STYLE) {
      const STYLESTRUCT *style = (const STYLESTRUCT *)lparam;
      if ((style->styleOld ^ style->styleNew) &
          (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) {
        proton_engine_custom_titlebar_layout(window);
      }
    }
    break;
  case WM_ERASEBKGND:
    if (window != NULL && window->titlebar_overlay) {
      RECT client;
      GetClientRect(hwnd, &client);
      FillRect((HDC)wparam, &client, (HBRUSH)GetStockObject(BLACK_BRUSH));
      return 1;
    }
    break;
  case WM_PAINT:
    if (window != NULL && window->titlebar_overlay) {
      PAINTSTRUCT paint;
      HDC dc = BeginPaint(hwnd, &paint);
      FillRect(dc, &paint.rcPaint, (HBRUSH)GetStockObject(BLACK_BRUSH));
      EndPaint(hwnd, &paint);
      return 0;
    }
    break;
  case WM_SYSCOMMAND:
    if (window != NULL && (wparam & 0xfff0) == SC_CLOSE &&
        !window->closable) {
      return 0;
    }
    break;
  case WM_CLOSE:
    if (window != NULL) {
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
          proton_engine_signal_wait_source(window->runtime,
                                           PROTON_WAIT_PLATFORM);
        }
        return 0;
      }
      if (proton_engine_window_browser(window) != NULL) {
        cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
        if (host != NULL) {
          int allow_close = 0;
          if (host->is_ready_to_be_closed != NULL &&
              host->is_ready_to_be_closed(host)) {
            allow_close = 1;
          } else if (host->try_close_browser != NULL) {
            proton_browser_lifecycle_note_close_requested(
                window->browser_lifecycle, 0);
            allow_close = host->try_close_browser(host);
          } else if (proton_browser_lifecycle_state(
                         window->browser_lifecycle) !=
                     PROTON_BROWSER_CLOSING) {
            proton_browser_lifecycle_request_close(
                window->browser_lifecycle, 0);
          }
          host->base.release((cef_base_ref_counted_t *)host);
          if (!allow_close) {
            return 0;
          }
        }
      }
      DestroyWindow(hwnd);
      return 0;
    }
    break;
  case WM_COMMAND:
    if (window != NULL) {
      if (custom_titlebar && HIWORD(wparam) == BN_CLICKED &&
          proton_engine_custom_titlebar_click(window, (HWND)lparam)) {
        return 0;
      }
      if (HIWORD(wparam) == PROTON_THUMBAR_CLICKED) {
        const int index = (int)LOWORD(wparam) - PROTON_THUMBAR_BUTTON_ID_BASE;
        if (index >= 0 && index < PROTON_THUMBAR_MAX_BUTTONS &&
            window->thumbar_ids[index] != NULL) {
          proton_event_t *event =
              proton_event_create_window(PROTON_EVENT_TASKBAR_BUTTON_CLICKED,
                                         window->public_window_id);
          if (event != NULL) {
            if (!proton_event_set_text(&event->command_id,
                                       window->thumbar_ids[index])) {
              proton_event_destroy(event);
            } else {
              (void)proton_event_publish(event);
            }
            proton_engine_signal_wait_source(window->runtime,
                                             PROTON_WAIT_PLATFORM);
          }
        }
        return 0;
      }
      if (HIWORD(wparam) == 0 && window->app_menu_bindings != NULL) {
        proton_win_menu_dispatch_command(window, LOWORD(wparam));
        return 0;
      }
    }
    break;
  case WM_DESTROY:
    if (window != NULL) {
      proton_win_menu_cleanup_window(window);
      if (window->window_icon != NULL) {
        DestroyIcon(window->window_icon);
        window->window_icon = NULL;
      }
      for (int index = 0; index < PROTON_THUMBAR_MAX_BUTTONS; index++) {
        free(window->thumbar_ids[index]);
        window->thumbar_ids[index] = NULL;
      }
      window->thumbar_buttons_added = 0;
      if (window->modal_parent && window->parent_hwnd != NULL &&
          IsWindow(window->parent_hwnd)) {
        EnableWindow(window->parent_hwnd, TRUE);
      }
      window->closed = 1;
      window->sizing_modal_loop = 0;
      window->hwnd = NULL;
    }
    return 0;
  default:
    break;
  }
  if (window != NULL && window->titlebar_overlay && !custom_titlebar) {
    LRESULT dwm_result = 0;
    if (DwmDefWindowProc(hwnd, msg, wparam, lparam, &dwm_result)) {
      return dwm_result;
    }
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

/* Registered on demand by window creation; also used by the window-geometry
 * tests, which drive the real window procedure with a synthetic
 * WM_DPICHANGED. */
void proton_engine_register_window_class(void) {
  static int registered = 0;
  if (registered) {
    return;
  }
  WNDCLASSW wc;
  memset(&wc, 0, sizeof(wc));
  wc.lpfnWndProc = proton_engine_window_proc;
  wc.hInstance = GetModuleHandleW(NULL);
  wc.lpszClassName = PROTON_ENGINE_WINDOW_CLASS;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  RegisterClassW(&wc);
  registered = 1;
}

cef_load_handler_t *CEF_CALLBACK
proton_engine_client_get_load_handler(cef_client_t *self);
cef_life_span_handler_t *CEF_CALLBACK
proton_engine_client_get_life_span_handler(cef_client_t *self);
static cef_drag_handler_t *CEF_CALLBACK
proton_engine_client_get_drag_handler(cef_client_t *self);
static cef_request_handler_t *CEF_CALLBACK
proton_engine_client_get_request_handler(cef_client_t *self);
static cef_download_handler_t *CEF_CALLBACK
proton_engine_client_get_download_handler(cef_client_t *self);
static cef_permission_handler_t *CEF_CALLBACK
proton_engine_client_get_permission_handler(cef_client_t *self);
cef_render_handler_t *CEF_CALLBACK
proton_engine_client_get_render_handler(cef_client_t *self);

static int proton_engine_window_device_to_dip(HWND hwnd, int value) {
  UINT dpi = GetDpiForWindow(hwnd);
  if (dpi == 0) {
    dpi = USER_DEFAULT_SCREEN_DPI;
  }
  return MulDiv(value, USER_DEFAULT_SCREEN_DPI, (int)dpi);
}

void proton_engine_custom_titlebar_relayout(proton_engine_window_t *window) {
  RECT client;
  if (GetClientRect(window->hwnd, &client)) {
    proton_engine_resize_browser(window, client.right, client.bottom);
  }
  proton_engine_window_layout_views(window);
  proton_engine_custom_titlebar_layout(window);
  InvalidateRect(window->hwnd, NULL, FALSE);
}

static proton_engine_titlebar_area_t
proton_engine_window_titlebar_area(
    proton_engine_window_t *window) {
  proton_engine_titlebar_area_t area = {
      .zoom_percent =
          window != NULL && window->zoom_percent > 0 ? window->zoom_percent
                                                     : 100,
  };
  if (window == NULL || !window->titlebar_overlay || window->hwnd == NULL ||
      window->fullscreen) {
    return area;
  }
  RECT client = {0};
  if (!GetClientRect(window->hwnd, &client) || client.right <= client.left ||
      client.bottom <= client.top) {
    return area;
  }
  RECT controls = {0};
  const int custom = window->custom_titlebar.height > 0;
  if (!proton_engine_overlay_controls_rect(window, &controls)) {
    if (custom) {
      return area;
    }
    UINT dpi = GetDpiForWindow(window->hwnd);
    if (dpi == 0) {
      dpi = USER_DEFAULT_SCREEN_DPI;
    }
    int button_width = GetSystemMetricsForDpi(SM_CXSIZE, dpi);
    controls.left = max(client.left, client.right - button_width * 3);
    controls.top = client.top;
    controls.right = client.right;
    controls.bottom = min(
        client.bottom,
        client.top + proton_engine_overlay_caption_band_height(window->hwnd));
  }
  controls.left = max(client.left, min(client.right, controls.left));
  controls.right = max(client.left, min(client.right, controls.right));
  int left_space = controls.left - client.left;
  int right_space = client.right - controls.right;
  int safe_left = left_space >= right_space ? client.left : controls.right;
  int safe_right = left_space >= right_space ? controls.left : client.right;
  int safe_height = controls.bottom - client.top;
  if (!custom) {
    safe_height = min(
        client.bottom - client.top,
        max(safe_height,
            proton_engine_overlay_caption_band_height(window->hwnd)));
  }
  area.x = proton_engine_window_device_to_dip(
      window->hwnd, safe_left - client.left);
  area.y = 0;
  area.width = proton_engine_window_device_to_dip(
      window->hwnd, safe_right - safe_left);
  area.height =
      proton_engine_window_device_to_dip(window->hwnd, safe_height);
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

static int32_t proton_engine_window_create_browser(
    proton_engine_window_t *window,
    const char *initial_url,
    char *error,
    size_t error_len) {
  if (window == NULL ||
      proton_browser_lifecycle_client(window->browser_lifecycle) == NULL ||
      (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len,
                              "window is not ready for browser creation");
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  int browser_width = window->width;
  int browser_height = window->height;
  RECT rect = {0};
  if (!window->headless && GetClientRect(window->hwnd, &rect)) {
    browser_width = rect.right - rect.left;
    browser_height = rect.bottom - rect.top;
  }

  cef_window_info_t window_info;
  cef_browser_settings_t browser_settings;
  cef_string_t url = {0};
  memset(&window_info, 0, sizeof(window_info));
  memset(&browser_settings, 0, sizeof(browser_settings));
  window_info.size = sizeof(window_info);
  browser_settings.size = sizeof(browser_settings);
  if (window->headless) {
    window_info.windowless_rendering_enabled = 1;
    window_info.runtime_style = CEF_RUNTIME_STYLE_ALLOY;
  } else {
    window_info.parent_window = window->hwnd;
    window_info.style =
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS;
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
      &window_info, proton_browser_lifecycle_client(window->browser_lifecycle), &url, &browser_settings, extra_info, NULL);
  cef_string_clear(&window_info.window_name);
  cef_string_clear(&url);

  if (created_browser == NULL) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    proton_engine_set_message(error, error_len, "browser creation failed");
    return PROTON_ERR_ENGINE;
  }
  proton_browser_lifecycle_adopt_created(window->browser_lifecycle,
                                         created_browser);
  proton_engine_resize_browser(window, browser_width, browser_height);
  return PROTON_OK;
}

int32_t proton_engine_window_create(
    proton_engine_runtime_t *runtime,
    const proton_engine_window_config_t *input_config,
    proton_engine_window_t **out_window, char *error, size_t error_len) {
  proton_engine_publish_native_theme_change(runtime);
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

  if (runtime->headless && config.titlebar_overlay) {
    proton_engine_set_message(
        error, error_len,
        "titlebar overlay is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (!runtime->headless) {
    proton_engine_register_window_class();
  }
  proton_engine_window_t *window =
      (proton_engine_window_t *)calloc(1, sizeof(*window));
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "failed to allocate window");
    return PROTON_ERR_ENGINE;
  }
  window->width = config.width;
  window->height = config.height;
  window->headless = runtime->headless;
  window->size_hint = config.size_hint;
  window->resizable = config.size_hint != 1;
  window->movable = 1;
  window->minimizable = 1;
  window->maximizable = 1;
  window->closable = 1;
  window->focusable = 1;
  window->fullscreenable = 1;
  window->enabled = 1;
  window->ignore_mouse_events = 0;
  window->ignore_mouse_forward = 0;
  window->min_width = config.size_hint == 2 ? config.width : 0;
  window->min_height = config.size_hint == 2 ? config.height : 0;
  window->max_width = config.size_hint == 3 ? config.width : 0;
  window->max_height = config.size_hint == 3 ? config.height : 0;
  window->titlebar_overlay = config.titlebar_overlay;
  if (window->titlebar_overlay && !window->headless) {
    proton_engine_utf8_to_wide(config.titlebar_minimize_label,
                               window->titlebar_minimize_label,
                               PROTON_ENGINE_MAX_LABEL_BYTES);
    proton_engine_utf8_to_wide(config.titlebar_maximize_label,
                               window->titlebar_maximize_label,
                               PROTON_ENGINE_MAX_LABEL_BYTES);
    proton_engine_utf8_to_wide(config.titlebar_restore_label,
                               window->titlebar_restore_label,
                               PROTON_ENGINE_MAX_LABEL_BYTES);
    proton_engine_utf8_to_wide(config.titlebar_close_label,
                               window->titlebar_close_label,
                               PROTON_ENGINE_MAX_LABEL_BYTES);
  }
  window->theme_preference = config.theme_preference;
  proton_engine_window_refresh_non_client_theme(window, 0);
  window->zoom_percent = 100;
  window->windowed_placement.length = sizeof(WINDOWPLACEMENT);
  window->runtime = runtime;
  window->public_window_id = config.public_window;
  window->bridge = proton_engine_bridge_host_create(
      runtime, config.public_window, config.bridge_config);
  window->browser_session = proton_browser_session_create(
      &config.browser_policy, config.web_request_config,
      proton_engine_browser_signal, window);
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
  proton_engine_client_t *client = proton_engine_client_new(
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
    wchar_t wide_title[512];
    proton_engine_utf8_to_wide(
        config.title, wide_title,
        (int)(sizeof(wide_title) / sizeof(wide_title[0])));
    DWORD window_style = WS_OVERLAPPEDWINDOW;
    if (window->size_hint == 1) {
      window_style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    }
    if (window->titlebar_overlay) {
      window_style |= WS_CLIPCHILDREN;
    }
    window->hwnd = CreateWindowExW(
        0, PROTON_ENGINE_WINDOW_CLASS, wide_title, window_style, CW_USEDEFAULT,
        CW_USEDEFAULT, config.width, config.height, NULL, NULL,
        GetModuleHandleW(NULL), window);
    if (window->hwnd == NULL) {
      proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
      proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
      proton_browser_session_destroy(window->browser_session);
      proton_engine_bridge_host_destroy(window->bridge);
      free(window);
      proton_engine_set_message(error, error_len, "window creation failed");
      return PROTON_ERR_PLATFORM;
    }
    /* CreateWindowEx chooses the monitor while the window is still hidden.
     * Resolve its actual DPI before showing it; CEF/Win32 use physical pixels,
     * whereas the application config and size constraints use logical pixels. */
    if (!proton_win_initialize_geometry(window->hwnd, config.width,
                                         config.height, config.size_hint)) {
      DestroyWindow(window->hwnd);
      window->hwnd = NULL;
      proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
      proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
      proton_browser_session_destroy(window->browser_session);
      proton_engine_bridge_host_destroy(window->bridge);
      free(window);
      proton_engine_set_message(error, error_len,
                                "failed to initialize window geometry");
      return PROTON_ERR_PLATFORM;
    }
    proton_engine_window_refresh_non_client_theme(window, 0);
    if (window->titlebar_overlay) {
      proton_engine_overlay_apply_frame(window);
      SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                       SWP_FRAMECHANGED);
    }
    ShowWindow(window->hwnd, SW_SHOW);
    if (runtime->menu_definition != NULL) {
      int32_t menu_status = proton_win_menu_apply_to_window(
          window, runtime->menu_definition, error, error_len);
      if (menu_status != PROTON_OK) {
        DestroyWindow(window->hwnd);
        window->hwnd = NULL;
        proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
        proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
        proton_browser_session_destroy(window->browser_session);
        proton_engine_bridge_host_destroy(window->bridge);
        free(window);
        return menu_status;
      }
    }
  }

  int32_t status =
      proton_engine_window_create_browser(window, config.initial_url, error,
                                          error_len);
  if (status != PROTON_OK) {
    proton_browser_lifecycle_creation_failed(window->browser_lifecycle);
    if (window->hwnd != NULL) {
      DestroyWindow(window->hwnd);
    }
    proton_browser_lifecycle_clear_owner(window->browser_lifecycle);
    proton_engine_bridge_host_destroy(window->bridge);
    proton_browser_session_destroy(window->browser_session);
    free(window->draggable_regions);
    free(window);
    return status;
  }

  proton_engine_window_list_add(window);
  *out_window = window;
  return PROTON_OK;
}

int32_t proton_engine_window_destroy(proton_engine_window_t *window,
                                     char *error,
                                     size_t error_len) {
  if (window == NULL) {
    return PROTON_OK;
  }
  proton_engine_dialog_cancel_window(window);
  if (proton_engine_window_browser(window) != NULL) {
    window->destroy_requested = 1;
    proton_engine_window_close_views(window);
    proton_engine_bridge_pending_remove_browser(window->runtime,
        proton_browser_lifecycle_browser_id(window->browser_lifecycle));
    proton_browser_lifecycle_request_close(window->browser_lifecycle, 1);
    return PROTON_OK;
  }
  window->destroy_requested = 1;
  proton_engine_window_close_views(window);
  if (window->hwnd != NULL) {
    DestroyWindow(window->hwnd);
    window->hwnd = NULL;
  }
  proton_engine_window_finalize_if_ready(window);
  return PROTON_OK;
}

int32_t proton_engine_window_show(proton_engine_window_t *window,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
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
    ShowWindow(window->hwnd, SW_SHOW);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_show_inactive(proton_engine_window_t *window,
                                           char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) return proton_engine_window_show(window, error, error_len);
  ShowWindow(window->hwnd, SW_SHOWNOACTIVATE);
  return PROTON_OK;
}

int32_t proton_engine_window_set_minimum_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  return PROTON_OK;
}

int32_t proton_engine_window_set_maximum_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  return PROTON_OK;
}

int32_t proton_engine_window_set_aspect_ratio(
    proton_engine_window_t *window, double aspect_ratio, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  return PROTON_OK;
}

int32_t proton_engine_window_set_movable(proton_engine_window_t *window,
                                         int32_t movable, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  window->movable = movable;
  return PROTON_OK;
}

int32_t proton_engine_window_set_opacity(proton_engine_window_t *window,
                                         double opacity, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  LONG_PTR extended_style = GetWindowLongPtrW(window->hwnd, GWL_EXSTYLE);
  SetLastError(0);
  if (SetWindowLongPtrW(window->hwnd, GWL_EXSTYLE,
                        extended_style | WS_EX_LAYERED) == 0 &&
      GetLastError() != 0) {
    proton_engine_set_message(error, error_len,
                              "failed to enable layered window opacity");
    return PROTON_ERR_PLATFORM;
  }
  if (!SetLayeredWindowAttributes(window->hwnd, 0,
                                  (BYTE)(bounded_opacity * 255.0), LWA_ALPHA)) {
    proton_engine_set_message(error, error_len,
                              "failed to update window opacity");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_skip_taskbar(proton_engine_window_t *window,
                                              int32_t skip, char *error,
                                              size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  ITaskbarList *taskbar = NULL;
  HRESULT hr = CoCreateInstance(&CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER,
                                &IID_ITaskbarList, (void **)&taskbar);
  if (FAILED(hr) || taskbar == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to create taskbar list");
    return PROTON_ERR_PLATFORM;
  }
  hr = taskbar->lpVtbl->HrInit(taskbar);
  if (SUCCEEDED(hr)) {
    hr = skip != 0 ? taskbar->lpVtbl->DeleteTab(taskbar, window->hwnd)
                   : taskbar->lpVtbl->AddTab(taskbar, window->hwnd);
  }
  taskbar->lpVtbl->Release(taskbar);
  if (FAILED(hr)) {
    proton_engine_set_message(error, error_len,
                              "failed to update taskbar visibility");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_content_protection(
    proton_engine_window_t *window, int32_t enabled, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  const DWORD affinity = enabled ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE;
  if (!SetWindowDisplayAffinity(window->hwnd, affinity)) {
    proton_engine_set_message(error, error_len,
                              "failed to update window display affinity");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_minimizable(
    proton_engine_window_t *window, int32_t minimizable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  DWORD style = window->fullscreen
                    ? window->windowed_style
                    : (DWORD)GetWindowLongW(window->hwnd, GWL_STYLE);
  if (minimizable) {
    style |= WS_MINIMIZEBOX;
  } else {
    style &= ~WS_MINIMIZEBOX;
  }
  if (window->fullscreen) {
    window->windowed_style = style;
  } else {
    SetLastError(0);
    if (SetWindowLongW(window->hwnd, GWL_STYLE, (LONG)style) == 0 &&
        GetLastError() != 0) {
      proton_engine_set_message(error, error_len, "failed to update window style");
      return PROTON_ERR_PLATFORM;
    }
    SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);
  }
  window->minimizable = minimizable;
  return PROTON_OK;
}

int32_t proton_engine_window_set_maximizable(
    proton_engine_window_t *window, int32_t maximizable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  DWORD style = window->fullscreen
                    ? window->windowed_style
                    : (DWORD)GetWindowLongW(window->hwnd, GWL_STYLE);
  if (maximizable) {
    style |= WS_MAXIMIZEBOX;
  } else {
    style &= ~WS_MAXIMIZEBOX;
  }
  if (window->fullscreen) {
    window->windowed_style = style;
  } else {
    SetLastError(0);
    if (SetWindowLongW(window->hwnd, GWL_STYLE, (LONG)style) == 0 &&
        GetLastError() != 0) {
      proton_engine_set_message(error, error_len, "failed to update window style");
      return PROTON_ERR_PLATFORM;
    }
    SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);
  }
  window->maximizable = maximizable;
  return PROTON_OK;
}

int32_t proton_engine_window_set_closable(
    proton_engine_window_t *window, int32_t closable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  HMENU system_menu = GetSystemMenu(window->hwnd, FALSE);
  if (system_menu == NULL ||
      EnableMenuItem(system_menu, SC_CLOSE,
                     MF_BYCOMMAND | (closable ? MF_ENABLED : MF_GRAYED)) ==
          (UINT)-1) {
    proton_engine_set_message(error, error_len,
                              "failed to update window close control");
    return PROTON_ERR_PLATFORM;
  }
  DrawMenuBar(window->hwnd);
  window->closable = closable;
  proton_engine_custom_titlebar_layout(window);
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
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  LONG_PTR style = GetWindowLongPtrW(window->hwnd, GWL_EXSTYLE);
  LONG_PTR updated = focusable ? (style & ~WS_EX_NOACTIVATE)
                               : (style | WS_EX_NOACTIVATE);
  SetLastError(0);
  if (SetWindowLongPtrW(window->hwnd, GWL_EXSTYLE, updated) == 0 &&
      GetLastError() != 0) {
    proton_engine_set_message(error, error_len,
                              "failed to update window focusability");
    return PROTON_ERR_PLATFORM;
  }
  window->focusable = focusable;
  return PROTON_OK;
}

int32_t proton_engine_window_hide(proton_engine_window_t *window,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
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
    ShowWindow(window->hwnd, SW_HIDE);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_close(proton_engine_window_t *window,
                                   char *error,
                                   size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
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
      proton_engine_signal_wait_source(window->runtime,
                                       PROTON_WAIT_PLATFORM);
    }
    return PROTON_OK;
  }
  if (window->headless) {
    if (proton_engine_window_browser(window) != NULL) {
      cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
      if (host == NULL) {
        proton_engine_set_message(error, error_len,
                                  "browser host is not available for close");
        return PROTON_ERR_ENGINE;
      }
      proton_browser_lifecycle_request_close(window->browser_lifecycle, 0);
      host->base.release((cef_base_ref_counted_t *)host);
    } else {
      window->closed = 1;
      proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
    }
  } else {
    PostMessageW(window->hwnd, WM_CLOSE, 0, 0);
  }
  return PROTON_OK;
}

int32_t proton_engine_window_is_closed(proton_engine_window_t *window) {
  return window == NULL || window->closed;
}

int32_t proton_engine_window_focus(proton_engine_window_t *window,
                                   char *error,
                                   size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    if (proton_engine_window_browser(window) != NULL) {
      cef_browser_host_t *host = proton_engine_window_browser(window)->get_host(proton_engine_window_browser(window));
      if (host != NULL) {
        host->set_focus(host, 1);
        host->base.release((cef_base_ref_counted_t *)host);
      }
    }
  } else {
    proton_engine_window_remember_browser_focus(window);
    SetForegroundWindow(window->hwnd);
    SetFocus(window->hwnd);
    // SetFocus sends no WM_SETFOCUS if the frame already owns focus (e.g.
    // it was activated before the browser was created).
    if (GetFocus() == window->hwnd) {
      proton_engine_window_restore_browser_focus(window);
    }
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_title(proton_engine_window_t *window,
                                       const char *title,
                                       char *error,
                                       size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window title is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  wchar_t wide_title[512];
  proton_engine_utf8_to_wide(title, wide_title,
                             (int)(sizeof(wide_title) / sizeof(wide_title[0])));
  SetWindowTextW(window->hwnd, wide_title);
  return PROTON_OK;
}

int32_t proton_engine_window_set_icon(proton_engine_window_t *window,
                                      const char *path, char *error,
                                      size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  wchar_t wide_path[PROTON_ENGINE_MAX_PATH_BYTES];
  if (proton_engine_utf8_to_wide(path, wide_path,
                                 (int)(sizeof(wide_path) / sizeof(wide_path[0]))) <= 0) {
    proton_engine_set_message(error, error_len, "icon path is not valid UTF-8");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  HICON icon = (HICON)LoadImageW(NULL, wide_path, IMAGE_ICON, 0, 0,
                                 LR_LOADFROMFILE | LR_DEFAULTSIZE);
  if (icon == NULL) {
    proton_engine_set_message(error, error_len, "failed to load window icon");
    return PROTON_ERR_PLATFORM;
  }
  if (window->window_icon != NULL) DestroyIcon(window->window_icon);
  window->window_icon = icon;
  SendMessageW(window->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
  SendMessageW(window->hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon);
  return PROTON_OK;
}

int32_t proton_engine_window_set_parent(proton_engine_window_t *window,
                                        proton_engine_window_t *parent,
                                        int32_t modal, char *error,
                                        size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  if (window->modal_parent && window->parent_hwnd != NULL &&
      IsWindow(window->parent_hwnd)) {
    EnableWindow(window->parent_hwnd, TRUE);
  }
  HWND parent_hwnd = parent != NULL ? parent->hwnd : NULL;
  SetLastError(0);
  if (SetWindowLongPtrW(window->hwnd, GWLP_HWNDPARENT,
                        (LONG_PTR)parent_hwnd) == 0 &&
      GetLastError() != 0) {
    proton_engine_set_message(error, error_len, "failed to set window owner");
    window->parent_hwnd = NULL;
    window->modal_parent = 0;
    return PROTON_ERR_PLATFORM;
  }
  window->parent_hwnd = parent_hwnd;
  window->modal_parent = modal != 0 && parent_hwnd != NULL;
  if (window->modal_parent) EnableWindow(parent_hwnd, FALSE);
  return PROTON_OK;
}

int32_t proton_engine_window_set_size(proton_engine_window_t *window,
                                      int32_t width,
                                      int32_t height,
                                      char *error,
                                      size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (width <= 0 || height <= 0) {
    proton_engine_set_message(error, error_len,
                              "width and height must be positive");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  int previous_width = window->width;
  int previous_height = window->height;
  window->width = width;
  window->height = height;
  if (window->headless) {
    proton_engine_resize_browser(window, width, height);
  } else {
    UINT dpi = proton_win_window_dpi(window->hwnd);
    if (!SetWindowPos(window->hwnd, NULL, 0, 0,
                       proton_win_pixels(width, dpi),
                       proton_win_pixels(height, dpi),
                       SWP_NOMOVE | SWP_NOZORDER)) {
      window->width = previous_width;
      window->height = previous_height;
      proton_engine_set_message(error, error_len, "failed to resize window");
      return PROTON_ERR_PLATFORM;
    }
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_content_size(
    proton_engine_window_t *window, int32_t width, int32_t height,
    char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
    proton_engine_resize_browser(window, width, height);
    return PROTON_OK;
  }
  UINT dpi = proton_win_window_dpi(window->hwnd);
  RECT frame, client;
  /* Measure the current non-client area, including a menu and the custom
   * overlay frame. AdjustWindowRectEx would add a caption the overlay removes. */
  if (!GetWindowRect(window->hwnd, &frame) ||
      !GetClientRect(window->hwnd, &client)) {
    proton_engine_set_message(error, error_len, "failed to read window frame");
    return PROTON_ERR_PLATFORM;
  }
  int64_t desired_width = (int64_t)proton_win_pixels(width, dpi) +
                          (frame.right - frame.left) - (client.right - client.left);
  int64_t desired_height = (int64_t)proton_win_pixels(height, dpi) +
                           (frame.bottom - frame.top) - (client.bottom - client.top);
  if (desired_width > INT_MAX || desired_height > INT_MAX) {
    proton_engine_set_message(error, error_len, "content size exceeds window limits");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  int frame_width = (int)desired_width;
  int frame_height = (int)desired_height;
  int previous_width = window->width;
  int previous_height = window->height;
  window->width = proton_win_logical(frame_width, dpi);
  window->height = proton_win_logical(frame_height, dpi);
  if (!SetWindowPos(window->hwnd, NULL, 0, 0, frame_width, frame_height,
                     SWP_NOMOVE | SWP_NOZORDER)) {
    window->width = previous_width;
    window->height = previous_height;
    proton_engine_set_message(error, error_len, "failed to resize content area");
    return PROTON_ERR_PLATFORM;
  }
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
  RECT rect;
  if (!GetClientRect(window->hwnd, &rect)) {
    proton_engine_set_message(error, error_len, "failed to read client area");
    return PROTON_ERR_PLATFORM;
  }
  UINT dpi = proton_win_window_dpi(window->hwnd);
  *out_width = proton_win_logical(rect.right - rect.left, dpi);
  *out_height = proton_win_logical(rect.bottom - rect.top, dpi);
  return PROTON_OK;
}

#define PROTON_TASKBAR_OVERLAY_SIZE 16

// Creates the taskbar list used by every taskbar status call. The object is
// created per call, the same pattern the taskbar visibility call uses, so no
// window-owned COM state has to survive teardown.
static ITaskbarList3 *proton_engine_window_taskbar3(char *error,
                                                    size_t error_len) {
  ITaskbarList3 *taskbar = NULL;
  HRESULT result = CoCreateInstance(&CLSID_TaskbarList, NULL,
                                    CLSCTX_INPROC_SERVER, &IID_ITaskbarList3,
                                    (void **)&taskbar);
  if (FAILED(result) || taskbar == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to create taskbar list");
    return NULL;
  }
  result = taskbar->lpVtbl->HrInit(taskbar);
  if (FAILED(result)) {
    taskbar->lpVtbl->Release(taskbar);
    proton_engine_set_message(error, error_len,
                              "failed to initialize taskbar list");
    return NULL;
  }
  return taskbar;
}

// proton_engine_utf8_to_wide substitutes a default window title for empty
// input, so taskbar text converts here instead: an empty tooltip stays empty.
static int proton_engine_taskbar_text(const char *value, wchar_t *buffer,
                                      int buffer_len) {
  if (buffer == NULL || buffer_len <= 0) {
    return 0;
  }
  if (value == NULL) {
    value = "";
  }
  int written = MultiByteToWideChar(CP_UTF8, 0, value, -1, buffer, buffer_len);
  if (written <= 0) {
    buffer[0] = L'\0';
    return 0;
  }
  return written;
}

// Mirrors Electron's TaskbarHost::SetProgressBar: the progress value keeps its
// documented meaning unless the caller asks for an explicit state, and the
// error and paused states keep showing the value.
static TBPFLAG proton_engine_taskbar_progress_flag(double progress,
                                                   int32_t mode) {
  if (progress > 1.0 || mode == PROTON_PROGRESS_MODE_INDETERMINATE) {
    return TBPF_INDETERMINATE;
  }
  if (progress < 0.0 || mode == PROTON_PROGRESS_MODE_NONE) {
    return TBPF_NOPROGRESS;
  }
  switch (mode) {
  case PROTON_PROGRESS_MODE_ERROR:
    return TBPF_ERROR;
  case PROTON_PROGRESS_MODE_PAUSED:
    return TBPF_PAUSED;
  default:
    return TBPF_NORMAL;
  }
}

// Creates a taskbar icon from premultiplied BGRA pixels, the layout both
// CreateIconIndirect and CreateDIBSection expect.
static HICON proton_engine_taskbar_icon_from_bgra(const uint8_t *source,
                                                  int32_t width,
                                                  int32_t height, char *error,
                                                  size_t error_len) {
  if (source == NULL || width <= 0 || height <= 0) {
    proton_engine_set_message(error, error_len,
                              "icon pixels are required");
    return NULL;
  }
  BITMAPV5HEADER header = {0};
  header.bV5Size = sizeof(header);
  header.bV5Width = width;
  header.bV5Height = -height;
  header.bV5Planes = 1;
  header.bV5BitCount = 32;
  header.bV5Compression = BI_BITFIELDS;
  header.bV5RedMask = 0x00ff0000;
  header.bV5GreenMask = 0x0000ff00;
  header.bV5BlueMask = 0x000000ff;
  header.bV5AlphaMask = 0xff000000;
  void *bits = NULL;
  HDC screen = GetDC(NULL);
  if (screen == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to acquire a screen device context");
    return NULL;
  }
  HBITMAP color = CreateDIBSection(screen, (BITMAPINFO *)&header,
                                   DIB_RGB_COLORS, &bits, NULL, 0);
  ReleaseDC(NULL, screen);
  if (color == NULL || bits == NULL) {
    if (color != NULL) {
      DeleteObject(color);
    }
    proton_engine_set_message(error, error_len,
                              "failed to allocate overlay icon pixels");
    return NULL;
  }
  memcpy(bits, source, (size_t)width * (size_t)height * 4);
  uint8_t mask_bits[64] = {0};
  HBITMAP mask = CreateBitmap(width, height, 1, 1, mask_bits);
  ICONINFO icon_info = {0};
  icon_info.fIcon = TRUE;
  icon_info.hbmColor = color;
  icon_info.hbmMask = mask;
  HICON icon = CreateIconIndirect(&icon_info);
  DeleteObject(color);
  if (mask != NULL) {
    DeleteObject(mask);
  }
  if (icon == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to create the overlay icon");
    return NULL;
  }
  return icon;
}

// Builds the 16x16 taskbar overlay icon from premultiplied RGBA pixels.
// Electron resizes the image to the overlay width, centers it, and clips the
// canvas to a circle because Windows scales small taskbar icons badly; the
// same rule is applied here so overlay icons stay legible.
static HICON proton_engine_taskbar_overlay_icon_from_rgba(
    const uint8_t *source, int32_t width, int32_t height, char *error,
    size_t error_len) {
  const int size = PROTON_TASKBAR_OVERLAY_SIZE;
  int scaled_height = (int)ceil((double)size * (double)height / (double)width);
  if (scaled_height < 1) {
    scaled_height = 1;
  }
  if (scaled_height > size) {
    scaled_height = size;
  }
  uint8_t canvas[PROTON_TASKBAR_OVERLAY_SIZE * PROTON_TASKBAR_OVERLAY_SIZE *
                 4] = {0};
  const int y_offset = (size - scaled_height) / 2;
  const double center = (double)size / 2.0;
  for (int y = 0; y < scaled_height; y++) {
    const int source_y0 = (int)((int64_t)y * height / scaled_height);
    int source_y1 = (int)((int64_t)(y + 1) * height / scaled_height);
    if (source_y1 <= source_y0) {
      source_y1 = source_y0 + 1;
    }
    for (int x = 0; x < size; x++) {
      const int source_x0 = (int)((int64_t)x * width / size);
      int source_x1 = (int)((int64_t)(x + 1) * width / size);
      if (source_x1 <= source_x0) {
        source_x1 = source_x0 + 1;
      }
      uint32_t red = 0;
      uint32_t green = 0;
      uint32_t blue = 0;
      uint32_t alpha = 0;
      int samples = 0;
      for (int source_y = source_y0;
           source_y < source_y1 && source_y < height; source_y++) {
        for (int source_x = source_x0;
             source_x < source_x1 && source_x < width; source_x++) {
          const uint8_t *pixel =
              source + ((size_t)source_y * (size_t)width + (size_t)source_x) * 4;
          red += pixel[0];
          green += pixel[1];
          blue += pixel[2];
          alpha += pixel[3];
          samples++;
        }
      }
      if (samples == 0) {
        continue;
      }
      // The target pixel is far smaller than most source images, so the box
      // average above avoids dropping detail the way nearest sampling would.
      const double pixel_x = (double)x + 0.5;
      const double pixel_y = (double)(y + y_offset) + 0.5;
      const double dx = pixel_x - center;
      const double dy = pixel_y - center;
      double coverage = center + 0.5 - sqrt(dx * dx + dy * dy);
      if (coverage <= 0.0) {
        continue;
      }
      if (coverage > 1.0) {
        coverage = 1.0;
      }
      uint8_t *target =
          canvas + (((size_t)(y + y_offset) * size + (size_t)x) * 4);
      target[0] = (uint8_t)((double)blue / samples * coverage + 0.5);
      target[1] = (uint8_t)((double)green / samples * coverage + 0.5);
      target[2] = (uint8_t)((double)red / samples * coverage + 0.5);
      target[3] = (uint8_t)((double)alpha / samples * coverage + 0.5);
    }
  }
  return proton_engine_taskbar_icon_from_bgra(canvas, size, size, error,
                                              error_len);
}

static HICON proton_engine_taskbar_overlay_icon(proton_engine_image_t *image,
                                               char *error,
                                               size_t error_len) {
  int32_t required_len = 0;
  int32_t width = 0;
  int32_t height = 0;
  char bitmap_error[256] = {0};
  int32_t status = proton_engine_image_to_bitmap(
      image, 1.0f, NULL, 0, &required_len, &width, &height, bitmap_error,
      sizeof(bitmap_error));
  if (status != PROTON_ERR_BUFFER_TOO_SMALL || required_len <= 0 ||
      width <= 0 || height <= 0 ||
      (int64_t)required_len < (int64_t)width * (int64_t)height * 4) {
    proton_engine_set_message(error, error_len,
                              "overlay image has no usable bitmap");
    return NULL;
  }
  uint8_t *source = (uint8_t *)malloc((size_t)required_len);
  if (source == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to allocate overlay image pixels");
    return NULL;
  }
  status = proton_engine_image_to_bitmap(image, 1.0f, source, required_len,
                                         NULL, NULL, NULL, bitmap_error,
                                         sizeof(bitmap_error));
  if (status != PROTON_OK) {
    free(source);
    proton_engine_set_message(error, error_len,
                              "failed to read overlay image pixels");
    return NULL;
  }
  HICON icon = proton_engine_taskbar_overlay_icon_from_rgba(
      source, width, height, error, error_len);
  free(source);
  return icon;
}

int32_t proton_engine_window_set_progress_bar(
    proton_engine_window_t *window, double progress, int32_t mode, char *error,
    size_t error_len) {
  if (window == NULL) {
    proton_engine_set_message(error, error_len, "window is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (isnan(progress)) {
    proton_engine_set_message(error, error_len, "progress must not be NaN");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (mode < PROTON_PROGRESS_MODE_AUTOMATIC ||
      mode > PROTON_PROGRESS_MODE_NONE) {
    proton_engine_set_message(error, error_len, "progress mode is invalid");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window progress is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  ITaskbarList3 *taskbar = proton_engine_window_taskbar3(error, error_len);
  if (taskbar == NULL) {
    return PROTON_ERR_PLATFORM;
  }
  const TBPFLAG flag = proton_engine_taskbar_progress_flag(progress, mode);
  HRESULT result =
      taskbar->lpVtbl->SetProgressState(taskbar, window->hwnd, flag);
  if (SUCCEEDED(result) && flag != TBPF_INDETERMINATE &&
      flag != TBPF_NOPROGRESS) {
    // SetProgressValue overrides an indeterminate state, so the value is only
    // written for the states that display one.
    int value = (int)(progress * 100.0);
    if (value < 0) {
      value = 0;
    }
    result =
        taskbar->lpVtbl->SetProgressValue(taskbar, window->hwnd, (ULONGLONG)value,
                                          100);
  }
  taskbar->lpVtbl->Release(taskbar);
  if (FAILED(result)) {
    proton_engine_set_message(error, error_len,
                              "failed to update taskbar progress");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_overlay_icon(
    proton_engine_window_t *window, proton_engine_image_t *overlay,
    const char *description, char *error, size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window overlay icon is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  wchar_t wide_description[PROTON_ENGINE_MAX_LABEL_BYTES];
  proton_engine_taskbar_text(
      description, wide_description,
      (int)(sizeof(wide_description) / sizeof(wide_description[0])));
  HICON icon = NULL;
  if (overlay != NULL) {
    icon = proton_engine_taskbar_overlay_icon(overlay, error, error_len);
    if (icon == NULL) {
      return PROTON_ERR_PLATFORM;
    }
  }
  ITaskbarList3 *taskbar = proton_engine_window_taskbar3(error, error_len);
  if (taskbar == NULL) {
    if (icon != NULL) {
      DestroyIcon(icon);
    }
    return PROTON_ERR_PLATFORM;
  }
  // The taskbar copies the icon, so it is released as soon as the call
  // returns, the same lifetime rule Electron applies.
  HRESULT result =
      taskbar->lpVtbl->SetOverlayIcon(taskbar, window->hwnd, icon,
                                      wide_description);
  taskbar->lpVtbl->Release(taskbar);
  if (icon != NULL) {
    DestroyIcon(icon);
  }
  if (FAILED(result)) {
    proton_engine_set_message(error, error_len,
                              "failed to update the taskbar overlay icon");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

int32_t proton_engine_window_set_thumbnail_tooltip(
    proton_engine_window_t *window, const char *tooltip, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "window thumbnail tooltip is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  wchar_t wide_tooltip[PROTON_ENGINE_MAX_LABEL_BYTES];
  proton_engine_taskbar_text(
      tooltip, wide_tooltip,
      (int)(sizeof(wide_tooltip) / sizeof(wide_tooltip[0])));
  ITaskbarList3 *taskbar = proton_engine_window_taskbar3(error, error_len);
  if (taskbar == NULL) {
    return PROTON_ERR_PLATFORM;
  }
  HRESULT result =
      taskbar->lpVtbl->SetThumbnailTooltip(taskbar, window->hwnd,
                                           wide_tooltip);
  taskbar->lpVtbl->Release(taskbar);
  if (FAILED(result)) {
    proton_engine_set_message(error, error_len,
                              "failed to update the taskbar thumbnail tooltip");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

static HICON proton_engine_taskbar_button_icon(proton_engine_image_t *image,
                                              char *error, size_t error_len) {
  int32_t required_len = 0;
  int32_t width = 0;
  int32_t height = 0;
  char bitmap_error[256] = {0};
  int32_t status = proton_engine_image_to_bitmap(
      image, 1.0f, NULL, 0, &required_len, &width, &height, bitmap_error,
      sizeof(bitmap_error));
  if (status != PROTON_ERR_BUFFER_TOO_SMALL || required_len <= 0 ||
      width <= 0 || height <= 0 ||
      (int64_t)required_len < (int64_t)width * (int64_t)height * 4) {
    proton_engine_set_message(error, error_len,
                              "button image has no usable bitmap");
    return NULL;
  }
  uint8_t *rgba = (uint8_t *)malloc((size_t)required_len);
  if (rgba == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to allocate button image pixels");
    return NULL;
  }
  status = proton_engine_image_to_bitmap(image, 1.0f, rgba, required_len, NULL,
                                         NULL, NULL, bitmap_error,
                                         sizeof(bitmap_error));
  if (status != PROTON_OK) {
    free(rgba);
    proton_engine_set_message(error, error_len,
                              "failed to read button image pixels");
    return NULL;
  }
  // The thumbnail toolbar shows the bitmap at its natural size, the same way
  // Electron hands `CreateHICONFromSkBitmap` the unscaled representation.
  for (int32_t index = 0; index < width * height; index++) {
    uint8_t red = rgba[index * 4];
    rgba[index * 4] = rgba[index * 4 + 2];
    rgba[index * 4 + 2] = red;
  }
  HICON icon = proton_engine_taskbar_icon_from_bgra(rgba, width, height,
                                                    error, error_len);
  free(rgba);
  return icon;
}

static THUMBBUTTONFLAGS proton_engine_taskbar_button_flags(int32_t flags) {
  THUMBBUTTONFLAGS result = THBF_ENABLED;
  if ((flags & PROTON_THUMBAR_FLAG_DISABLED) != 0) {
    result |= THBF_DISABLED;
  }
  if ((flags & PROTON_THUMBAR_FLAG_DISMISS_ON_CLICK) != 0) {
    result |= THBF_DISMISSONCLICK;
  }
  if ((flags & PROTON_THUMBAR_FLAG_NO_BACKGROUND) != 0) {
    result |= THBF_NOBACKGROUND;
  }
  if ((flags & PROTON_THUMBAR_FLAG_HIDDEN) != 0) {
    result |= THBF_HIDDEN;
  }
  if ((flags & PROTON_THUMBAR_FLAG_NON_INTERACTIVE) != 0) {
    result |= THBF_NONINTERACTIVE;
  }
  return result;
}

int32_t proton_engine_window_set_thumbar_buttons(
    proton_engine_window_t *window,
    const proton_engine_thumbar_button_t *buttons, int32_t button_count,
    int32_t *out_applied, char *error, size_t error_len) {
  if (out_applied == NULL) {
    proton_engine_set_message(error, error_len, "out_applied is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  *out_applied = 0;
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (button_count < 0 || button_count > PROTON_THUMBAR_MAX_BUTTONS) {
    proton_engine_set_message(error, error_len,
                              "thumbar button limit is 7");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) {
    proton_engine_set_message(
        error, error_len,
        "taskbar buttons are not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  // The identifiers are copied before the taskbar is touched so a failure
  // cannot leave the window reporting stale button identities.
  char *ids[PROTON_THUMBAR_MAX_BUTTONS] = {0};
  for (int32_t index = 0; index < button_count; index++) {
    if (buttons[index].id == NULL || buttons[index].id[0] == '\0') {
      proton_engine_set_message(error, error_len,
                                "thumbar button id is required");
      for (int32_t free_index = 0; free_index < index; free_index++) {
        free(ids[free_index]);
      }
      return PROTON_ERR_INVALID_ARGUMENT;
    }
    ids[index] = proton_engine_strdup(buttons[index].id);
    if (ids[index] == NULL) {
      for (int32_t free_index = 0; free_index < index; free_index++) {
        free(ids[free_index]);
      }
      proton_engine_set_message(error, error_len,
                                "failed to copy the button id");
      return PROTON_ERR_PLATFORM;
    }
  }
  HICON icons[PROTON_THUMBAR_MAX_BUTTONS] = {0};
  for (int32_t index = 0; index < button_count; index++) {
    if (buttons[index].icon == NULL) {
      continue;
    }
    icons[index] = proton_engine_taskbar_button_icon(buttons[index].icon,
                                                     error, error_len);
    if (icons[index] == NULL) {
      for (int32_t free_index = 0; free_index < index; free_index++) {
        if (icons[free_index] != NULL) {
          DestroyIcon(icons[free_index]);
        }
      }
      for (int32_t free_index = 0; free_index < button_count; free_index++) {
        free(ids[free_index]);
      }
      return PROTON_ERR_PLATFORM;
    }
  }
  ITaskbarList3 *taskbar = proton_engine_window_taskbar3(error, error_len);
  if (taskbar == NULL) {
    for (int32_t index = 0; index < button_count; index++) {
      if (icons[index] != NULL) {
        DestroyIcon(icons[index]);
      }
      free(ids[index]);
    }
    return PROTON_ERR_PLATFORM;
  }
  // The number of buttons cannot change once the toolbar exists, so every slot
  // is claimed on the first call and unused slots stay hidden. That is the same
  // rule Electron applies so a later call can grow the button list.
  THUMBBUTTON entries[PROTON_THUMBAR_MAX_BUTTONS];
  memset(entries, 0, sizeof(entries));
  for (int32_t index = 0; index < PROTON_THUMBAR_MAX_BUTTONS; index++) {
    THUMBBUTTON *entry = &entries[index];
    entry->iId = PROTON_THUMBAR_BUTTON_ID_BASE + (UINT)index;
    entry->dwMask = THB_FLAGS;
    if (index >= button_count) {
      entry->dwFlags = THBF_HIDDEN;
      continue;
    }
    entry->dwFlags = proton_engine_taskbar_button_flags(buttons[index].flags);
    if (icons[index] != NULL) {
      entry->dwMask |= THB_ICON;
      entry->hIcon = icons[index];
    }
    if (buttons[index].tooltip != NULL && buttons[index].tooltip[0] != '\0') {
      wchar_t wide_tooltip[260] = {0};
      if (proton_engine_taskbar_text(
              buttons[index].tooltip, wide_tooltip,
              (int)(sizeof(wide_tooltip) / sizeof(wide_tooltip[0]))) > 0) {
        entry->dwMask |= THB_TOOLTIP;
        memcpy(entry->szTip, wide_tooltip, sizeof(entry->szTip));
      }
    }
  }
  HRESULT result =
      window->thumbar_buttons_added
          ? taskbar->lpVtbl->ThumbBarUpdateButtons(
                taskbar, window->hwnd, PROTON_THUMBAR_MAX_BUTTONS, entries)
          : taskbar->lpVtbl->ThumbBarAddButtons(
                taskbar, window->hwnd, PROTON_THUMBAR_MAX_BUTTONS, entries);
  taskbar->lpVtbl->Release(taskbar);
  for (int32_t index = 0; index < button_count; index++) {
    if (icons[index] != NULL) {
      DestroyIcon(icons[index]);
    }
  }
  if (FAILED(result)) {
    for (int32_t index = 0; index < button_count; index++) {
      free(ids[index]);
    }
    proton_engine_set_message(error, error_len,
                              "failed to update the taskbar buttons");
    return PROTON_ERR_PLATFORM;
  }
  window->thumbar_buttons_added = 1;
  for (int32_t index = 0; index < PROTON_THUMBAR_MAX_BUTTONS; index++) {
    free(window->thumbar_ids[index]);
    window->thumbar_ids[index] = ids[index];
  }
  *out_applied = 1;
  return PROTON_OK;
}

int32_t proton_engine_window_flash_frame(
    proton_engine_window_t *window, int32_t flash, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  FLASHWINFO info = {
      .cbSize = sizeof(info),
      .hwnd = window->hwnd,
      .dwFlags = flash ? (FLASHW_ALL | FLASHW_TIMERNOFG) : FLASHW_STOP,
      .uCount = 0,
      .dwTimeout = 0,
  };
  (void)FlashWindowEx(&info);
  return PROTON_OK;
}

int32_t proton_engine_window_apply(
    proton_engine_window_t *window,
    const proton_engine_window_action_t *action,
    char *error,
    size_t error_len) {
  if (window == NULL || action == NULL ||
      (!window->headless && window->hwnd == NULL)) {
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
    proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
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
    ShowWindow(window->hwnd, SW_MINIMIZE);
    break;
  case PROTON_ENGINE_WINDOW_MAXIMIZE:
    ShowWindow(window->hwnd, SW_MAXIMIZE);
    break;
  case PROTON_ENGINE_WINDOW_RESTORE:
    if (window->fullscreen) {
      SetWindowLongW(window->hwnd, GWL_STYLE,
                     (LONG)window->windowed_style);
      SetWindowPlacement(window->hwnd, &window->windowed_placement);
      SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                       SWP_NOACTIVATE | SWP_FRAMECHANGED);
      window->fullscreen = 0;
    }
    ShowWindow(window->hwnd, SW_RESTORE);
    break;
  case PROTON_ENGINE_WINDOW_SET_FULLSCREEN:
  case PROTON_ENGINE_WINDOW_SET_KIOSK: {
    if (action->kind == PROTON_ENGINE_WINDOW_SET_FULLSCREEN &&
        !window->fullscreenable && action->value != 0)
      break;
    const int was_fullscreen = window->fullscreen;
    const int custom_titlebar = window->custom_titlebar.height > 0;
    if (action->value != 0 && !was_fullscreen) {
      window->windowed_style = (DWORD)GetWindowLongW(window->hwnd, GWL_STYLE);
      window->windowed_placement.length = sizeof(WINDOWPLACEMENT);
      GetWindowPlacement(window->hwnd, &window->windowed_placement);
      HMONITOR monitor =
          MonitorFromWindow(window->hwnd, MONITOR_DEFAULTTONEAREST);
      MONITORINFO info = {.cbSize = sizeof(MONITORINFO)};
      if (monitor == NULL || !GetMonitorInfoW(monitor, &info)) {
        proton_engine_set_message(error, error_len,
                                  "failed to read monitor geometry");
        return PROTON_ERR_PLATFORM;
      }
      if (custom_titlebar) {
        window->fullscreen = 1;
      }
      SetWindowLongW(window->hwnd, GWL_STYLE,
                     (LONG)(window->windowed_style & ~WS_OVERLAPPEDWINDOW));
      SetWindowPos(window->hwnd, HWND_TOP, info.rcMonitor.left,
                   info.rcMonitor.top,
                   info.rcMonitor.right - info.rcMonitor.left,
                   info.rcMonitor.bottom - info.rcMonitor.top,
                   SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
      window->fullscreen = 1;
    } else if (action->value == 0 && was_fullscreen) {
      if (custom_titlebar) {
        window->fullscreen = 0;
      }
      SetWindowLongW(window->hwnd, GWL_STYLE, (LONG)window->windowed_style);
      SetWindowPlacement(window->hwnd, &window->windowed_placement);
      SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                       SWP_FRAMECHANGED);
      window->fullscreen = 0;
    }
    if (custom_titlebar && was_fullscreen != window->fullscreen) {
      proton_engine_custom_titlebar_relayout(window);
    }
    break;
  }
  case PROTON_ENGINE_WINDOW_SET_POSITION:
    SetWindowPos(window->hwnd, NULL, action->x, action->y, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    break;
  case PROTON_ENGINE_WINDOW_SET_ALWAYS_ON_TOP:
    SetWindowPos(window->hwnd,
                 action->value != 0 ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    window->always_on_top = action->value != 0;
    break;
  case PROTON_ENGINE_WINDOW_SET_RESIZABLE: {
    if (action->value == 0 && window->resizable) {
      RECT frame;
      if (window->fullscreen) {
        frame = window->windowed_placement.rcNormalPosition;
      } else if (!GetWindowRect(window->hwnd, &frame)) {
        proton_engine_set_message(error, error_len,
                                  "failed to read current window frame");
        return PROTON_ERR_PLATFORM;
      }
      UINT dpi = proton_win_window_dpi(window->hwnd);
      window->width = proton_win_logical(frame.right - frame.left, dpi);
      window->height = proton_win_logical(frame.bottom - frame.top, dpi);
    }
    DWORD style = window->fullscreen
                      ? window->windowed_style
                      : (DWORD)GetWindowLongW(window->hwnd, GWL_STYLE);
    if (action->value != 0) {
      style |= WS_THICKFRAME;
      if (window->maximizable) {
        style |= WS_MAXIMIZEBOX;
      }
    } else {
      style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    }
    if (window->fullscreen) {
      // Fullscreen uses a temporary borderless style. Update the saved
      // windowed style so the requested state is applied when it is restored.
      window->windowed_style = style;
    } else {
      SetLastError(0);
      if (SetWindowLongW(window->hwnd, GWL_STYLE, (LONG)style) == 0 &&
          GetLastError() != 0) {
        proton_engine_set_message(error, error_len,
                                  "failed to update window style");
        return PROTON_ERR_PLATFORM;
      }
      SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
                   SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                       SWP_FRAMECHANGED);
    }
    window->resizable = action->value != 0;
    break;
  }
  default:
    proton_engine_set_message(error, error_len, "unknown window action");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
  return PROTON_OK;
}

int32_t proton_engine_window_set_fullscreenable(
    proton_engine_window_t *window, int32_t fullscreenable, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  LONG_PTR style = GetWindowLongPtrW(window->hwnd, GWL_EXSTYLE);
  if (ignore) style |= WS_EX_TRANSPARENT;
  else style &= ~WS_EX_TRANSPARENT;
  if (SetWindowLongPtrW(window->hwnd, GWL_EXSTYLE, style) == 0 &&
      GetLastError() != 0) {
    proton_engine_set_message(error, error_len,
                              "failed to update mouse event handling");
    return PROTON_ERR_PLATFORM;
  }
  window->ignore_mouse_events = ignore;
  window->ignore_mouse_forward = ignore ? forward : 0;
  SetWindowPos(window->hwnd, NULL, 0, 0, 0, 0,
               SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                   SWP_FRAMECHANGED);
  return PROTON_OK;
}

int32_t proton_engine_window_set_background_color(
    proton_engine_window_t *window, uint32_t color, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (window->headless) {
    proton_engine_set_message(error, error_len,
                              "window background is not supported in headless mode");
    return PROTON_ERR_UNSUPPORTED;
  }
  const COLORREF native_color = RGB((color >> 16) & 0xff,
                                    (color >> 8) & 0xff, color & 0xff);
  HBRUSH brush = CreateSolidBrush(native_color);
  if (brush == NULL) {
    proton_engine_set_message(error, error_len,
                              "failed to create window background brush");
    return PROTON_ERR_PLATFORM;
  }
  SetLastError(ERROR_SUCCESS);
  if (SetClassLongPtrW(window->hwnd, GCLP_HBRBACKGROUND, (LONG_PTR)brush) == 0 &&
      GetLastError() != ERROR_SUCCESS) {
    DeleteObject(brush);
    window->background_brush = NULL;
    proton_engine_set_message(error, error_len,
                              "failed to update window background brush");
    return PROTON_ERR_PLATFORM;
  }
  if (window->background_brush != NULL) DeleteObject(window->background_brush);
  window->background_brush = brush;
  InvalidateRect(window->hwnd, NULL, TRUE);
  return PROTON_OK;
}

int32_t proton_engine_window_set_theme(
    proton_engine_window_t *window,
    proton_window_theme_preference_t theme_preference, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  if (window->theme_preference == theme_preference) {
    return PROTON_OK;
  }
  window->theme_preference = theme_preference;
  proton_engine_window_refresh_non_client_theme(window, 1);
  proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
  return PROTON_OK;
}

int32_t proton_engine_window_set_visible_on_all_workspaces(
    proton_engine_window_t *window, int32_t visible, char *error,
    size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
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
  // Windows has no desktop-wide window visibility equivalent. Electron also
  // treats this operation as a successful no-op on this platform.
  return PROTON_OK;
}

int32_t proton_engine_window_set_enabled(proton_engine_window_t *window,
                                         int32_t enabled, char *error,
                                         size_t error_len) {
  if (window == NULL || (!window->headless && window->hwnd == NULL)) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (enabled != 0 && enabled != 1) {
    proton_engine_set_message(error, error_len, "enabled must be 0 or 1");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (window->headless) return PROTON_OK;
  EnableWindow(window->hwnd, enabled != 0);
  window->enabled = enabled;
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
  if (window->headless) {
    out_state->width = window->width;
    out_state->height = window->height;
    out_state->visible = !window->headless_hidden;
    return PROTON_OK;
  }
  if (window->hwnd == NULL) {
    proton_engine_set_message(error, error_len, "window is not initialized");
    return PROTON_ERR_INVALID_HANDLE;
  }
  RECT frame = {0};
  GetWindowRect(window->hwnd, &frame);
  HMONITOR monitor =
      MonitorFromWindow(window->hwnd, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info = {.cbSize = sizeof(MONITORINFO)};
  if (monitor != NULL) {
    GetMonitorInfoW(monitor, &info);
  }
  out_state->x = frame.left;
  out_state->y = frame.top;
  UINT dpi = proton_win_window_dpi(window->hwnd);
  out_state->width = proton_win_logical(frame.right - frame.left, dpi);
  out_state->height = proton_win_logical(frame.bottom - frame.top, dpi);
  out_state->monitor_x = info.rcMonitor.left;
  out_state->monitor_y = info.rcMonitor.top;
  out_state->monitor_width = info.rcMonitor.right - info.rcMonitor.left;
  out_state->monitor_height = info.rcMonitor.bottom - info.rcMonitor.top;
  out_state->work_x = info.rcWork.left;
  out_state->work_y = info.rcWork.top;
  out_state->work_width = info.rcWork.right - info.rcWork.left;
  out_state->work_height = info.rcWork.bottom - info.rcWork.top;
  out_state->scale_factor_percent =
      dpi > 0 ? (int32_t)((dpi * 100 + 48) / 96) : 100;
  out_state->visible = IsWindowVisible(window->hwnd) ? 1 : 0;
  out_state->focused = GetForegroundWindow() == window->hwnd ? 1 : 0;
  out_state->minimized = IsIconic(window->hwnd) ? 1 : 0;
  out_state->maximized = IsZoomed(window->hwnd) ? 1 : 0;
  out_state->fullscreen = window->fullscreen;
  out_state->always_on_top = window->always_on_top;
  out_state->theme = window->current_theme;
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
    if (window->hwnd != NULL) {
      PostMessageW(window->hwnd, WM_CLOSE, 0, 0);
    }
  } else if (!allow) {
    window->close_authorized = 0;
  }
  proton_engine_signal_wait_source(window->runtime, PROTON_WAIT_PLATFORM);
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
      proton_engine_window_browser(window), url,
      error, error_len);
}

/* Installs `html` as the document served for `document_url` and, when an
   asset root is supplied, binds that root to the runtime's application
   origin. The document is not handed to CEF inline: the scheme factory reads
   it back out of the window when the navigation asks for it, which is what
   lets relative URLs resolve against the same origin. */
int32_t proton_engine_window_eval(proton_engine_window_t *window,
                                  const char *script,
                                  char *error,
                                  size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_eval(
      proton_engine_window_browser(window), script, "proton://eval/",
      error, error_len);
}

int32_t proton_engine_contents_perform_browser_operation(
    void *target, int32_t is_view, int32_t operation,
    char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  cef_browser_t *browser = is_view ? proton_engine_view_browser(view)
      : proton_engine_window_browser(window);
  proton_browser_session_t *session = is_view
      ? (view == NULL ? NULL : view->browser_session)
      : (window == NULL ? NULL : window->browser_session);
  if (browser == NULL || session == NULL || (is_view && view->closed)) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_perform_browser_operation(
      session, browser, operation, error, error_len);
}

int32_t proton_engine_contents_cancel_download(
    void *target, int32_t is_view, int32_t download_id,
    char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  cef_browser_t *browser = is_view ? proton_engine_view_browser(view)
      : proton_engine_window_browser(window);
  proton_browser_session_t *session = is_view
      ? (view == NULL ? NULL : view->browser_session)
      : (window == NULL ? NULL : window->browser_session);
  if (browser == NULL || session == NULL || (is_view && view->closed)) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_cancel_download(session, download_id, error, error_len);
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
  const HWND browser_hwnd = host->get_window_handle(host);
  host->base.release((cef_base_ref_counted_t *)host);
  if (browser_hwnd == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser window is not available");
    return PROTON_ERR_ENGINE;
  }
  *out_focused = proton_engine_browser_hwnd_is_focused(browser_hwnd);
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

int32_t proton_engine_contents_download_url(
    void *target, int32_t is_view, const char *url, char *error,
    size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  cef_browser_t *browser = is_view ? proton_engine_view_browser(view) : proton_engine_window_browser(window);

  if (target == NULL || browser == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_download_url(browser, url, error, error_len);
}

int32_t proton_engine_contents_print(
    void *target, int32_t is_view, char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  cef_browser_t *browser = is_view ? proton_engine_view_browser(view) : proton_engine_window_browser(window);

  if (target == NULL || browser == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_print(browser, error, error_len);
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
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  cef_browser_t *browser = is_view ? proton_engine_view_browser(view) : proton_engine_window_browser(window);
  proton_browser_session_t *session = is_view ? (view != NULL ? view->browser_session : NULL) : (window != NULL ? window->browser_session : NULL);

  if (target == NULL || browser == NULL) {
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

int32_t proton_engine_window_find_in_page(
    proton_engine_window_t *window, const char *text, int32_t forward,
    int32_t match_case, int32_t find_next, int32_t *out_request_id,
    char *error, size_t error_len) {
  if (window == NULL || window->browser_session == NULL ||
      proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_find_in_page(
      window->browser_session, proton_engine_window_browser(window), text, forward, match_case,
      find_next, out_request_id, error, error_len);
}

int32_t proton_engine_window_stop_find_in_page(
    proton_engine_window_t *window, int32_t clear_selection, char *error,
    size_t error_len) {
  if (window == NULL || proton_engine_window_browser(window) == NULL) {
    proton_engine_set_message(error, error_len, "browser is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_stop_find_in_page(
      proton_engine_window_browser(window), clear_selection, error, error_len);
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

int32_t proton_engine_contents_get_browser_url(
    void *target, int32_t is_view, char *buffer, int32_t buffer_len,
    int32_t *out_required_len, char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  proton_browser_session_t *session = is_view ? (view != NULL ? view->browser_session : NULL) : (window != NULL ? window->browser_session : NULL);

  if (target == NULL || session == NULL) {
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

int32_t proton_engine_contents_get_browser_title(
    void *target, int32_t is_view, char *buffer, int32_t buffer_len,
    int32_t *out_required_len, char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  proton_browser_session_t *session = is_view ? (view != NULL ? view->browser_session : NULL) : (window != NULL ? window->browser_session : NULL);

  if (target == NULL || session == NULL) {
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

int32_t proton_engine_contents_get_browser_loading(
    void *target, int32_t is_view, int32_t *out_is_loading, char *error,
    size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  proton_browser_session_t *session = is_view ? (view != NULL ? view->browser_session : NULL) : (window != NULL ? window->browser_session : NULL);

  if (target == NULL || session == NULL ||
      out_is_loading == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser session and loading output are required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  *out_is_loading = proton_browser_session_is_loading(session);
  return PROTON_OK;
}

int32_t proton_engine_contents_respond_browser_request(
    void *target, int32_t is_view, uint64_t request_id, const char *action,
    const char *path,
    char *error, size_t error_len) {
  proton_engine_window_t *window = is_view ? NULL : target;
  proton_engine_view_t *view = is_view ? target : NULL;
  proton_browser_session_t *session = is_view ? (view != NULL ? view->browser_session : NULL) : (window != NULL ? window->browser_session : NULL);

  if (target == NULL || session == NULL) {
    proton_engine_set_message(error, error_len,
                              "browser session is not initialized");
    return PROTON_ERR_NOT_INITIALIZED;
  }
  return proton_browser_session_respond(session, request_id,
                                        action, path, error, error_len);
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
