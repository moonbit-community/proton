#if defined(_WIN32)

#include <stdlib.h>
#include <string.h>

#include "../../src/engine/cef_win/win_geometry.h"
#include "../../src/engine/cef_win/win_internal.h"

/* Return the failing C line to the MoonBit assertion, preserving fixture
 * cleanup. */
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      result = __LINE__;                                                       \
      goto cleanup;                                                            \
    }                                                                          \
  } while (0)

/* Exercise the production view layout against real child HWNDs. */
int32_t proton_test_view_native_bounds(void) {
  int result = 0;
  HWND parent = NULL;
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CHECK(previous != NULL);
  parent = CreateWindowExW(0, L"STATIC", L"View geometry test",
                           WS_OVERLAPPEDWINDOW, 0, 0, 900, 700, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
  CHECK(parent != NULL);
  HWND child = CreateWindowExW(0, L"STATIC", L"View", WS_CHILD,
                              0, 0, 1, 1, parent, NULL,
                              GetModuleHandleW(NULL), NULL);
  CHECK(child != NULL);
  proton_engine_window_t window = {0};
  proton_engine_view_t view = {0};
  window.hwnd = parent;
  window.views = &view;
  view.window = &window;
  view.hwnd = child;
  UINT dpi = GetDpiForWindow(parent);
  char error[256] = {0};
  for (int pass = 0; pass < 2; pass++) {
    int x = pass == 0 ? 288 : -13;
    CHECK(proton_engine_view_set_bounds(&view, x, 17, 503, 307, error,
                                        sizeof(error)) == PROTON_OK);
    RECT rect;
    CHECK(GetWindowRect(child, &rect));
    MapWindowPoints(NULL, parent, (POINT *)&rect, 2);
    CHECK(rect.left == MulDiv(x, dpi, 96));
    CHECK(rect.top == MulDiv(17, dpi, 96));
    CHECK(rect.right - rect.left == MulDiv(503, dpi, 96));
    CHECK(rect.bottom - rect.top == MulDiv(307, dpi, 96));
    /* Creation and DPI relayout must restore cached logical bounds, rather
     * than preserve an incorrect native rectangle or scale it twice. */
    SetWindowPos(child, NULL, 0, 0, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
    proton_engine_window_layout_views(&window);
    RECT restored;
    CHECK(GetWindowRect(child, &restored));
    MapWindowPoints(NULL, parent, (POINT *)&restored, 2);
    CHECK(EqualRect(&rect, &restored));
    CHECK(view.x == x && view.width == 503);
  }
cleanup:
  if (parent != NULL) DestroyWindow(parent);
  if (previous != NULL) SetThreadDpiAwarenessContext(previous);
  return result;
}

int32_t proton_test_window_dpi_conversion(void) {
  int result = 0;
  const UINT dpis[] = {96, 144, 240};
  const int widths[] = {1120, 1680, 2800};
  const int heights[] = {760, 1140, 1900};
  for (int i = 0; i < 3; ++i) {
    CHECK(proton_win_pixels(1120, dpis[i]) == widths[i]);
    CHECK(proton_win_pixels(760, dpis[i]) == heights[i]);
    CHECK(proton_win_logical(widths[i], dpis[i]) == 1120);
    CHECK(proton_win_logical(heights[i], dpis[i]) == 760);
    CHECK(proton_win_logical(proton_win_pixels(503, dpis[i]), dpis[i]) == 503);
  }
  CHECK(proton_win_pixels(INT_MAX, 240) == INT_MAX);
cleanup:
  return result;
}

/* The tracking sizes the window proc hands to the system live in device
 * pixels, so a fixed window and explicit min/max hints must scale with the
 * window DPI instead of being passed through as logical lengths. */
int32_t proton_test_window_tracking_sizes(void) {
  int result = 0;
  MINMAXINFO fixed = {0};
  MINMAXINFO minimum = {0};
  MINMAXINFO maximum = {0};
  MINMAXINFO unconstrained = {0};

  /* A fixed window pins both tracking sizes to the scaled frame. */
  CHECK(proton_win_tracking_sizes(0, 1120, 760, 0, 0, 0, 0, 240, &fixed));
  CHECK(fixed.ptMinTrackSize.x == 2800 && fixed.ptMinTrackSize.y == 1900);
  CHECK(fixed.ptMaxTrackSize.x == 2800 && fixed.ptMaxTrackSize.y == 1900);

  /* An explicit minimum hint scales at 150%. */
  CHECK(proton_win_tracking_sizes(1, 1000, 700, 800, 600, 0, 0, 144, &minimum));
  CHECK(minimum.ptMinTrackSize.x == 1200 && minimum.ptMinTrackSize.y == 900);
  CHECK(minimum.ptMaxTrackSize.x == 0 && minimum.ptMaxTrackSize.y == 0);

  /* An explicit maximum hint scales at 100%. */
  CHECK(proton_win_tracking_sizes(1, 1000, 700, 0, 0, 1600, 900, 96, &maximum));
  CHECK(maximum.ptMaxTrackSize.x == 1600 && maximum.ptMaxTrackSize.y == 900);
  CHECK(maximum.ptMinTrackSize.x == 0 && maximum.ptMinTrackSize.y == 0);

  /* A resizable window without hints keeps the system defaults. */
  CHECK(
      !proton_win_tracking_sizes(1, 1000, 700, 0, 0, 0, 0, 96, &unconstrained));
  CHECK(unconstrained.ptMinTrackSize.x == 0 &&
        unconstrained.ptMinTrackSize.y == 0);
  CHECK(unconstrained.ptMaxTrackSize.x == 0 &&
        unconstrained.ptMaxTrackSize.y == 0);

cleanup:
  return result;
}

int32_t proton_test_window_initial_placement(void) {
  int result = 0;
  RECT work = {-1920, 40, 0, 1080};
  RECT frame = {-200, 800, 920, 1560};
  RECT fitted = proton_win_initial_rect(frame, work, 2800, 1900, 0);
  CHECK(EqualRect(&fitted, &work));
  fitted = proton_win_initial_rect(frame, work, 600, 400, 0);
  CHECK(fitted.left == -600 && fitted.top == 680);
  CHECK(fitted.right == 0 && fitted.bottom == 1080);
  fitted = proton_win_initial_rect(frame, work, 2800, 1900, 1);
  CHECK(fitted.right - fitted.left == 2800);
  CHECK(fitted.bottom - fitted.top == 1900);
  fitted = proton_win_initial_rect(frame, work, 2800, 1900, 2);
  CHECK(fitted.right - fitted.left == 2800);
  fitted = proton_win_initial_rect(frame, work, 2800, 1900, 3);
  CHECK(EqualRect(&fitted, &work));
cleanup:
  return result;
}

static LRESULT CALLBACK geometry_window_proc(HWND hwnd, UINT message,
                                             WPARAM wparam, LPARAM lparam) {
  if (message == WM_NCCREATE) {
    CREATESTRUCTW *create = (CREATESTRUCTW *)lparam;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)create->lpCreateParams);
  }
  if (message == WM_NCCALCSIZE && wparam == TRUE &&
      GetWindowLongPtrW(hwnd, GWLP_USERDATA) != 0) {
    NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lparam;
    LONG top = params->rgrc[0].top;
    LRESULT result = DefWindowProcW(hwnd, message, wparam, lparam);
    if (result != 0)
      return result;
    params->rgrc[0].top = top;
    return 0;
  }
  return DefWindowProcW(hwnd, message, wparam, lparam);
}

int32_t proton_test_view_caption_clip(void) {
  int result = 0;
  HWND parent = NULL;
  HRGN region = NULL;
  ATOM window_class = 0;
  HINSTANCE instance = GetModuleHandleW(NULL);
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  WNDCLASSW cls = {0};
  cls.lpfnWndProc = geometry_window_proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"ProtonViewCaptionTest";
  window_class = RegisterClassW(&cls);
  CHECK(window_class != 0);
  parent = CreateWindowExW(0, cls.lpszClassName, L"View caption test",
                           WS_OVERLAPPEDWINDOW, 100, 100, 900, 700, NULL,
                           NULL, instance, (void *)1);
  CHECK(parent != NULL);
  HWND child = CreateWindowExW(0, L"STATIC", L"View", WS_CHILD,
                              0, 0, 1, 1, parent, NULL, instance, NULL);
  CHECK(child != NULL);
  proton_engine_window_t window = {0};
  proton_engine_view_t view = {0};
  window.hwnd = parent;
  window.titlebar_overlay = 1;
  window.views = &view;
  view.window = &window;
  view.hwnd = child;
  char error[256] = {0};
  region = CreateRectRgn(0, 0, 0, 0);
  CHECK(region != NULL);
  for (int pass = 0; pass < 2; pass++) {
    SetWindowPos(parent, NULL, 100, 100, 900 - pass * 100, 700,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RECT client, buttons;
    CHECK(GetClientRect(parent, &client));
    CHECK(proton_engine_overlay_caption_buttons_rect(parent, &buttons));
    int width = proton_win_logical(client.right, GetDpiForWindow(parent));
    CHECK(proton_engine_view_set_bounds(&view, 40, 0, width - 40, 300,
                                        error, sizeof(error)) == PROTON_OK);
    POINT button = {(buttons.left + buttons.right) / 2,
                    (buttons.top + buttons.bottom) / 2};
    MapWindowPoints(parent, child, &button, 1);
    CHECK(GetWindowRgn(child, region) != ERROR);
    CHECK(!PtInRegion(region, button.x, button.y));
    CHECK(PtInRegion(region, 10, 100));
    /* A moved view no longer overlaps the caption: remove the old cutout. */
    CHECK(proton_engine_view_set_bounds(&view, 40, 100, width - 40, 300,
                                        error, sizeof(error)) == PROTON_OK);
    CHECK(GetWindowRgn(child, region) == SIMPLEREGION);
    CHECK(PtInRegion(region, button.x, button.y));
    view.y = 0;
    proton_engine_window_layout_views(&window);
    CHECK(GetWindowRgn(child, region) != ERROR);
    CHECK(!PtInRegion(region, button.x, button.y));
  }
cleanup:
  if (region != NULL) DeleteObject(region);
  if (parent != NULL) DestroyWindow(parent);
  if (window_class != 0) UnregisterClassW(cls.lpszClassName, instance);
  if (previous != NULL) SetThreadDpiAwarenessContext(previous);
  return result;
}

int32_t proton_test_window_native_sizes(int32_t overlay) {
  int result = 0;
  HWND hwnd = NULL;
  ATOM window_class = 0;
  HINSTANCE instance = GetModuleHandleW(NULL);
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CHECK(previous != NULL);
  WNDCLASSW cls = {0};
  cls.lpfnWndProc = geometry_window_proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"ProtonWindowGeometryTest";
  window_class = RegisterClassW(&cls);
  CHECK(window_class != 0);
  hwnd = CreateWindowExW(0, cls.lpszClassName, L"Proton geometry test",
                         WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 400,
                         300, NULL, NULL, instance, (void *)(INT_PTR)overlay);
  CHECK(hwnd != NULL);
  UINT dpi = GetDpiForWindow(hwnd);
  CHECK(dpi >= 96);
  CHECK(proton_win_initialize_geometry(hwnd, 1120, 760, 0));
  CHECK(!IsWindowVisible(hwnd));
  MONITORINFO info = {.cbSize = sizeof(MONITORINFO)};
  CHECK(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                        &info));
  RECT frame, client;
  CHECK(GetWindowRect(hwnd, &frame));
  CHECK(frame.right - frame.left == min(proton_win_pixels(1120, dpi),
                                        info.rcWork.right - info.rcWork.left));
  CHECK(frame.bottom - frame.top ==
        min(proton_win_pixels(760, dpi), info.rcWork.bottom - info.rcWork.top));
  CHECK(frame.left >= info.rcWork.left && frame.right <= info.rcWork.right);
  CHECK(frame.top >= info.rcWork.top && frame.bottom <= info.rcWork.bottom);

  proton_engine_window_t window = {0};
  window.hwnd = hwnd;
  window.resizable = 1;
  window.titlebar_overlay = overlay;
  char error[256] = {0};
  if (!overlay) {
    CHECK(proton_engine_window_set_titlebar_overlay(
              &window, 48, 0xff222222, 0xffffffff, error, sizeof(error)) ==
          PROTON_ERR_UNSUPPORTED);
  }
  CHECK(proton_engine_window_set_size(&window, 640, 480, error,
                                      sizeof(error)) == PROTON_OK);
  CHECK(GetWindowRect(hwnd, &frame));
  CHECK(frame.right - frame.left == proton_win_pixels(640, dpi));
  CHECK(frame.bottom - frame.top == proton_win_pixels(480, dpi));
  proton_engine_window_state_t state;
  CHECK(proton_engine_window_get_state(&window, &state, error, sizeof(error)) ==
        PROTON_OK);
  CHECK(state.width == 640 && state.height == 480);

  CHECK(proton_engine_window_set_content_size(&window, 503, 307, error,
                                              sizeof(error)) == PROTON_OK);
  CHECK(GetClientRect(hwnd, &client));
  CHECK(client.right == proton_win_pixels(503, dpi));
  CHECK(client.bottom == proton_win_pixels(307, dpi));
  int32_t width, height;
  CHECK(proton_engine_window_get_content_size(&window, &width, &height, error,
                                              sizeof(error)) == PROTON_OK);
  CHECK(width == 503 && height == 307);
  /* Repeating a logical-size request must not scale the previous size again. */
  CHECK(proton_engine_window_set_content_size(&window, 503, 307, error,
                                              sizeof(error)) == PROTON_OK);
  RECT repeated;
  CHECK(GetClientRect(hwnd, &repeated));
  CHECK(EqualRect(&client, &repeated));
cleanup:
  if (hwnd != NULL)
    DestroyWindow(hwnd);
  if (window_class != 0)
    UnregisterClassW(L"ProtonWindowGeometryTest", instance);
  if (previous != NULL)
    SetThreadDpiAwarenessContext(previous);
  return result;
}

