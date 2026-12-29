#include <stdint.h>
#include <stdlib.h>

#if defined(_WIN32)
#include "../../src/engine/cef_win/win_internal.h"
#elif defined(__linux__)
#include "../../src/engine/cef_linux/linux_internal.h"
#endif

int32_t proton_test_shortcuts_enabled(void) {
#if defined(_WIN32)
  return 1;
#elif defined(__linux__)
  const char *flag = getenv("PROTON_RUN_LINUX_XTEST_TESTS");
  return flag && flag[0] == '1' && !flag[1];
#else
  return 0;
#endif
}

#if defined(_WIN32) || defined(__linux__)
static int uses_alloy(cef_browser_t *browser) {
  if (!browser) return 0;
  cef_browser_host_t *host = browser->get_host(browser);
  if (!host) return 0;
  int alloy = host->get_runtime_style(host) == CEF_RUNTIME_STYLE_ALLOY;
  host->base.release(&host->base);
  return alloy;
}
#endif

// Headless browsers always use Alloy and cannot detect this regression.
int32_t proton_test_windowed_shortcut_style(void) {
#if defined(_WIN32) || defined(__linux__)
  proton_engine_window_t *window = proton_engine_windows_head();
  if (!window || window->headless || !window->views) return __LINE__;
  if (!uses_alloy(proton_engine_window_browser(window))) return __LINE__;
  if (!uses_alloy(proton_engine_view_browser(window->views))) return __LINE__;
  return 0;
#else
  return -1;
#endif
}
