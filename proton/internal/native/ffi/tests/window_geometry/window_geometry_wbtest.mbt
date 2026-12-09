///|
#cfg(platform="windows")
extern "C" fn view_bounds_test() -> Int32 = "proton_test_view_native_bounds"

///|
#cfg(platform="windows")
test "child view bounds use logical pixels on creation and relayout" {
  assert_eq(view_bounds_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn view_caption_test() -> Int32 = "proton_test_view_caption_clip"

///|
#cfg(platform="windows")
test "offset views preserve caption buttons after moving and resizing" {
  assert_eq(view_caption_test(), 0)
}

///|
test "geometry fixture links the native runtime" {
  @ffi.link_runtime()
}

///|
#cfg(platform="windows")
extern "C" fn conversion_test() -> Int32 = "proton_test_window_dpi_conversion"

///|
#cfg(platform="windows")
extern "C" fn placement_test() -> Int32 = "proton_test_window_initial_placement"

///|
#cfg(platform="windows")
extern "C" fn tracking_size_test() -> Int32 = "proton_test_window_tracking_sizes"

///|
#cfg(platform="windows")
extern "C" fn native_size_test(overlay : Int32) -> Int32 = "proton_test_window_native_sizes"

///|
#cfg(platform="windows")
extern "C" fn dpi_change_test() -> Int32 = "proton_test_window_dpi_change"

///|
#cfg(platform="windows")
test "Windows sizes round trip at 100, 150, and 250 percent" {
  assert_eq(conversion_test(), 0)
}

///|
#cfg(platform="windows")
test "initial placement fits the work area and respects explicit size hints" {
  assert_eq(placement_test(), 0)
}

///|
#cfg(platform="windows")
test "tracking sizes scale fixed, minimum, and maximum hints" {
  assert_eq(tracking_size_test(), 0)
}

///|
#cfg(platform="windows")
test "native window frame and content sizes use logical pixels" {
  assert_eq(native_size_test(0), 0)
}

///|
#cfg(platform="windows")
test "overlay content sizing measures the actual non-client area" {
  assert_eq(native_size_test(1), 0)
}

///|
#cfg(platform="windows")
test "a DPI change adopts the suggested frame without rescaling it" {
  assert_eq(dpi_change_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn titlebar_native_hit_test() -> Int32 = "proton_test_titlebar_native_hit_test"

///|
#cfg(platform="windows")
test "overlay hit testing keeps the whole sidebar button clickable" {
  assert_eq(titlebar_native_hit_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn titlebar_dpi_regions_test() -> Int32 = "proton_test_titlebar_dpi_regions"

///|
#cfg(platform="windows")
test "titlebar button pixels and edges respect 100 through 250 percent DPI" {
  assert_eq(titlebar_dpi_regions_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn custom_titlebar_dpi_test() -> Int32 = "proton_test_custom_titlebar_dpi"

///|
#cfg(platform="windows")
test "custom titlebar geometry scales both axes at 100, 150, and 250 percent" {
  assert_eq(custom_titlebar_dpi_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn custom_titlebar_test() -> Int32 = "proton_test_custom_titlebar_overlay"

///|
#cfg(platform="windows")
test "custom titlebar height drives hit testing and child clipping" {
  assert_eq(custom_titlebar_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn titlebar_close_interception_test() -> Int32 = "proton_test_custom_titlebar_close_interception"

///|
#cfg(platform="windows")
test "custom titlebar close respects both denial and approval" {
  assert_eq(titlebar_close_interception_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn closed_modal_collection_test() -> Int32 = "proton_test_closed_modal_window_collection"

///|
#cfg(platform="windows")
test "closed modal records survive collection until native destruction" {
  assert_eq(closed_modal_collection_test(), 0)
}

///|
#cfg(platform="windows")
extern "C" fn browser_focus_test() -> Int32 = "proton_test_window_browser_focus"

///|
#cfg(platform="windows")
test "frame focus reaches CEF and restores the previously focused view" {
  assert_eq(browser_focus_test(), 0)
}

///|
#cfg(platform="linux")
extern "C" fn linux_browser_focus_test() -> Int32 = "proton_test_linux_window_browser_focus"

///|
#cfg(platform="linux")
test "Linux frame focus reaches CEF and restores the previously focused view" {
  assert_eq(linux_browser_focus_test(), 0)
}

///|
#cfg(platform="linux")
extern "C" fn linux_browser_ready() -> Bool = "proton_test_linux_browser_ready"

///|
#cfg(platform="linux")
extern "C" fn linux_click_browser_center() -> Int32 = "proton_test_linux_click_browser_center"

///|
#cfg(platform="linux")
extern "C" fn linux_refocus_frame() -> Int32 = "proton_test_linux_refocus_frame"

///|
#cfg(platform="linux")
extern "C" fn linux_browser_has_x11_focus() -> Bool = "proton_test_linux_browser_has_x11_focus"

///|
#cfg(platform="linux")
extern "C" fn linux_send_key(keysym : Int32, control : Int32) -> Int32 = "proton_test_linux_send_key"

///|
#cfg(platform="linux")
async test "Linux CEF input survives repeated frame refocus and preserves menu shortcuts" {
  let page =
    #|<!doctype html>
    #|<style>
    #|html, body { margin: 0; width: 100%; height: 100%; overflow: hidden; }
    #|input { position: fixed; inset: 0; width: 100%; height: 100%; border: 0; }
    #|</style>
    #|<input id="editor" type="text">
    #|<script>
    #|  const input = document.getElementById('editor');
    #|  let focused = 0;
    #|  let menuHits = 0;
    #|  function sync() {
    #|    document.title = `f=${focused};v=${input.value};m=${menuHits}`;
    #|  }
    #|  input.addEventListener('focus', () => { focused = 1; sync(); });
    #|  input.addEventListener('input', () => { sync(); });
    #|  window.__MoonBit__.events.on('menu.command', (event) => {
    #|    if (event.payload && event.payload.command_id === 'state.enabled') {
    #|      menuHits += 1;
    #|      sync();
    #|    }
    #|  });
    #|  sync();
    #|</script>
  let app = @proton.App(
      @proton.WindowConfig(
        "Linux focus and menu test",
        Html(page),
        width=400,
        height=300,
      ),
    )
    ..identifier("dev.proton.test-linux-focus-menu")
    ..menu(
      @proton.MenuBar(menus=[
        @proton.Menu("State", items=[
          @proton.MenuItem::command("state.enabled", "Toggle", key="e"),
        ]),
      ]),
    )
  let loaded = Ref(false)
  let title_state = Ref("")
  let failure = Ref("")
  app.on_web_contents_event(fn(_contents, event) noraise {
    match event {
      DidFinishLoad => loaded.val = true
      TitleUpdated(title~) => title_state.val = title
      _ => ()
    }
  })
  app.setup_window(context => {
    ignore(
      context
      .task_group()
      .spawn(no_wait=true, () => {
        defer (context.handle().close() catch { _ => () })
        for i = 0
            i < 400 &&
           (
             !loaded.val ||
             !title_state.val.has_prefix("f=") ||
             !linux_browser_ready()
           )
            i = i + 1 {
          @async.sleep(25)
        }
        if !loaded.val ||
          !title_state.val.has_prefix("f=") ||
          !linux_browser_ready() {
          failure.val = "browser or page did not become ready: \{title_state.val}"
          return
        }
        let click_rc = linux_click_browser_center()
        if click_rc != 0 {
          failure.val = "click failed at line \{click_rc}"
          return
        }
        for i = 0; i < 200 && !title_state.val.has_prefix("f=1;"); i = i + 1 {
          @async.sleep(25)
        }
        if !title_state.val.has_prefix("f=1;") {
          failure.val = "input did not gain focus after click: \{title_state.val}"
          return
        }
        let refocus1 = linux_refocus_frame()
        if refocus1 != 0 {
          failure.val = "first frame refocus failed at line \{refocus1}"
          return
        }
        for i = 0; i < 200 && !linux_browser_has_x11_focus(); i = i + 1 {
          @async.sleep(25)
        }
        if !linux_browser_has_x11_focus() {
          failure.val = "browser did not recover X11 focus after first frame refocus"
          return
        }
        @async.sleep(50)
        let key1 = linux_send_key(97, 0)
        if key1 != 0 {
          failure.val = "first keystroke failed at line \{key1}"
          return
        }
        for i = 0; i < 200 && title_state.val != "f=1;v=a;m=0"; i = i + 1 {
          @async.sleep(25)
        }
        if title_state.val != "f=1;v=a;m=0" {
          failure.val = "first keystroke did not reach input: \{title_state.val}"
          return
        }
        let refocus2 = linux_refocus_frame()
        if refocus2 != 0 {
          failure.val = "second frame refocus failed at line \{refocus2}"
          return
        }
        for i = 0; i < 200 && !linux_browser_has_x11_focus(); i = i + 1 {
          @async.sleep(25)
        }
        if !linux_browser_has_x11_focus() {
          failure.val = "browser did not recover X11 focus after second frame refocus"
          return
        }
        @async.sleep(50)
        let key2 = linux_send_key(98, 0)
        if key2 != 0 {
          failure.val = "second keystroke failed at line \{key2}"
          return
        }
        for i = 0; i < 200 && title_state.val != "f=1;v=ab;m=0"; i = i + 1 {
          @async.sleep(25)
        }
        if title_state.val != "f=1;v=ab;m=0" {
          failure.val = "second keystroke did not reach input: \{title_state.val}"
          return
        }
        let shortcut_rc = linux_send_key(101, 1)
        if shortcut_rc != 0 {
          failure.val = "Ctrl+E shortcut failed at line \{shortcut_rc}"
          return
        }
        for i = 0; i < 200 && title_state.val != "f=1;v=ab;m=1"; i = i + 1 {
          @async.sleep(25)
        }
        if title_state.val != "f=1;v=ab;m=1" {
          failure.val = "Ctrl+E did not invoke state.enabled once: \{title_state.val}"
          return
        }
        let key3 = linux_send_key(99, 0)
        if key3 != 0 {
          failure.val = "third keystroke failed at line \{key3}"
          return
        }
        for i = 0; i < 200 && title_state.val != "f=1;v=abc;m=1"; i = i + 1 {
          @async.sleep(25)
        }
        if title_state.val != "f=1;v=abc;m=1" {
          failure.val = "post-shortcut state mismatch: \{title_state.val}"
          return
        }
      }),
    )
  })
  app.run()
  assert_eq(failure.val, "")
  assert_eq(title_state.val, "f=1;v=abc;m=1")
}

///|
#cfg(platform="windows")
extern "C" fn modal_resize_test() -> Int32 = "proton_test_window_modal_resize"

///|
#cfg(platform="windows")
extern "C" fn modal_resize_page_visible() -> Bool = "proton_test_modal_resize_page_visible"

///|
#cfg(platform="windows")
async test "an overlay browser paints the exposed area before modal resize ends" {
  let page =
    #|<!doctype html><style>
    #|html { background: rgb(24,64,128) }
    #|@media (min-width: 450px) { html { background: rgb(32,160,80) } }
    #|</style>
  let app = @proton.App(
    @proton.WindowConfig(
      "Modal resize test",
      Html(page),
      width=320,
      height=240,
      titlebar_style=Overlay,
    ),
  )..identifier("dev.proton.test-modal-resize")
  let result = Ref(-1)
  app.setup_window(context => {
    ignore(
      context
      .task_group()
      .spawn(no_wait=true, () => {
        for i = 0; i < 200 && !modal_resize_page_visible(); i = i + 1 {
          @async.sleep(25)
        }
        if modal_resize_page_visible() {
          result.val = modal_resize_test()
        }
        context.handle().close()
      }),
    )
  })
  app.run()
  assert_true(result.val != -1, msg="initial browser frame was not visible")
  assert_eq(result.val, 0)
}