/* A DPI change hands the window proc a frame already expressed in the new
 * monitor's pixels. The proc must adopt that rectangle verbatim, leave the
 * logical bookkeeping alone, and still convert later logical requests from the
 * new DPI instead of scaling the frame it was just given a second time. */
int32_t proton_test_window_dpi_change(void) {
  int result = 0;
  HWND hwnd = NULL;
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CHECK(previous != NULL);
  proton_engine_register_window_class();

  proton_engine_window_t window = {0};
  window.resizable = 1;
  hwnd = CreateWindowExW(0, PROTON_ENGINE_WINDOW_CLASS,
                         L"Proton DPI change test", WS_OVERLAPPEDWINDOW,
                         CW_USEDEFAULT, CW_USEDEFAULT, 400, 300, NULL, NULL,
                         GetModuleHandleW(NULL), &window);
  CHECK(hwnd != NULL);
  CHECK(window.hwnd == hwnd);
  window.width = 1120;
  window.height = 760;

  /* SetWindowPos clamps a target frame that does not fit the work area, so
   * derive the requested rectangle from the work area rather than hard-coding
   * one: the assertion is that a fitting suggestion is adopted verbatim, not
   * that the window can be forced past the screen. */
  MONITORINFO info = {.cbSize = sizeof(MONITORINFO)};
  CHECK(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                        &info));
  int work_width = info.rcWork.right - info.rcWork.left;
  int work_height = info.rcWork.bottom - info.rcWork.top;
  /* Fail loudly rather than silently degenerate on a display-less runner. */
  CHECK(work_width >= 200 && work_height >= 200);
  RECT suggested = {info.rcWork.left + work_width / 10,
                    info.rcWork.top + work_height / 10,
                    info.rcWork.left + work_width / 10 + work_width * 3 / 5,
                    info.rcWork.top + work_height / 10 + work_height * 3 / 5};
  SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(240, 240), (LPARAM)&suggested);

  RECT frame;
  CHECK(GetWindowRect(hwnd, &frame));
  CHECK(EqualRect(&frame, &suggested));
  /* The rectangle is already physical, so the logical size is untouched. */
  CHECK(window.width == 1120 && window.height == 760);

  /* A following logical-size request starts from the current DPI, so the size
   * the caller asked for is the size it gets -- no compounding scale factor.
   * Half the work area stays inside it at any DPI. */
  UINT dpi = proton_win_window_dpi(hwnd);
  CHECK(dpi >= 96);
  int logical_width = proton_win_logical(work_width / 2, dpi);
  int logical_height = proton_win_logical(work_height / 2, dpi);
  char error[256] = {0};
  CHECK(proton_engine_window_set_size(&window, logical_width, logical_height,
                                      error,
                                      sizeof(error)) == PROTON_OK);
  CHECK(GetWindowRect(hwnd, &frame));
  CHECK(frame.right - frame.left == proton_win_pixels(logical_width, dpi));
  CHECK(frame.bottom - frame.top == proton_win_pixels(logical_height, dpi));
cleanup:
  if (hwnd != NULL)
    DestroyWindow(hwnd);
  if (previous != NULL)
    SetThreadDpiAwarenessContext(previous);
  return result;
}

int32_t proton_test_titlebar_dpi_regions(void) {
  int result = 0;
  const UINT dpis[] = {96, 120, 144, 192, 240};
  const proton_win_titlebar_region_t regions[] = {
      {0, 0, 600, 46, 1}, {14, 9, 28, 28, 0}};
  const proton_win_titlebar_region_t reversed[] = {regions[1], regions[0]};
  for (int i = 0; i < 5; ++i) {
    const UINT dpi = dpis[i];
    /* Inspect every physical pixel of the button, not only its center. */
    const int left = (14 * dpi + 95) / 96;
    const int top = (9 * dpi + 95) / 96;
    const int right = (42 * dpi + 95) / 96;
    const int bottom = (37 * dpi + 95) / 96;
    for (int x = left; x < right; ++x) {
      for (int y = top; y < bottom; ++y) {
        POINT point = {x, y};
        CHECK(!proton_win_titlebar_point_in_draggable_regions(
            point, dpi, 2, regions));
        CHECK(!proton_win_titlebar_point_in_draggable_regions(
            point, dpi, 2, reversed));
      }
    }
    const POINT outside[] = {
        {left - 1, top}, {right, top}, {left, top - 1}, {left, bottom}};
    for (int j = 0; j < 4; ++j) {
      CHECK(proton_win_titlebar_point_in_draggable_regions(
          outside[j], dpi, 2, regions));
    }
    POINT negative = {-1, top};
    CHECK(!proton_win_titlebar_point_in_draggable_regions(
        negative, dpi, 2, regions));
    POINT below = {left, (46 * dpi + 95) / 96};
    CHECK(!proton_win_titlebar_point_in_draggable_regions(
        below, dpi, 2, regions));
  }
cleanup:
  return result;
}

/* Exercise the real overlay hit-test with screen-pixel mouse coordinates,
 * while CEF's cached regions remain in view DIPs. No browser or visible
 * window is needed to cover the Win32/renderer coordinate boundary. */
int32_t proton_test_titlebar_native_hit_test(void) {
  int result = 0;
  HWND hwnd = NULL;
  ATOM window_class = 0;
  HINSTANCE instance = GetModuleHandleW(NULL);
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CHECK(previous != NULL);
  WNDCLASSW cls = {0};
  cls.lpfnWndProc = geometry_window_proc;
  cls.hInstance = instance;
  cls.lpszClassName = L"ProtonTitlebarHitTest";
  window_class = RegisterClassW(&cls);
  CHECK(window_class != 0);
  proton_win_titlebar_region_t regions[] = {
      {0, 0, 600, 46, 1}, {14, 9, 28, 28, 0}};
  proton_engine_window_t window = {0};
  window.titlebar_overlay = 1;
  window.draggable_regions_reported = 1;
  window.draggable_regions = regions;
  window.draggable_region_count = 2;
  hwnd = CreateWindowExW(0, cls.lpszClassName, L"Proton titlebar test",
                         WS_OVERLAPPEDWINDOW, 100, 100, 900, 400, NULL, NULL,
                         instance, &window);
  CHECK(hwnd != NULL);
  window.hwnd = hwnd;
  CHECK(!IsWindowVisible(hwnd));
  const UINT dpi = GetDpiForWindow(hwnd);
  CHECK(dpi >= USER_DEFAULT_SCREEN_DPI);
  const int xs[] = {15, 28, 41};
  const int ys[] = {10, 23, 36};
  for (int x = 0; x < 3; ++x) {
    for (int y = 0; y < 3; ++y) {
      POINT point = {proton_win_pixels(xs[x], dpi),
                     proton_win_pixels(ys[y], dpi)};
      CHECK(ClientToScreen(hwnd, &point));
      CHECK(proton_engine_overlay_hit_test(
                hwnd, MAKELPARAM(point.x, point.y)) == HTCLIENT);
    }
  }
  POINT empty_chrome = {proton_win_pixels(80, dpi),
                        proton_win_pixels(23, dpi)};
  CHECK(ClientToScreen(hwnd, &empty_chrome));
  CHECK(proton_engine_overlay_hit_test(
            hwnd, MAKELPARAM(empty_chrome.x, empty_chrome.y)) == HTCAPTION);
cleanup:
  if (hwnd != NULL)
    DestroyWindow(hwnd);
  if (window_class != 0)
    UnregisterClassW(L"ProtonTitlebarHitTest", instance);
  if (previous != NULL)
    SetThreadDpiAwarenessContext(previous);
  return result;
}

static LRESULT custom_titlebar_hit(HWND hwnd, POINT point) {
  ClientToScreen(hwnd, &point);
  return SendMessageW(hwnd, WM_NCHITTEST, 0, MAKELPARAM(point.x, point.y));
}

int32_t proton_test_custom_titlebar_dpi(void) {
  int result = 0;
  const UINT dpis[] = {96, 144, 240};
  const RECT clients[] = {
      {0, 0, 800, 600}, {0, 0, 1200, 900}, {0, 0, 2000, 1500}};
  const RECT expected[] = {
      {662, 0, 800, 64}, {993, 0, 1200, 96}, {1655, 0, 2000, 160}};
  for (size_t i = 0; i < sizeof(dpis) / sizeof(dpis[0]); ++i) {
    RECT buttons;
    CHECK(proton_win_custom_titlebar_controls_rect(&clients[i], 64, dpis[i],
                                                   &buttons));
    CHECK(EqualRect(&buttons, &expected[i]));
  }
cleanup:
  return result;
}

static const wchar_t titlebar_preview_child_class[] =
    L"ProtonTitlebarPreviewChild";

static LRESULT CALLBACK titlebar_preview_child(HWND hwnd, UINT msg,
                                               WPARAM wparam, LPARAM lparam) {
  if (msg == WM_PAINT) {
    const proton_engine_window_t *window =
        (proton_engine_window_t *)GetWindowLongPtrW(GetParent(hwnd),
                                                    GWLP_USERDATA);
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(hwnd, &paint);
    RECT row;
    GetClientRect(hwnd, &row);
    FillRect(dc, &row, (HBRUSH)GetStockObject(WHITE_BRUSH));
    const UINT dpi = proton_win_window_dpi(hwnd);
    row.bottom = proton_win_pixels(window->custom_titlebar.height, dpi);
    SetDCBrushColor(dc, window->custom_titlebar.background);
    FillRect(dc, &row, (HBRUSH)GetStockObject(DC_BRUSH));
    row.left += proton_win_pixels(16, dpi);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, window->custom_titlebar.foreground);
    DrawTextW(dc, L"Proton titlebar preview - F6 changes height and theme", -1,
              &row, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    EndPaint(hwnd, &paint);
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wparam, lparam);
}

/* Optional real input/painting check. The child stands in for the browser's
 * paint surface but runs through the same HWND clipping and subclassing. */
static int preview_custom_titlebar(proton_engine_window_t *window,
                                   proton_engine_view_t *view,
                                   proton_win_titlebar_region_t *drag_region) {
  const HWND hwnd = window->hwnd;
  ShowWindow(view->hwnd, SW_SHOWNA);
  ShowWindow(hwnd, SW_SHOW);
  MSG msg;
  while (IsWindow(hwnd)) {
    if (GetMessageW(&msg, NULL, 0, 0) <= 0) {
      return 0;
    }
    if (msg.message == WM_KEYDOWN && msg.wParam == VK_F6) {
      const int tall = window->custom_titlebar.height == 64;
      if (proton_engine_window_set_titlebar_overlay(
              window, tall ? 32 : 64, tall ? 0xffecf0f7 : 0xff243144,
              tall ? 0xff19212e : 0xfff2f5f9, NULL, 0) != PROTON_OK) {
        return 0;
      }
      drag_region->height = window->custom_titlebar.height;
      InvalidateRect(view->hwnd, NULL, FALSE);
    } else {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    RECT client;
    if (!IsIconic(hwnd) && GetClientRect(hwnd, &client)) {
      const UINT dpi = proton_win_window_dpi(hwnd);
      int width = proton_win_logical(client.right, dpi);
      int height = proton_win_logical(client.bottom, dpi);
      if (width != view->width || height != view->height) {
        view->width = width;
        view->height = height;
        proton_engine_custom_titlebar_relayout(window);
      }
    }
  }
  return 1;
}

int32_t proton_test_custom_titlebar_overlay(void) {
  int result = 0;
  HWND hwnd = NULL;
  HRGN region = NULL;
  ATOM child_class = 0;
  const HINSTANCE instance = GetModuleHandleW(NULL);
  DPI_AWARENESS_CONTEXT previous =
      SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  CHECK(previous != NULL);
  proton_engine_register_window_class();
  proton_win_titlebar_region_t regions[] = {{0, 0, 160, 32, 1},
                                            {14, 10, 28, 18, 0}};
  proton_engine_window_t window = {0};
  window.resizable = window.movable = window.closable = window.focusable = 1;
  window.titlebar_overlay = 1;
  window.fullscreenable = 1;
  window.draggable_regions_reported = 1;
  window.draggable_regions = regions;
  window.draggable_region_count = 2;
  hwnd = CreateWindowExW(0, PROTON_ENGINE_WINDOW_CLASS,
                         L"Proton custom titlebar preview",
                         WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, 100, 100, 880,
                         480, NULL, NULL, GetModuleHandleW(NULL), &window);
  CHECK(hwnd != NULL);
  proton_engine_overlay_apply_frame(&window);
  CHECK(SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_FRAMECHANGED));
  WNDCLASSW cls = {.lpfnWndProc = titlebar_preview_child,
                   .hInstance = instance,
                   .lpszClassName = titlebar_preview_child_class};
  child_class = RegisterClassW(&cls);
  CHECK(child_class != 0);
  HWND child = CreateWindowExW(0, cls.lpszClassName, L"", WS_CHILD, 0, 0, 1, 1,
                               hwnd, NULL, instance, NULL);
  CHECK(child != NULL);
  region = CreateRectRgn(0, 0, 0, 0);
  CHECK(region != NULL);
  const UINT dpi = proton_win_window_dpi(hwnd);
  RECT client;
  CHECK(GetClientRect(hwnd, &client));
  proton_engine_view_t view = {0};
  view.window = &window;
  view.hwnd = child;
  view.width = proton_win_logical(client.right, dpi);
  view.height = proton_win_logical(client.bottom, dpi);
  window.views = &view;
  int32_t x, y, width, band_height, zoom;
  CHECK(proton_engine_window_set_titlebar_overlay(&window, 64, 0x80ecf0f7,
                                                  0xff19212e, NULL, 0) ==
        PROTON_ERR_INVALID_ARGUMENT);
  CHECK(window.titlebar_buttons[0] == NULL);
  CHECK(proton_engine_window_set_titlebar_overlay(
            &window, 16, 0xffecf0f7, 0xff19212e, NULL, 0) == PROTON_OK);
  CHECK(proton_engine_window_set_titlebar_overlay(&window, 15, 0xffecf0f7,
                                                  0xff19212e, NULL, 0) ==
        PROTON_ERR_INVALID_ARGUMENT);
  CHECK(proton_engine_window_get_titlebar_area(&window, &x, &y, &width,
                                               &band_height, &zoom, NULL,
                                               0) == PROTON_OK);
  CHECK(band_height == 16);
  for (int height = 64; height >= 32; height -= 32) {
    regions[0].height = height;
    CHECK(proton_engine_window_set_titlebar_overlay(
              &window, height, 0xffecf0f7, 0xff19212e, NULL, 0) == PROTON_OK);
    CHECK(proton_engine_window_get_titlebar_area(&window, &x, &y, &width,
                                                 &band_height, &zoom, NULL,
                                                 0) == PROTON_OK);
    const int button_width = proton_win_pixels(46, dpi);
    const int controls_left = client.right - 3 * button_width;
    const int bottom = proton_win_pixels(height, dpi);
    CHECK(x == 0 && y == 0 && band_height == height && zoom == 100);
    CHECK(width == proton_win_logical(controls_left, dpi));
    const POINT max_top = {controls_left + button_width, 0};
    const POINT max_bottom = {max_top.x, bottom - 1};
    const POINT below = {max_top.x, bottom};
    RECT button_rect;
    CHECK(GetWindowRect(window.titlebar_buttons[1], &button_rect));
    MapWindowPoints(NULL, hwnd, (POINT *)&button_rect, 2);
    CHECK(button_rect.left == max_top.x && button_rect.top == 0 &&
          button_rect.right == max_top.x + button_width &&
          button_rect.bottom == bottom);
    CHECK(custom_titlebar_hit(hwnd, max_top) == HTMAXBUTTON);
    CHECK(custom_titlebar_hit(hwnd, max_bottom) == HTMAXBUTTON);
    CHECK(custom_titlebar_hit(hwnd, below) == HTCLIENT);
    CHECK(GetWindowRgn(child, region) == COMPLEXREGION);
    CHECK(!PtInRegion(region, max_bottom.x, max_bottom.y));
    CHECK(PtInRegion(region, below.x, below.y));
    const int expected_y = proton_win_pixels(20, dpi);
    CHECK(custom_titlebar_hit(hwnd, (POINT){proton_win_pixels(28, dpi),
                                            expected_y}) == HTCLIENT);
    CHECK(custom_titlebar_hit(hwnd, (POINT){proton_win_pixels(80, dpi),
                                            expected_y}) == HTCAPTION);
    CHECK(custom_titlebar_hit(hwnd, (POINT){proton_win_pixels(80, dpi), 0}) ==
          HTTOP);
  }
  // A focused browser child must not swallow the standard system-menu shortcut.
  SendMessageW(child, WM_SYSKEYDOWN, VK_SPACE, 1L << 29);
  SendMessageW(child, WM_SYSCHAR, L' ', 1L << 29);
  MSG menu;
  CHECK(PeekMessageW(&menu, hwnd, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_REMOVE));
  CHECK(menu.hwnd == hwnd && menu.wParam == SC_KEYMENU && menu.lParam == L' ');
  CHECK(!PeekMessageW(&menu, hwnd, WM_SYSCOMMAND, WM_SYSCOMMAND, PM_NOREMOVE));

  const HWND maximize = window.titlebar_buttons[1];
  proton_engine_window_action_t fullscreen = {
      .kind = PROTON_ENGINE_WINDOW_SET_FULLSCREEN, .value = 1};
  CHECK(proton_engine_window_apply(&window, &fullscreen, NULL, 0) == PROTON_OK);
  CHECK(!(GetWindowLongW(maximize, GWL_STYLE) & WS_VISIBLE));
  CHECK(proton_engine_window_get_titlebar_area(&window, &x, &y, &width,
                                               &band_height, &zoom, NULL,
                                               0) == PROTON_OK);
  CHECK(width == 0 && band_height == 0);
  CHECK(GetWindowRgn(child, region) == SIMPLEREGION);
  fullscreen.value = 0;
  CHECK(proton_engine_window_apply(&window, &fullscreen, NULL, 0) == PROTON_OK);
  CHECK(GetWindowLongW(maximize, GWL_STYLE) & WS_VISIBLE);
  CHECK(proton_engine_window_get_titlebar_area(&window, &x, &y, &width,
                                               &band_height, &zoom, NULL,
                                               0) == PROTON_OK);
  CHECK(band_height == 32);
  CHECK(GetWindowRgn(child, region) == COMPLEXREGION);

  // Drive the real window-procedure relayout with a system-style suggested
  // rect, without requiring two physical displays for the fixture.
  RECT suggested;
  CHECK(GetWindowRect(hwnd, &suggested));
  suggested.right -= proton_win_pixels(32, dpi);
  SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&suggested);
  CHECK(GetClientRect(hwnd, &client));
  RECT moved_button;
  CHECK(GetWindowRect(maximize, &moved_button));
  MapWindowPoints(NULL, hwnd, (POINT *)&moved_button, 2);
  CHECK(moved_button.right == client.right - proton_win_pixels(46, dpi));
  CHECK(moved_button.bottom == proton_win_pixels(32, dpi));
  CHECK(GetWindowRgn(child, region) == COMPLEXREGION);
  CHECK(!PtInRegion(region, moved_button.left, moved_button.bottom - 1));

  CHECK(proton_engine_window_set_titlebar_overlay(&window, 0, 0, 0, NULL, 0) ==
        PROTON_OK);
  CHECK(window.titlebar_buttons[1] == NULL && !IsWindow(maximize));

  wchar_t preview[2];
  if (GetEnvironmentVariableW(L"PROTON_TEST_TITLEBAR_PREVIEW", preview, 2) ==
          1 &&
      preview[0] == L'1') {
    CHECK(proton_engine_window_set_titlebar_overlay(
              &window, 32, 0xffecf0f7, 0xff19212e, NULL, 0) == PROTON_OK);
    CHECK(preview_custom_titlebar(&window, &view, &regions[0]));
  }
cleanup:
  if (region != NULL)
    DeleteObject(region);
  if (hwnd != NULL && IsWindow(hwnd))
    DestroyWindow(hwnd);
  if (child_class != 0)
    UnregisterClassW(titlebar_preview_child_class, instance);
  if (previous != NULL)
    SetThreadDpiAwarenessContext(previous);
  return result;
}

int32_t proton_test_custom_titlebar_close_interception(void) {
  int result = 0;
  HWND hwnd = NULL;
  proton_engine_window_t window = {0};
  window.titlebar_overlay = 1;
  window.closable = 1;
  proton_engine_register_window_class();
  hwnd = CreateWindowExW(0, PROTON_ENGINE_WINDOW_CLASS, L"Overlay close test",
                         WS_OVERLAPPEDWINDOW, 100, 100, 640, 480, NULL, NULL,
                         GetModuleHandleW(NULL), &window);
  CHECK(hwnd != NULL);
  CHECK(proton_engine_window_set_titlebar_overlay(
            &window, 32, 0xffecf0f7, 0xff19212e, NULL, 0) == PROTON_OK);
  CHECK(proton_engine_window_set_close_interception(&window, 1, NULL, 0) ==
        PROTON_OK);

  // Follow the physical caption-button path through capture and release.
  RECT controls;
  CHECK(proton_engine_overlay_controls_rect(&window, &controls));
  const POINT client_point = {controls.right - 1, (controls.bottom - 1) / 2};
  POINT screen_point = client_point;
  CHECK(ClientToScreen(hwnd, &screen_point));
  const LPARAM screen = MAKELPARAM(screen_point.x, screen_point.y);
  CHECK(SendMessageW(hwnd, WM_NCHITTEST, 0, screen) == HTCLOSE);
  uint64_t last_request = 0;
  MSG msg;
  for (int allow = 0; allow <= 1; ++allow) {
    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCLOSE, screen);
    SendMessageW(hwnd, WM_LBUTTONUP, 0,
                 MAKELPARAM(client_point.x, client_point.y));
    CHECK(IsWindow(hwnd) && window.close_request_pending &&
          window.close_request_id != last_request);
    last_request = window.close_request_id;
    CHECK(proton_engine_window_respond_close_request(
              &window, last_request, allow, NULL, 0) == PROTON_OK);
    CHECK(IsWindow(hwnd) && !window.close_request_pending);
    if (!allow) {
      CHECK(!PeekMessageW(&msg, hwnd, WM_CLOSE, WM_CLOSE, PM_NOREMOVE));
    }
  }
  CHECK(PeekMessageW(&msg, hwnd, WM_CLOSE, WM_CLOSE, PM_REMOVE));
  DispatchMessageW(&msg);
  CHECK(!IsWindow(hwnd));
cleanup:
  if (hwnd != NULL && IsWindow(hwnd))
    DestroyWindow(hwnd);
  return result;
}

/* No CEF or visible windows: replay OnBeforeClose's posted HWND destruction
 * through the production window procedure, with a collection pass in between. */
int32_t proton_test_closed_modal_window_collection(void) {
  int result = 0;
  int queued = 0;
  HWND parent = NULL;
  HWND modal = NULL;
  HMENU menu = NULL;
  proton_engine_window_t *window = calloc(1, sizeof(*window));
  CHECK(window != NULL);
  CHECK(proton_engine_closed_windows_ready_for_shutdown());
  parent = CreateWindowExW(0, L"STATIC", L"Modal parent test",
                           WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL,
                           GetModuleHandleW(NULL), NULL);
  CHECK(parent != NULL);
  proton_engine_register_window_class();
  modal = CreateWindowExW(0, PROTON_ENGINE_WINDOW_CLASS, L"Modal cleanup test",
                          WS_OVERLAPPEDWINDOW, 0, 0, 200, 100, parent, NULL,
                          GetModuleHandleW(NULL), window);
  CHECK(modal != NULL);
  CHECK(!IsWindowVisible(modal));
  window->parent_hwnd = parent;
  window->modal_parent = 1;
  EnableWindow(parent, FALSE);
  CHECK(!IsWindowEnabled(parent));
  menu = CreateMenu();
  CHECK(menu != NULL);
  window->app_menu = menu;
  window->window_icon = CopyIcon(LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION));
  CHECK(window->window_icon != NULL);
  CHECK(PostMessageW(modal, PROTON_ENGINE_WM_DESTROY_SELF, 0, 0));
  proton_engine_window_defer_free(window);
  queued = 1;
  proton_engine_free_closed_windows();
  // Do not dereference window until retention has been established: the old
  // collector freed it and cleared GWLP_USERDATA at this point.
  CHECK(GetWindowLongPtrW(modal, GWLP_USERDATA) == (LONG_PTR)window);
  CHECK(!proton_engine_closed_windows_ready_for_shutdown());
  CHECK(IsWindow(modal));
  CHECK(!IsWindowEnabled(parent));
  MSG message;
  CHECK(PeekMessageW(&message, modal, PROTON_ENGINE_WM_DESTROY_SELF,
                     PROTON_ENGINE_WM_DESTROY_SELF, PM_REMOVE));
  DispatchMessageW(&message);
  CHECK(!IsWindow(modal));
  CHECK(IsWindowEnabled(parent));
  CHECK(window->hwnd == NULL);
  CHECK(window->app_menu == NULL);
  CHECK(!IsMenu(menu));
  CHECK(window->window_icon == NULL);
  CHECK(proton_engine_closed_windows_ready_for_shutdown());
cleanup:
  if (modal != NULL && IsWindow(modal)) DestroyWindow(modal);
  if (queued) {
    proton_engine_free_closed_windows();
  } else {
    free(window);
  }
  if (menu != NULL && IsMenu(menu)) DestroyMenu(menu);
  if (parent != NULL) DestroyWindow(parent);
  return result;
}


/* Real hidden HWNDs and the production window procedure, with only CEF's
 * browser/host interface substituted. This tests the embedder handoff, not NVDA
 * or Chromium's implementation of SetFocus. */
typedef struct {
  cef_browser_host_t host;
  HWND content;
  int focus_calls;
  int acquired;
  int released;
} focus_test_host_t;

typedef struct {
  cef_browser_t browser;
  focus_test_host_t host;
  int id;
} focus_test_browser_t;

static void CEF_CALLBACK focus_test_add_ref(cef_base_ref_counted_t *base) {
  (void)base;
}

static int CEF_CALLBACK focus_test_release(cef_base_ref_counted_t *base) {
  (void)base;
  return 0;
}

static int CEF_CALLBACK focus_test_host_release(cef_base_ref_counted_t *base) {
  ((focus_test_host_t *)base)->released++;
  return 0;
}

static int CEF_CALLBACK focus_test_identifier(cef_browser_t *self) {
  return ((focus_test_browser_t *)self)->id;
}

static cef_browser_host_t *CEF_CALLBACK focus_test_get_host(cef_browser_t *self) {
  focus_test_host_t *host = &((focus_test_browser_t *)self)->host;
  host->acquired++;
  return &host->host;
}

static void CEF_CALLBACK focus_test_set_focus(cef_browser_host_t *self, int focus) {
  focus_test_host_t *host = (focus_test_host_t *)self;
  if (focus) {
    host->focus_calls++;
    SetFocus(host->content);
  }
}

static HWND CEF_CALLBACK focus_test_get_window_handle(cef_browser_host_t *self) {
  return ((focus_test_host_t *)self)->content;
}

static void focus_test_init(focus_test_browser_t *browser, int id, HWND content) {
  memset(browser, 0, sizeof(*browser));
  browser->browser.base.size = sizeof(browser->browser);
  browser->browser.base.add_ref = focus_test_add_ref;
  browser->browser.base.release = focus_test_release;
  browser->browser.get_identifier = focus_test_identifier;
  browser->browser.get_host = focus_test_get_host;
  browser->host.host.base.size = sizeof(browser->host.host);
  browser->host.host.base.release = focus_test_host_release;
  browser->host.host.set_focus = focus_test_set_focus;
  browser->host.host.get_window_handle = focus_test_get_window_handle;
  browser->host.content = content;
  browser->id = id;
}

int32_t proton_test_window_browser_focus(void) {
  int result = 0;
  HWND frame = NULL;
  proton_engine_window_t window = {0};
  proton_engine_view_t view = {0};
  proton_browser_registry_t *registry = proton_browser_registry_create(NULL, NULL);
  CHECK(registry != NULL);
  proton_engine_register_window_class();
  frame = CreateWindowExW(0, PROTON_ENGINE_WINDOW_CLASS, L"Focus handoff test",
                          WS_OVERLAPPEDWINDOW, 0, 0, 400, 300, NULL, NULL,
                          GetModuleHandleW(NULL), &window);
  CHECK(frame != NULL);
  CHECK(!IsWindowVisible(frame));
  // Activation may precede browser creation, leaving focus on the frame.
  SetFocus(frame);
  CHECK(GetFocus() == frame);
  HWND main_content = CreateWindowExW(0, L"STATIC", L"Main", WS_CHILD,
      0, 0, 200, 200, frame, NULL, GetModuleHandleW(NULL), NULL);
  view.hwnd = CreateWindowExW(0, L"STATIC", L"View", WS_CHILD,
      0, 0, 100, 100, frame, NULL, GetModuleHandleW(NULL), NULL);
  HWND view_content = CreateWindowExW(0, L"STATIC", L"View content", WS_CHILD,
      0, 0, 100, 100, view.hwnd, NULL, GetModuleHandleW(NULL), NULL);
  CHECK(main_content != NULL && view.hwnd != NULL && view_content != NULL);
  focus_test_browser_t main_browser;
  focus_test_browser_t view_browser;
  focus_test_init(&main_browser, 1, main_content);
  focus_test_init(&view_browser, 2, view_content);
  window.focusable = 1;
  window.views = &view;
  view.window = &window;
  view.native_id = 42;
  view.visible = 1;
  window.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_MAIN, &window, NULL);
  view.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_VIEW, &view, NULL);
  CHECK(window.browser_lifecycle != NULL && view.browser_lifecycle != NULL);
  proton_browser_lifecycle_on_after_created(window.browser_lifecycle,
                                            &main_browser.browser);
  proton_browser_lifecycle_on_after_created(view.browser_lifecycle,
                                            &view_browser.browser);

  char error[256] = {0};
  CHECK(proton_engine_window_focus(&window, error, sizeof(error)) == PROTON_OK);
  CHECK(main_browser.host.focus_calls == 1 && GetFocus() == main_content);
  SetFocus(view_content);
  SendMessageW(frame, WM_ACTIVATE, WA_INACTIVE, 0);
  SetFocus(NULL);
  SetFocus(frame);
  CHECK(view_browser.host.focus_calls == 1 && GetFocus() == view_content);
  CHECK(main_browser.host.focus_calls == 1);

  // An explicit window focus must also preserve a focused child browser.
  CHECK(proton_engine_window_focus(&window, error, sizeof(error)) == PROTON_OK);
  CHECK(view_browser.host.focus_calls == 2 && GetFocus() == view_content);

  view.visible = 0;
  SetFocus(NULL);
  SetFocus(frame);
  CHECK(main_browser.host.focus_calls == 2 && GetFocus() == main_content);
  view.visible = 1;
  SetFocus(view_content);
  SendMessageW(frame, WM_ACTIVATE, WA_INACTIVE, 0);
  view.closed = 1;
  SetFocus(NULL);
  SetFocus(frame);
  CHECK(main_browser.host.focus_calls == 3 && GetFocus() == main_content);

  // Focus messages can arrive for a disabled frame during modal shutdown.
  EnableWindow(frame, FALSE);
  SendMessageW(frame, WM_SETFOCUS, 0, 0);
  CHECK(main_browser.host.focus_calls == 3);
  EnableWindow(frame, TRUE);
  window.focusable = 0;
  SendMessageW(frame, WM_SETFOCUS, 0, 0);
  CHECK(main_browser.host.focus_calls == 3);
  window.focusable = 1;
  window.destroy_requested = 1;
  SendMessageW(frame, WM_SETFOCUS, 0, 0);
  CHECK(main_browser.host.focus_calls == 3);
  CHECK(main_browser.host.acquired == main_browser.host.released);
  CHECK(view_browser.host.acquired == view_browser.host.released);
cleanup:
  if (frame != NULL) DestroyWindow(frame);
  proton_browser_registry_destroy(registry);
  return result;
}

/* Capture this window's composited client area even if another window covers it. */
static COLORREF modal_resize_pixel(HWND frame, int x, int y) {
  RECT client;
  if (!IsWindowVisible(frame) || !GetClientRect(frame, &client))
    return CLR_INVALID;
  HDC source = GetDC(frame);
  if (source == NULL) return CLR_INVALID;
  HDC capture = CreateCompatibleDC(source);
  HBITMAP bitmap = CreateCompatibleBitmap(source, client.right, client.bottom);
  ReleaseDC(frame, source);
  COLORREF color = CLR_INVALID;
  if (capture != NULL && bitmap != NULL) {
    HGDIOBJ previous = SelectObject(capture, bitmap);
    if (previous != NULL) {
      if (PrintWindow(frame, capture, PW_CLIENTONLY | PW_RENDERFULLCONTENT))
        color = GetPixel(capture, x, y);
      SelectObject(capture, previous);
    }
  }
  if (bitmap != NULL) DeleteObject(bitmap);
  if (capture != NULL) DeleteDC(capture);
  return color;
}

int32_t proton_test_modal_resize_page_visible(void) {
  proton_engine_window_t *window = proton_engine_windows_head();
  return window != NULL &&
         modal_resize_pixel(window->hwnd, 32, 100) == RGB(24, 64, 128);
}

int32_t proton_test_window_modal_resize(void) {
  int result = 0;
  proton_engine_window_t *window = proton_engine_windows_head();
  if (window == NULL) return __LINE__;
  HWND frame = window->hwnd;
  RECT before, outer, client, child;
  SendMessageW(frame, WM_ENTERSIZEMOVE, 0, 0);
  CHECK(GetClientRect(frame, &before) && GetWindowRect(frame, &outer));
  CHECK(SetWindowPos(frame, NULL, 0, 0,
                     outer.right - outer.left + before.right,
                     outer.bottom - outer.top,
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE));
  CHECK(GetClientRect(frame, &client) && client.right > before.right);
  cef_browser_t *browser = proton_engine_window_browser(window);
  CHECK(browser != NULL);
  cef_browser_host_t *host = browser->get_host(browser);
  CHECK(host != NULL);
  HWND content = host->get_window_handle(host);
  host->base.release(&host->base);
  CHECK(content != NULL && GetClientRect(content, &child));
  CHECK(EqualRect(&client, &child));

  /* Hold the new size without another resize or a turn of Proton's host loop.
   * Dispatch normal Win32 messages as the native modal loop would. */
  int x = before.right + (client.right - before.right) / 2;
  ULONGLONG deadline = GetTickCount64() + 5000;
  while (modal_resize_pixel(frame, x, 100) != RGB(32, 160, 80)) {
    CHECK(GetTickCount64() < deadline);
    MSG msg;
    if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    } else {
      MsgWaitForMultipleObjects(0, NULL, FALSE, 16, QS_ALLINPUT);
    }
  }
cleanup:
  SendMessageW(frame, WM_EXITSIZEMOVE, 0, 0);
  return result;
}

#elif defined(__linux__)

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gdk/gdkx.h>
#include <gtk/gtk.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>

#include "../../src/engine/cef_linux/linux_internal.h"
#include "include/capi/cef_frame_capi.h"

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      result = __LINE__;                                                       \
      goto cleanup;                                                            \
    }                                                                          \
  } while (0)

typedef struct {
  cef_frame_t frame;
  int undo_calls;
  int redo_calls;
  int paste_calls;
  int acquired;
  int released;
} linux_focus_test_frame_t;

typedef struct {
  cef_browser_host_t host;
  Display *display;
  Window content;
  cef_client_t *client;
  int focus_calls;
  int acquired;
  int released;
} linux_focus_test_host_t;

typedef struct {
  cef_browser_t browser;
  linux_focus_test_host_t host;
  linux_focus_test_frame_t frame;
  int id;
} linux_focus_test_browser_t;

static void CEF_CALLBACK linux_focus_test_add_ref(cef_base_ref_counted_t *base) {
  (void)base;
}

static int CEF_CALLBACK linux_focus_test_release(cef_base_ref_counted_t *base) {
  (void)base;
  return 0;
}

static int CEF_CALLBACK
linux_focus_test_host_release(cef_base_ref_counted_t *base) {
  ((linux_focus_test_host_t *)base)->released++;
  return 0;
}

static int CEF_CALLBACK linux_focus_test_identifier(cef_browser_t *self) {
  return ((linux_focus_test_browser_t *)self)->id;
}

static cef_browser_host_t *CEF_CALLBACK
linux_focus_test_get_host(cef_browser_t *self) {
  linux_focus_test_host_t *host = &((linux_focus_test_browser_t *)self)->host;
  host->acquired++;
  return &host->host;
}

static cef_client_t *CEF_CALLBACK
linux_focus_test_get_client(cef_browser_host_t *self) {
  linux_focus_test_host_t *host = (linux_focus_test_host_t *)self;
  if (host->client != NULL) {
    host->client->base.add_ref(&host->client->base);
  }
  return host->client;
}

static void CEF_CALLBACK linux_focus_test_set_focus(cef_browser_host_t *self,
                                                    int focus) {
  linux_focus_test_host_t *host = (linux_focus_test_host_t *)self;
  if (focus) {
    // Intentionally do not call XSetInputFocus here: production code must
    // transfer X11 focus itself even when CEF's Chrome child path skips it.
    host->focus_calls++;
  }
}

static cef_window_handle_t CEF_CALLBACK
linux_focus_test_get_window_handle(cef_browser_host_t *self) {
  return (cef_window_handle_t)((linux_focus_test_host_t *)self)->content;
}

static int CEF_CALLBACK
linux_focus_test_frame_release(cef_base_ref_counted_t *base) {
  ((linux_focus_test_frame_t *)base)->released++;
  return 0;
}

static void CEF_CALLBACK linux_focus_test_frame_undo(cef_frame_t *self) {
  ((linux_focus_test_frame_t *)self)->undo_calls++;
}

static void CEF_CALLBACK linux_focus_test_frame_redo(cef_frame_t *self) {
  ((linux_focus_test_frame_t *)self)->redo_calls++;
}

static void CEF_CALLBACK linux_focus_test_frame_paste(cef_frame_t *self) {
  ((linux_focus_test_frame_t *)self)->paste_calls++;
}

static cef_frame_t *CEF_CALLBACK
linux_focus_test_get_frame(cef_browser_t *self) {
  linux_focus_test_frame_t *frame = &((linux_focus_test_browser_t *)self)->frame;
  frame->acquired++;
  return &frame->frame;
}

static void linux_focus_test_init(linux_focus_test_browser_t *browser, int id,
                                  Display *display, Window content,
                                  proton_engine_client_t *client,
                                  proton_browser_lifecycle_t *lifecycle) {
  memset(browser, 0, sizeof(*browser));
  memset(client, 0, sizeof(*client));
  proton_engine_init_ref_counted(&client->client.base, sizeof(client->client),
                                 &client->refs);
  client->browser_lifecycle = lifecycle;
  browser->browser.base.size = sizeof(browser->browser);
  browser->browser.base.add_ref = linux_focus_test_add_ref;
  browser->browser.base.release = linux_focus_test_release;
  browser->browser.get_identifier = linux_focus_test_identifier;
  browser->browser.get_host = linux_focus_test_get_host;
  browser->browser.get_main_frame = linux_focus_test_get_frame;
  browser->browser.get_focused_frame = linux_focus_test_get_frame;
  browser->host.host.base.size = sizeof(browser->host.host);
  browser->host.host.base.release = linux_focus_test_host_release;
  browser->host.host.get_client = linux_focus_test_get_client;
  browser->host.host.set_focus = linux_focus_test_set_focus;
  browser->host.host.get_window_handle = linux_focus_test_get_window_handle;
  browser->host.display = display;
  browser->host.content = content;
  browser->host.client = &client->client;
  browser->frame.frame.base.size = sizeof(browser->frame.frame);
  browser->frame.frame.base.release = linux_focus_test_frame_release;
  browser->frame.frame.undo = linux_focus_test_frame_undo;
  browser->frame.frame.redo = linux_focus_test_frame_redo;
  browser->frame.frame.paste = linux_focus_test_frame_paste;
  browser->id = id;
}

static void linux_focus_test_pump(GdkDisplay *gdk_display, Display *display) {
  if (display != NULL) {
    XSync(display, False);
  }
  if (gdk_display != NULL) {
    gdk_display_sync(gdk_display);
  }
  while (gtk_events_pending()) {
    gtk_main_iteration_do(FALSE);
  }
  if (display != NULL) {
    XSync(display, False);
  }
}

static Window linux_focus_test_get_input_focus(Display *display) {
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  return focused;
}

static Window linux_focus_test_find_gdk_focus_window(Display *display,
                                                     Window top_xid,
                                                     Window host_xid) {
  Window root = None;
  Window parent = None;
  Window *children = NULL;
  unsigned int child_count = 0;
  Window found = None;
  if (!XQueryTree(display, top_xid, &root, &parent, &children, &child_count)) {
    return None;
  }
  for (unsigned int i = 0; i < child_count; i++) {
    if (children[i] == host_xid) {
      continue;
    }
    XWindowAttributes attrs;
    if (XGetWindowAttributes(display, children[i], &attrs) &&
        attrs.class == InputOnly && attrs.width == 1 && attrs.height == 1) {
      found = children[i];
      break;
    }
  }
  if (children != NULL) {
    XFree(children);
  }
  return found;
}

int32_t proton_test_linux_platform_supported(void) { return 1; }

int32_t proton_test_linux_xtest_enabled(void) {
  const char *flag = getenv("PROTON_RUN_LINUX_XTEST_TESTS");
  return flag != NULL && strcmp(flag, "1") == 0 ? 1 : 0;
}

/* Real GTK/X11 windows and production Linux focus handlers, with only CEF's
 * browser/host interface substituted. */
int32_t proton_test_linux_window_browser_focus(void) {
  int result = 0;
  char error[256] = {0};
  proton_engine_window_t window = {0};
  proton_engine_view_t view = {0};
  proton_browser_registry_t *registry = NULL;
  GtkWidget *grab_popup = NULL;
  GdkDisplay *gdk_display = NULL;
  Display *display = NULL;

  CHECK(proton_engine_ensure_gtk(error, sizeof(error)));
  registry = proton_browser_registry_create(NULL, NULL);
  CHECK(registry != NULL);

  window.enabled = 1;
  window.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  window.browser_host = gtk_drawing_area_new();
  CHECK(window.window != NULL && window.browser_host != NULL);
  gtk_window_set_default_size(GTK_WINDOW(window.window), 400, 300);
  gtk_container_add(GTK_CONTAINER(window.window), window.browser_host);
  proton_engine_window_install_focus_handlers(&window);
  CHECK(window.focus_filter_installed == 1);
  gtk_widget_realize(window.window);
  gtk_widget_realize(window.browser_host);
  gtk_widget_show_all(window.window);
  proton_engine_window_configure_x11_focus(&window);

  GdkWindow *top_gdk_window = gtk_widget_get_window(window.window);
  GdkWindow *host_gdk_window = gtk_widget_get_window(window.browser_host);
  CHECK(top_gdk_window != NULL && GDK_IS_X11_WINDOW(top_gdk_window));
  CHECK(host_gdk_window != NULL && GDK_IS_X11_WINDOW(host_gdk_window));
  gdk_display = gdk_window_get_display(top_gdk_window);
  display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  CHECK(gdk_display != NULL && display != NULL);
  linux_focus_test_pump(gdk_display, display);

  const Window top_xid = GDK_WINDOW_XID(top_gdk_window);
  const Window host_xid = GDK_WINDOW_XID(host_gdk_window);

  // Verify WM_TAKE_FOCUS was stripped while WM_DELETE_WINDOW remains, and
  // core FocusChangeMask is active on the top-level.
  Atom take_focus = XInternAtom(display, "WM_TAKE_FOCUS", False);
  Atom delete_window = XInternAtom(display, "WM_DELETE_WINDOW", False);
  Atom *protocols = NULL;
  int protocol_count = 0;
  CHECK(XGetWMProtocols(display, top_xid, &protocols, &protocol_count));
  int saw_take_focus = 0;
  int saw_delete_window = 0;
  for (int i = 0; i < protocol_count; i++) {
    if (protocols[i] == take_focus) saw_take_focus = 1;
    if (protocols[i] == delete_window) saw_delete_window = 1;
  }
  XFree(protocols);
  CHECK(!saw_take_focus);
  CHECK(saw_delete_window);

  XWindowAttributes top_attrs;
  CHECK(XGetWindowAttributes(display, top_xid, &top_attrs));
  CHECK((top_attrs.your_event_mask & FocusChangeMask) != 0);

  // Activation before browser creation leaves focus on the frame safely.
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(linux_focus_test_get_input_focus(display) == top_xid);

  Window main_content =
      XCreateSimpleWindow(display, host_xid, 0, 0, 200, 200, 0, 0, 0);
  Window view_content =
      XCreateSimpleWindow(display, host_xid, 0, 0, 100, 100, 0, 0, 0);
  CHECK(main_content != None && view_content != None);
  XMapWindow(display, main_content);
  XMapWindow(display, view_content);
  XSync(display, False);

  window.views = &view;
  view.window = &window;
  view.display = display;
  view.xwindow = (cef_window_handle_t)view_content;
  view.native_id = 42;
  view.visible = 1;
  window.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_MAIN, &window, NULL);
  view.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_VIEW, &view, NULL);
  CHECK(window.browser_lifecycle != NULL && view.browser_lifecycle != NULL);

  linux_focus_test_browser_t main_browser;
  linux_focus_test_browser_t view_browser;
  proton_engine_client_t main_client;
  proton_engine_client_t view_client;
  linux_focus_test_init(&main_browser, 1, display, main_content, &main_client,
                        window.browser_lifecycle);
  linux_focus_test_init(&view_browser, 2, display, view_content, &view_client,
                        view.browser_lifecycle);
  proton_browser_lifecycle_on_after_created(window.browser_lifecycle,
                                            &main_browser.browser);
  proton_browser_lifecycle_on_after_created(view.browser_lifecycle,
                                            &view_browser.browser);

  // Forward existing frame focus once the browser becomes live.
  proton_engine_window_forward_frame_focus(&window);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 1);
  CHECK(linux_focus_test_get_input_focus(display) == main_content);

  // Repeated WM refocus onto the top-level must hand focus back to the browser.
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 2);
  CHECK(linux_focus_test_get_input_focus(display) == main_content);

  // Focus landing on GDK's 1x1 focus window must also forward to the browser,
  // and cached XIDs must match the frame windows.
  Window gdk_focus_window =
      linux_focus_test_find_gdk_focus_window(display, top_xid, host_xid);
  CHECK(gdk_focus_window != None);
  CHECK(window.x11_top_window == top_xid);
  CHECK(window.x11_browser_host_window == host_xid);
  CHECK(window.x11_gdk_focus_window == gdk_focus_window);
  XSetInputFocus(display, gdk_focus_window, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 3);
  CHECK(linux_focus_test_get_input_focus(display) == main_content);

  // Child view focus recorded via CEF on_got_focus is restored on WM refocus.
  XSetInputFocus(display, view_content, RevertToParent, CurrentTime);
  XSync(display, False);
  proton_engine_window_note_browser_focus(&view_browser.browser);
  CHECK(window.focused_view_id == view.native_id);
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(view_browser.host.focus_calls == 1);
  CHECK(main_browser.host.focus_calls == 3);
  CHECK(linux_focus_test_get_input_focus(display) == view_content);

  // Explicit window focus preserves the currently focused child view.
  window.focused_view_id = 0;
  CHECK(proton_engine_window_focus(&window, error, sizeof(error)) == PROTON_OK);
  linux_focus_test_pump(gdk_display, display);
  CHECK(view_browser.host.focus_calls == 2);
  CHECK(main_browser.host.focus_calls == 3);
  CHECK(linux_focus_test_get_input_focus(display) == view_content);

  // Hiding or closing the remembered view falls back to the main browser.
  view.visible = 0;
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 4);
  CHECK(linux_focus_test_get_input_focus(display) == main_content);

  view.visible = 1;
  proton_engine_window_note_browser_focus(&view_browser.browser);
  view.closed = 1;
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 5);
  CHECK(linux_focus_test_get_input_focus(display) == main_content);

  // Disabled windows, active GTK grabs (menus/modals), and destroying windows
  // must not steal focus back into the browser.
  window.enabled = 0;
  gtk_widget_set_sensitive(window.window, FALSE);
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 5);
  window.enabled = 1;
  gtk_widget_set_sensitive(window.window, TRUE);

  XSetInputFocus(display, main_content, RevertToParent, CurrentTime);
  XSync(display, False);
  grab_popup = gtk_window_new(GTK_WINDOW_POPUP);
  CHECK(grab_popup != NULL);
  gtk_grab_add(grab_popup);
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 5);
  gtk_grab_remove(grab_popup);
  gtk_widget_destroy(grab_popup);
  grab_popup = NULL;

  XSetInputFocus(display, main_content, RevertToParent, CurrentTime);
  XSync(display, False);
  window.destroy_requested = 1;
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  linux_focus_test_pump(gdk_display, display);
  CHECK(main_browser.host.focus_calls == 5);

  CHECK(main_browser.host.acquired == main_browser.host.released);
  CHECK(view_browser.host.acquired == view_browser.host.released);

cleanup:
  if (grab_popup != NULL) {
    gtk_grab_remove(grab_popup);
    gtk_widget_destroy(grab_popup);
  }
  proton_engine_window_detach_focus_filter(&window);
  if (window.window != NULL) {
    g_signal_handlers_disconnect_by_data(window.window, &window);
    gtk_widget_destroy(window.window);
    linux_focus_test_pump(gdk_display, display);
  }
  if (display != NULL) {
    XSetInputFocus(display, PointerRoot, RevertToPointerRoot, CurrentTime);
    XSync(display, False);
  }
  proton_browser_registry_destroy(registry);
  return result;
}

typedef Bool (*proton_xtest_query_extension_fn)(Display *, int *, int *, int *,
                                                int *);
typedef int (*proton_xtest_fake_key_event_fn)(Display *, unsigned int, Bool,
                                              unsigned long);
typedef int (*proton_xtest_fake_button_event_fn)(Display *, unsigned int, Bool,
                                                 unsigned long);
typedef int (*proton_xtest_fake_motion_event_fn)(Display *, int, int, int,
                                                 unsigned long);

typedef struct {
  int loaded;
  int available;
  proton_xtest_query_extension_fn query_extension;
  proton_xtest_fake_key_event_fn fake_key_event;
  proton_xtest_fake_button_event_fn fake_button_event;
  proton_xtest_fake_motion_event_fn fake_motion_event;
} proton_linux_xtest_api_t;

static int proton_linux_load_xtest(Display *display,
                                   proton_linux_xtest_api_t *out) {
  static proton_linux_xtest_api_t cached = {0};
  if (display == NULL || out == NULL) {
    return 0;
  }
  if (!cached.loaded) {
    cached.loaded = 1;
    void *handle = dlopen("libXtst.so.6", RTLD_LAZY);
    if (handle == NULL) {
      handle = dlopen("libXtst.so", RTLD_LAZY);
    }
    if (handle != NULL) {
      cached.query_extension = (proton_xtest_query_extension_fn)dlsym(
          handle, "XTestQueryExtension");
      cached.fake_key_event =
          (proton_xtest_fake_key_event_fn)dlsym(handle, "XTestFakeKeyEvent");
      cached.fake_button_event = (proton_xtest_fake_button_event_fn)dlsym(
          handle, "XTestFakeButtonEvent");
      cached.fake_motion_event = (proton_xtest_fake_motion_event_fn)dlsym(
          handle, "XTestFakeMotionEvent");
      int event_base = 0;
      int error_base = 0;
      int major = 0;
      int minor = 0;
      if (cached.query_extension != NULL && cached.fake_key_event != NULL &&
          cached.fake_button_event != NULL &&
          cached.fake_motion_event != NULL &&
          cached.query_extension(display, &event_base, &error_base, &major,
                                 &minor)) {
        cached.available = 1;
      }
    }
  }
  *out = cached;
  return cached.available;
}

static int proton_linux_active_browser_x11(proton_engine_window_t **out_window,
                                           Display **out_display,
                                           Window *out_top_xid,
                                           Window *out_host_xid,
                                           Window *out_browser_xid) {
  proton_engine_window_t *window = proton_engine_windows_head();
  if (window == NULL || window->headless || window->window == NULL ||
      window->browser_host == NULL) {
    return 0;
  }
  cef_browser_t *browser = proton_engine_window_browser(window);
  if (browser == NULL) {
    return 0;
  }
  GdkWindow *top_gdk = gtk_widget_get_window(window->window);
  GdkWindow *host_gdk = gtk_widget_get_window(window->browser_host);
  if (top_gdk == NULL || host_gdk == NULL || !GDK_IS_X11_WINDOW(top_gdk) ||
      !GDK_IS_X11_WINDOW(host_gdk)) {
    return 0;
  }
  Display *display = GDK_WINDOW_XDISPLAY(top_gdk);
  if (display == NULL) {
    return 0;
  }
  cef_browser_host_t *host = browser->get_host(browser);
  if (host == NULL) {
    return 0;
  }
  Window browser_xid = (Window)host->get_window_handle(host);
  host->base.release(&host->base);
  if (browser_xid == None) {
    return 0;
  }
  if (out_window != NULL) *out_window = window;
  if (out_display != NULL) *out_display = display;
  if (out_top_xid != NULL) *out_top_xid = GDK_WINDOW_XID(top_gdk);
  if (out_host_xid != NULL) *out_host_xid = GDK_WINDOW_XID(host_gdk);
  if (out_browser_xid != NULL) *out_browser_xid = browser_xid;
  return 1;
}

int32_t proton_test_linux_browser_ready(void) {
  proton_engine_window_t *window = NULL;
  Display *display = NULL;
  Window top_xid = None;
  Window host_xid = None;
  Window browser_xid = None;
  if (!proton_linux_active_browser_x11(&window, &display, &top_xid, &host_xid,
                                       &browser_xid)) {
    return 0;
  }
  GdkDisplay *gdk_display = gdk_x11_lookup_xdisplay(display);
  if (gdk_display != NULL) {
    gdk_x11_display_error_trap_push(gdk_display);
  }
  XWindowAttributes host_attrs = {0};
  XWindowAttributes browser_attrs = {0};
  int ready = XGetWindowAttributes(display, host_xid, &host_attrs) &&
              XGetWindowAttributes(display, browser_xid, &browser_attrs) &&
              host_attrs.map_state == IsViewable &&
              browser_attrs.map_state == IsViewable && host_attrs.width > 0 &&
              host_attrs.height > 0 && browser_attrs.width > 0 &&
              browser_attrs.height > 0;
  if (gdk_display != NULL) {
    XSync(display, False);
    if (gdk_x11_display_error_trap_pop(gdk_display) != 0) {
      ready = 0;
    }
  }
  return ready;
}

typedef struct {
  int command_count;
  char last_command[64];
} linux_menu_test_sink_t;

static bool linux_menu_test_event_sink(void *user_data, proton_event_t *event) {
  linux_menu_test_sink_t *sink = (linux_menu_test_sink_t *)user_data;
  if (sink != NULL && event != NULL &&
      event->kind == PROTON_EVENT_MENU_COMMAND && event->command_id != NULL) {
    sink->command_count++;
    snprintf(sink->last_command, sizeof(sink->last_command), "%s",
             event->command_id);
  }
  proton_event_destroy(event);
  return true;
}

int32_t proton_test_linux_menu_accelerators_and_edit_routing(void) {
  int result = 0;
  char error[256] = {0};
  proton_engine_runtime_t runtime = {0};
  proton_engine_window_t window = {0};
  proton_engine_view_t view = {0};
  proton_browser_registry_t *registry = NULL;
  GdkDisplay *gdk_display = NULL;
  Display *display = NULL;
  linux_menu_test_sink_t sink = {0};
  int sink_bound = 0;

  CHECK(proton_engine_ensure_gtk(error, sizeof(error)));
  registry = proton_browser_registry_create(NULL, NULL);
  CHECK(registry != NULL);

  window.runtime = &runtime;
  window.enabled = 1;
  window.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  window.root_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  window.browser_host = gtk_drawing_area_new();
  CHECK(window.window != NULL && window.root_box != NULL &&
        window.browser_host != NULL);
  gtk_container_add(GTK_CONTAINER(window.window), window.root_box);
  gtk_box_pack_start(GTK_BOX(window.root_box), window.browser_host, TRUE, TRUE,
                     0);
  gtk_widget_realize(window.window);
  gtk_widget_realize(window.browser_host);
  gtk_widget_show_all(window.window);

  GdkWindow *top_gdk_window = gtk_widget_get_window(window.window);
  CHECK(top_gdk_window != NULL && GDK_IS_X11_WINDOW(top_gdk_window));
  gdk_display = gdk_window_get_display(top_gdk_window);
  display = GDK_WINDOW_XDISPLAY(top_gdk_window);
  CHECK(gdk_display != NULL && display != NULL);
  linux_focus_test_pump(gdk_display, display);

  proton_menu_item_t items[] = {
      {.kind = PROTON_MENU_ITEM_COMMAND,
       .id = "state.zoom_in",
       .label = "Zoom In",
       .key = "plus",
       .enabled = 1,
       .visible = 1},
      {.kind = PROTON_MENU_ITEM_ROLE,
       .label = "Undo",
       .key = "z",
       .role = "undo",
       .enabled = 1,
       .visible = 1},
      {.kind = PROTON_MENU_ITEM_ROLE,
       .label = "Redo",
       .key = "Z",
       .role = "redo",
       .enabled = 1,
       .visible = 1},
      {.kind = PROTON_MENU_ITEM_ROLE,
       .label = "Paste",
       .key = "v",
       .role = "paste",
       .enabled = 1,
       .visible = 1},
  };
  proton_menu_t menu = {
      .label = "Edit",
      .role = PROTON_MENU_ROLE_EDIT,
      .items = items,
      .item_count = sizeof(items) / sizeof(items[0]),
  };
  proton_menu_bar_t menu_bar = {
      .menus = &menu,
      .menu_count = 1,
  };
  CHECK(proton_engine_window_install_menu(&window, &menu_bar, error,
                                          sizeof(error)) == PROTON_OK);
  linux_focus_test_pump(gdk_display, display);

  window.views = &view;
  view.window = &window;
  view.display = display;
  view.xwindow = (cef_window_handle_t)GDK_WINDOW_XID(top_gdk_window);
  view.native_id = 77;
  view.visible = 1;
  window.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_MAIN, &window, NULL);
  view.browser_lifecycle = proton_browser_lifecycle_create(
      registry, PROTON_BROWSER_ROLE_VIEW, &view, NULL);
  CHECK(window.browser_lifecycle != NULL && view.browser_lifecycle != NULL);

  linux_focus_test_browser_t main_browser;
  linux_focus_test_browser_t view_browser;
  proton_engine_client_t main_client;
  proton_engine_client_t view_client;
  linux_focus_test_init(&main_browser, 10, display, None, &main_client,
                        window.browser_lifecycle);
  linux_focus_test_init(&view_browser, 20, display, None, &view_client,
                        view.browser_lifecycle);
  proton_browser_lifecycle_on_after_created(window.browser_lifecycle,
                                            &main_browser.browser);
  proton_browser_lifecycle_on_after_created(view.browser_lifecycle,
                                            &view_browser.browser);

  proton_event_bind_sink(linux_menu_test_event_sink, &sink);
  sink_bound = 1;

  KeyCode equal_code = XKeysymToKeycode(display, XK_equal);
  KeyCode z_code = XKeysymToKeycode(display, XK_z);
  KeyCode v_code = XKeysymToKeycode(display, XK_v);
  CHECK(equal_code != 0 && z_code != 0 && v_code != 0);

  // On a US layout, Ctrl+Shift+= produces '+' with Shift consumed and must
  // match <Primary>plus.
  cef_key_event_t plus_event = {0};
  plus_event.size = sizeof(plus_event);
  plus_event.type = KEYEVENT_RAWKEYDOWN;
  plus_event.native_key_code = (int)equal_code;
  plus_event.modifiers = EVENTFLAG_CONTROL_DOWN | EVENTFLAG_SHIFT_DOWN;
  plus_event.unmodified_character = '+';
  CHECK(proton_engine_window_activate_menu_key(
            &window, &main_browser.browser, &plus_event) == 1);
  CHECK(sink.command_count == 1);
  CHECK(strcmp(sink.last_command, "state.zoom_in") == 0);

  // Ctrl+Shift+Z must preserve Shift and match Redo, not Undo.
  cef_key_event_t redo_event = {0};
  redo_event.size = sizeof(redo_event);
  redo_event.type = KEYEVENT_RAWKEYDOWN;
  redo_event.native_key_code = (int)z_code;
  redo_event.modifiers = EVENTFLAG_CONTROL_DOWN | EVENTFLAG_SHIFT_DOWN;
  redo_event.unmodified_character = 'Z';
  CHECK(proton_engine_window_activate_menu_key(
            &window, &main_browser.browser, &redo_event) == 1);
  CHECK(main_browser.frame.redo_calls == 1);
  CHECK(main_browser.frame.undo_calls == 0);
  CHECK(view_browser.frame.redo_calls == 0);

  // Ctrl+Z without Shift must match Undo, not Redo.
  cef_key_event_t undo_event = {0};
  undo_event.size = sizeof(undo_event);
  undo_event.type = KEYEVENT_RAWKEYDOWN;
  undo_event.native_key_code = (int)z_code;
  undo_event.modifiers = EVENTFLAG_CONTROL_DOWN;
  undo_event.unmodified_character = 'z';
  CHECK(proton_engine_window_activate_menu_key(
            &window, &main_browser.browser, &undo_event) == 1);
  CHECK(main_browser.frame.undo_calls == 1);
  CHECK(main_browser.frame.redo_calls == 1);

  // Ctrl+V originating from a child view must paste only in that child view.
  cef_key_event_t paste_event = {0};
  paste_event.size = sizeof(paste_event);
  paste_event.type = KEYEVENT_RAWKEYDOWN;
  paste_event.native_key_code = (int)v_code;
  paste_event.modifiers = EVENTFLAG_CONTROL_DOWN;
  paste_event.unmodified_character = 'v';
  CHECK(proton_engine_window_activate_menu_key(
            &window, &view_browser.browser, &paste_event) == 1);
  CHECK(view_browser.frame.paste_calls == 1);
  CHECK(main_browser.frame.paste_calls == 0);

  // Ctrl+Shift+Z originating from a child view routes Redo to that child view.
  CHECK(proton_engine_window_activate_menu_key(
            &window, &view_browser.browser, &redo_event) == 1);
  CHECK(view_browser.frame.redo_calls == 1);
  CHECK(main_browser.frame.redo_calls == 1);

  // Ctrl+V originating from the main browser still pastes in the main browser.
  CHECK(proton_engine_window_activate_menu_key(
            &window, &main_browser.browser, &paste_event) == 1);
  CHECK(main_browser.frame.paste_calls == 1);
  CHECK(view_browser.frame.paste_calls == 1);

  CHECK(window.menu_action_browser == NULL);
  CHECK(main_browser.frame.acquired == main_browser.frame.released);
  CHECK(view_browser.frame.acquired == view_browser.frame.released);

cleanup:
  if (sink_bound) {
    proton_event_unbind_sink(&sink);
  }
  if (window.menu_accel_group != NULL) {
    g_object_unref(window.menu_accel_group);
    window.menu_accel_group = NULL;
  }
  if (window.window != NULL) {
    gtk_widget_destroy(window.window);
    linux_focus_test_pump(gdk_display, display);
  }
  proton_browser_registry_destroy(registry);
  return result;
}

int32_t proton_test_linux_first_view_ready(void) {
  proton_engine_window_t *window = NULL;
  Display *display = NULL;
  if (!proton_linux_active_browser_x11(&window, &display, NULL, NULL, NULL)) {
    return 0;
  }
  proton_engine_view_t *view = window->views;
  if (view == NULL || view->closed || view->xwindow == 0) {
    return 0;
  }
  GdkDisplay *gdk_display = gdk_x11_lookup_xdisplay(display);
  if (gdk_display != NULL) {
    gdk_x11_display_error_trap_push(gdk_display);
  }
  XWindowAttributes view_attrs = {0};
  int ready = XGetWindowAttributes(display, (Window)view->xwindow, &view_attrs) &&
              view_attrs.map_state == IsViewable && view_attrs.width > 0 &&
              view_attrs.height > 0;
  if (gdk_display != NULL) {
    XSync(display, False);
    if (gdk_x11_display_error_trap_pop(gdk_display) != 0) {
      ready = 0;
    }
  }
  return ready;
}

int32_t proton_test_linux_hover_host_point(int32_t x, int32_t y) {
  int result = 0;
  Display *display = NULL;
  Window host_xid = None;
  CHECK(proton_linux_active_browser_x11(NULL, &display, NULL, &host_xid, NULL));
  proton_linux_xtest_api_t xtest = {0};
  CHECK(proton_linux_load_xtest(display, &xtest));
  XWindowAttributes host_attrs = {0};
  CHECK(XGetWindowAttributes(display, host_xid, &host_attrs));
  CHECK(host_attrs.width > 0 && host_attrs.height > 0);
  CHECK(x >= 0 && x < host_attrs.width && y >= 0 && y < host_attrs.height);
  int root_x = 0;
  int root_y = 0;
  Window child = None;
  CHECK(XTranslateCoordinates(display, host_xid, DefaultRootWindow(display), x,
                              y, &root_x, &root_y, &child));
  CHECK(xtest.fake_motion_event(display, DefaultScreen(display), root_x, root_y,
                                CurrentTime));
  XSync(display, False);
cleanup:
  return result;
}

int32_t proton_test_linux_click_host_point(int32_t x, int32_t y) {
  int result = 0;
  Display *display = NULL;
  Window host_xid = None;
  CHECK(proton_linux_active_browser_x11(NULL, &display, NULL, &host_xid, NULL));
  proton_linux_xtest_api_t xtest = {0};
  CHECK(proton_linux_load_xtest(display, &xtest));
  XWindowAttributes host_attrs = {0};
  CHECK(XGetWindowAttributes(display, host_xid, &host_attrs));
  CHECK(host_attrs.width > 0 && host_attrs.height > 0);
  CHECK(x >= 0 && x < host_attrs.width && y >= 0 && y < host_attrs.height);
  int root_x = 0;
  int root_y = 0;
  Window child = None;
  CHECK(XTranslateCoordinates(display, host_xid, DefaultRootWindow(display), x,
                              y, &root_x, &root_y, &child));
  CHECK(xtest.fake_motion_event(display, DefaultScreen(display), root_x, root_y,
                                CurrentTime));
  XSync(display, False);
  g_usleep(20000);
  CHECK(xtest.fake_button_event(display, 1, True, CurrentTime));
  XSync(display, False);
  g_usleep(20000);
  CHECK(xtest.fake_button_event(display, 1, False, CurrentTime));
  XSync(display, False);
cleanup:
  return result;
}

int32_t proton_test_linux_refocus_frame(void) {
  int result = 0;
  Display *display = NULL;
  Window top_xid = None;
  CHECK(proton_linux_active_browser_x11(NULL, &display, &top_xid, NULL, NULL));
  XSetInputFocus(display, top_xid, RevertToParent, CurrentTime);
  XSync(display, False);
cleanup:
  return result;
}

void proton_test_linux_log_focus_state(void) {
  proton_engine_window_t *window = NULL;
  Display *display = NULL;
  Window top_xid = None;
  Window host_xid = None;
  Window browser_xid = None;
  if (!proton_linux_active_browser_x11(&window, &display, &top_xid, &host_xid,
                                       &browser_xid)) {
    fprintf(stderr, "linux focus debug: active browser unavailable\n");
    return;
  }
  Window focused = None;
  int revert_to = RevertToNone;
  XGetInputFocus(display, &focused, &revert_to);
  Window view_xid =
      window->views != NULL ? (Window)window->views->xwindow : None;
  XWindowAttributes top_a = {0};
  XWindowAttributes host_a = {0};
  XWindowAttributes main_a = {0};
  XGetWindowAttributes(display, top_xid, &top_a);
  XGetWindowAttributes(display, host_xid, &host_a);
  XGetWindowAttributes(display, browser_xid, &main_a);
  Window qroot = None;
  Window qchild = None;
  int rx = 0, ry = 0, wx = 0, wy = 0;
  unsigned int mask = 0;
  XQueryPointer(display, DefaultRootWindow(display), &qroot, &qchild, &rx, &ry,
                &wx, &wy, &mask);
  Window deep_win = DefaultRootWindow(display);
  int dx = rx;
  int dy = ry;
  for (int depth = 0; depth < 16; depth++) {
    Window next_child = None;
    int nx = 0;
    int ny = 0;
    if (!XTranslateCoordinates(display, deep_win, deep_win, dx, dy, &nx, &ny,
                               &next_child) ||
        next_child == None) {
      break;
    }
    Window unused_child = None;
    if (!XTranslateCoordinates(display, deep_win, next_child, dx, dy, &nx, &ny,
                               &unused_child)) {
      break;
    }
    deep_win = next_child;
    dx = nx;
    dy = ny;
  }
  const int gtk_active =
      window->window != NULL ? gtk_window_is_active(GTK_WINDOW(window->window))
                             : 0;
  fprintf(stderr,
          "linux focus debug: focused=0x%lx revert=%d gtk_active=%d "
          "top=0x%lx(%d,%d,%dx%d) host=0x%lx(%d,%d,%dx%d) "
          "main=0x%lx(%d,%d,%dx%d) view=0x%lx focused_view_id=%llu "
          "ptr=(%d,%d,child=0x%lx,deep=0x%lx) filter=%d\n",
          (unsigned long)focused, revert_to, gtk_active, (unsigned long)top_xid,
          top_a.x, top_a.y, top_a.width, top_a.height, (unsigned long)host_xid,
          host_a.x, host_a.y, host_a.width, host_a.height,
          (unsigned long)browser_xid, main_a.x, main_a.y, main_a.width,
          main_a.height, (unsigned long)view_xid,
          (unsigned long long)window->focused_view_id, rx, ry,
          (unsigned long)qchild, (unsigned long)deep_win,
          window->focus_filter_installed);
  fflush(stderr);
}

int32_t proton_test_linux_first_view_has_x11_focus(void) {
  proton_engine_window_t *window = NULL;
  Display *display = NULL;
  if (!proton_linux_active_browser_x11(&window, &display, NULL, NULL, NULL)) {
    return 0;
  }
  proton_engine_view_t *view = window->views;
  if (view == NULL || view->closed || view->xwindow == 0) {
    return 0;
  }
  return proton_engine_x11_window_is_focused(display, (Window)view->xwindow);
}

int32_t proton_test_linux_browser_has_x11_focus(void) {
  Display *display = NULL;
  Window browser_xid = None;
  if (!proton_linux_active_browser_x11(NULL, &display, NULL, NULL,
                                       &browser_xid)) {
    return 0;
  }
  return proton_engine_x11_window_is_focused(display, browser_xid);
}

int32_t proton_test_linux_send_key(int32_t keysym, int32_t modifiers) {
  int result = 0;
  Display *display = NULL;
  CHECK(proton_linux_active_browser_x11(NULL, &display, NULL, NULL, NULL));
  proton_linux_xtest_api_t xtest = {0};
  CHECK(proton_linux_load_xtest(display, &xtest));
  KeyCode key_code = XKeysymToKeycode(display, (KeySym)keysym);
  CHECK(key_code != 0);
  KeyCode ctrl_code = 0;
  KeyCode shift_code = 0;
  if ((modifiers & 1) != 0) {
    ctrl_code = XKeysymToKeycode(display, XK_Control_L);
    CHECK(ctrl_code != 0);
    CHECK(xtest.fake_key_event(display, ctrl_code, True, CurrentTime));
  }
  if ((modifiers & 2) != 0) {
    shift_code = XKeysymToKeycode(display, XK_Shift_L);
    CHECK(shift_code != 0);
    CHECK(xtest.fake_key_event(display, shift_code, True, CurrentTime));
  }
  CHECK(xtest.fake_key_event(display, key_code, True, CurrentTime));
  CHECK(xtest.fake_key_event(display, key_code, False, CurrentTime));
  if ((modifiers & 2) != 0) {
    CHECK(xtest.fake_key_event(display, shift_code, False, CurrentTime));
  }
  if ((modifiers & 1) != 0) {
    CHECK(xtest.fake_key_event(display, ctrl_code, False, CurrentTime));
  }
  XSync(display, False);
cleanup:
  return result;
}

#else

#include <stdint.h>

int32_t proton_test_linux_platform_supported(void) { return 0; }
int32_t proton_test_linux_xtest_enabled(void) { return 0; }
int32_t proton_test_linux_window_browser_focus(void) { return 0; }
int32_t proton_test_linux_menu_accelerators_and_edit_routing(void) { return 0; }
int32_t proton_test_linux_browser_ready(void) { return 0; }
int32_t proton_test_linux_first_view_ready(void) { return 0; }
int32_t proton_test_linux_hover_host_point(int32_t x, int32_t y) {
  (void)x;
  (void)y;
  return 0;
}
int32_t proton_test_linux_click_host_point(int32_t x, int32_t y) {
  (void)x;
  (void)y;
  return 0;
}
int32_t proton_test_linux_refocus_frame(void) { return 0; }
void proton_test_linux_log_focus_state(void) {}
int32_t proton_test_linux_browser_has_x11_focus(void) { return 0; }
int32_t proton_test_linux_first_view_has_x11_focus(void) { return 0; }
int32_t proton_test_linux_send_key(int32_t keysym, int32_t modifiers) {
  (void)keysym;
  (void)modifiers;
  return 0;
}

#endif
