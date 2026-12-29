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
#cfg(not(platform="windows"))
extern "C" fn linux_platform_supported() -> Bool = "proton_test_linux_platform_supported"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_xtest_enabled() -> Bool = "proton_test_linux_xtest_enabled"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_browser_focus_test() -> Int32 = "proton_test_linux_window_browser_focus"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_menu_accel_and_edit_routing_test() -> Int32 = "proton_test_linux_menu_accelerators_and_edit_routing"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_browser_ready() -> Bool = "proton_test_linux_browser_ready"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_first_view_ready() -> Bool = "proton_test_linux_first_view_ready"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_hover_host_point(x : Int32, y : Int32) -> Int32 = "proton_test_linux_hover_host_point"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_click_host_point(x : Int32, y : Int32) -> Int32 = "proton_test_linux_click_host_point"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_refocus_frame() -> Int32 = "proton_test_linux_refocus_frame"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_browser_has_x11_focus() -> Bool = "proton_test_linux_browser_has_x11_focus"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_first_view_has_x11_focus() -> Bool = "proton_test_linux_first_view_has_x11_focus"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_log_focus_state() -> Unit = "proton_test_linux_log_focus_state"

///|
#cfg(not(platform="windows"))
extern "C" fn linux_send_key(keysym : Int32, modifiers : Int32) -> Int32 = "proton_test_linux_send_key"

///|
// Keep the real-CEF test before GTK-only unit tests so CEF initializes before
// GTK starts process-global threads, and run a single CEF session per process.
// Gate XTest pointer/keyboard/clipboard injection behind an opt-in env var so
// ordinary local desktop `moon test` runs stay non-intrusive while CI enables
// it inside its dedicated Xvfb display.
#cfg(not(platform="windows"))
async test "Linux CEF input survives repeated refocus, menu shortcuts, and child view paste" {
  if !linux_platform_supported() || !linux_xtest_enabled() {
    return
  }
  let main_page =
    #|<!doctype html>
    #|<style>
    #|html, body { margin: 0; width: 100%; height: 100%; overflow: hidden; }
    #|input { position: fixed; left: 0; top: 0; width: 240px; height: 100%; border: 0; }
    #|</style>
    #|<input id="editor" type="text" placeholder="main">
    #|<script>
    #|  const input = document.getElementById('editor');
    #|  let focused = 0;
    #|  let hovered = 0;
    #|  let fcp = 0;
    #|  let pdowns = 0;
    #|  let downs = 0;
    #|  let enabledHits = 0;
    #|  let zoomHits = 0;
    #|  let copies = 0;
    #|  let pastes = 0;
    #|  function sync() {
    #|    document.title = focused
    #|      ? `f=${focused};v=${input.value};e=${enabledHits};z=${zoomHits};c=${copies};p=${pastes}`
    #|      : `f=0;h=${hovered};d=${downs};pd=${pdowns};fcp=${fcp};v=${input.value}`;
    #|  }
    #|  input.addEventListener('mousemove', () => {
    #|    if (!hovered) {
    #|      hovered = 1;
    #|      sync();
    #|    }
    #|  });
    #|  window.addEventListener('pointerdown', () => { pdowns += 1; sync(); });
    #|  window.addEventListener('mousedown', () => { downs += 1; sync(); });
    #|  input.addEventListener('focus', () => { focused = 1; sync(); });
    #|  input.addEventListener('input', () => { sync(); });
    #|  input.addEventListener('copy', () => { copies += 1; sync(); });
    #|  input.addEventListener('paste', () => { pastes += 1; sync(); });
    #|  window.__MoonBit__.app.on('menu.command', (event) => {
    #|    if (event.payload && event.payload.command_id === 'state.enabled') {
    #|      enabledHits += 1;
    #|      sync();
    #|    } else if (event.payload && event.payload.command_id === 'state.zoom_in') {
    #|      zoomHits += 1;
    #|      sync();
    #|    }
    #|  });
    #|  let readySent = false;
    #|  function markReady() {
    #|    if (readySent) return;
    #|    readySent = true;
    #|    requestAnimationFrame(() => requestAnimationFrame(sync));
    #|  }
    #|  if (performance.getEntriesByName('first-contentful-paint').length > 0) {
    #|    fcp = 1;
    #|    markReady();
    #|  } else {
    #|    try {
    #|      const po = new PerformanceObserver((list) => {
    #|        for (const entry of list.getEntries()) {
    #|          if (entry.name === 'first-contentful-paint') {
    #|            fcp = 1;
    #|            po.disconnect();
    #|            markReady();
    #|            return;
    #|          }
    #|        }
    #|      });
    #|      po.observe({ type: 'paint', buffered: true });
    #|    } catch (_) {
    #|      markReady();
    #|    }
    #|    setTimeout(markReady, 1000);
    #|  }
    #|</script>
  let child_page =
    #|data:text/html,<!doctype html><style>html,body{margin:0;width:250px;height:240px;overflow:hidden}input{position:fixed;inset:0;width:250px;height:240px;border:0}</style><input id='child' type='text' placeholder='child'><script>const input=document.getElementById('child');let focused=0;let hovered=0;let downs=0;let pastes=0;function sync(){document.title=focused?'c:f='+focused+';v='+input.value+';p='+pastes:'c:f=0;h='+hovered+';d='+downs+';v='+input.value;}input.addEventListener('mousemove',()=>{if(!hovered){hovered=1;sync();}});window.addEventListener('mousedown',()=>{downs+=1;sync();});input.addEventListener('focus',()=>{focused=1;sync();});input.addEventListener('input',()=>{sync();});input.addEventListener('paste',()=>{pastes+=1;sync();});let readySent=false;function markReady(){if(readySent)return;readySent=true;requestAnimationFrame(()=>requestAnimationFrame(sync));}if(performance.getEntriesByName('first-contentful-paint').length>0){markReady();}else{try{const po=new PerformanceObserver((list)=>{for(const e of list.getEntries()){if(e.name==='first-contentful-paint'){po.disconnect();markReady();return;}}});po.observe({type:'paint',buffered:true});}catch(_){markReady();}setTimeout(markReady,1000);}</script>
  let shortcuts =
    #|<script>
    #|let shortcuts = '';
    #|document.addEventListener('keydown', event => {
    #|  if (!event.ctrlKey || !['t', 'p'].includes(event.key)) return;
    #|  if (event.key === 't') event.preventDefault();
    #|  shortcuts += event.key;
    #|  document.title = 'shortcuts:' + shortcuts;
    #|}, true);
    #|</script>
  let app = @proton.App(
      @proton.WindowConfig(
        "Linux focus and menu test",
        Html(main_page + shortcuts),
        width=500,
        height=300,
      ),
    )
    ..identifier("dev.proton.test-linux-focus-menu")
    ..menu(
      @proton.MenuBar(menus=[
        @proton.Menu("State", items=[
          @proton.MenuItem::command("state.enabled", "Toggle", key="e"),
          @proton.MenuItem::command("state.zoom_in", "Zoom In", key="plus"),
        ]),
        @proton.Menu::role(Edit),
      ]),
    )
  let main_loaded = Ref(false)
  let child_loaded = Ref(false)
  let main_title = Ref("")
  let child_title = Ref("")
  let failure = Ref("")
  app.on_web_contents_event(fn(contents, event) noraise {
    match (contents.view_id(), event) {
      (None, DidFinishLoad) => main_loaded.val = true
      (None, TitleUpdated(title~)) => main_title.val = title
      (Some("child"), DidFinishLoad) => child_loaded.val = true
      (Some("child"), TitleUpdated(title~)) => child_title.val = title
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
             !main_loaded.val ||
             !main_title.val.has_prefix("f=") ||
             !linux_browser_ready()
           )
            i = i + 1 {
          @async.sleep(25)
        }
        if !main_loaded.val ||
          !main_title.val.has_prefix("f=") ||
          !linux_browser_ready() {
          linux_log_focus_state()
          failure.val = "main browser did not become ready: main=\{main_title.val}"
          return
        }
        // On bare Xvfb (no window manager), focus the newly mapped top-level
        // frame so the window is active before clicking the page input.
        let initial_focus = linux_refocus_frame()
        if initial_focus != 0 {
          linux_log_focus_state()
          failure.val = "initial frame activation failed at line \{initial_focus}"
          return
        }
        for i = 0; i < 200 && !linux_browser_has_x11_focus(); i = i + 1 {
          @async.sleep(25)
        }
        if !linux_browser_has_x11_focus() {
          linux_log_focus_state()
          failure.val = "browser did not receive initial X11 focus"
          return
        }
        // Wait for Chromium/Viz hit-testing to route pointer motion to the
        // page input (motion only, no clicks) so the single click below tests
        // focus acquisition rather than software-compositor startup latency.
        for i = 0; i < 400 && !main_title.val.has_prefix("f=0;h=1;"); i = i + 1 {
          if i % 4 == 0 {
            let x = if i / 4 % 2 == 0 { 118 } else { 120 }
            let hover_rc = linux_hover_host_point(x, 120)
            if hover_rc != 0 {
              linux_log_focus_state()
              failure.val = "main hover readiness failed at line \{hover_rc}"
              return
            }
          }
          @async.sleep(25)
        }
        if !main_title.val.has_prefix("f=0;h=1;d=0;") {
          linux_log_focus_state()
          failure.val = "main input did not accept hover before click: \{main_title.val}"
          return
        }
        // Verify #560's core user flow: a single click into the active window
        // must focus the page input and accept native typing immediately.
        let click_rc = linux_click_host_point(120, 120)
        if click_rc != 0 {
          linux_log_focus_state()
          failure.val = "main click failed at line \{click_rc}"
          return
        }
        for i = 0; i < 200 && !main_title.val.has_prefix("f=1;"); i = i + 1 {
          @async.sleep(25)
        }
        if !main_title.val.has_prefix("f=1;") {
          linux_log_focus_state()
          failure.val = "main input did not gain focus after single click: \{main_title.val}"
          return
        }
        let key0 = linux_send_key(97, 0)
        if key0 != 0 {
          failure.val = "initial keystroke failed at line \{key0}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=a;e=0;z=0;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=a;e=0;z=0;c=0;p=0" {
          linux_log_focus_state()
          failure.val = "initial keystroke after single click did not reach input: \{main_title.val}"
          return
        }
        // First GTK top-level refocus must return X11 keyboard focus to CEF.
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
        let key1 = linux_send_key(98, 0)
        if key1 != 0 {
          failure.val = "first post-refocus keystroke failed at line \{key1}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=ab;e=0;z=0;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=ab;e=0;z=0;c=0;p=0" {
          failure.val = "first post-refocus keystroke did not reach input: \{main_title.val}"
          return
        }
        // Second GTK top-level refocus verifies repeated refocus (#560).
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
        let key2 = linux_send_key(99, 0)
        if key2 != 0 {
          failure.val = "second post-refocus keystroke failed at line \{key2}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abc;e=0;z=0;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abc;e=0;z=0;c=0;p=0" {
          failure.val = "second post-refocus keystroke did not reach input: \{main_title.val}"
          return
        }
        // Ctrl+E triggers the native menu command once without typing 'e'.
        let shortcut_rc = linux_send_key(101, 1)
        if shortcut_rc != 0 {
          failure.val = "Ctrl+E shortcut failed at line \{shortcut_rc}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abc;e=1;z=0;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abc;e=1;z=0;c=0;p=0" {
          linux_log_focus_state()
          failure.val = "Ctrl+E did not invoke state.enabled once: \{main_title.val}"
          return
        }
        // US keyboard Ctrl++ is Ctrl+Shift+= (XK_equal = 61, Ctrl|Shift = 3).
        let plus_rc = linux_send_key(61, 3)
        if plus_rc != 0 {
          linux_log_focus_state()
          failure.val = "Ctrl+Shift+= shortcut failed at line \{plus_rc}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abc;e=1;z=1;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abc;e=1;z=1;c=0;p=0" {
          linux_log_focus_state()
          failure.val = "Ctrl++ did not invoke state.zoom_in once: \{main_title.val}"
          return
        }
        let key3 = linux_send_key(100, 0)
        if key3 != 0 {
          failure.val = "post-shortcut keystroke failed at line \{key3}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abcd;e=1;z=1;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abcd;e=1;z=1;c=0;p=0" {
          failure.val = "post-shortcut state mismatch: \{main_title.val}"
          return
        }
        // Undo via Ctrl+Z (XK_z = 122, Ctrl = 1).
        let undo_rc = linux_send_key(122, 1)
        if undo_rc != 0 {
          failure.val = "Ctrl+Z undo failed at line \{undo_rc}"
          return
        }
        for i = 0
            i < 200 && main_title.val == "f=1;v=abcd;e=1;z=1;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val == "f=1;v=abcd;e=1;z=1;c=0;p=0" ||
          !main_title.val.has_suffix(";e=1;z=1;c=0;p=0") {
          failure.val = "Ctrl+Z did not undo input: \{main_title.val}"
          return
        }
        // Redo via Ctrl+Shift+Z (XK_z = 122, Ctrl|Shift = 3).
        let redo_rc = linux_send_key(122, 3)
        if redo_rc != 0 {
          failure.val = "Ctrl+Shift+Z redo failed at line \{redo_rc}"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abcd;e=1;z=1;c=0;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abcd;e=1;z=1;c=0;p=0" {
          failure.val = "Ctrl+Shift+Z did not redo input: \{main_title.val}"
          return
        }
        // Copy "abcd" from main input, then replace main input with sentinel "m".
        if linux_send_key(97, 1) != 0 || linux_send_key(99, 1) != 0 {
          failure.val = "failed to select/copy from main input"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=abcd;e=1;z=1;c=1;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=abcd;e=1;z=1;c=1;p=0" {
          failure.val = "Ctrl+C did not copy from main input: \{main_title.val}"
          return
        }
        if !linux_page_receives_shortcuts(main_title) {
          failure.val = "main page missed Ctrl+T or Ctrl+P: \{main_title.val}"
          return
        }
        if linux_send_key(109, 0) != 0 {
          failure.val = "failed to type sentinel into main input"
          return
        }
        for i = 0
            i < 200 && main_title.val != "f=1;v=m;e=1;z=1;c=1;p=0"
            i = i + 1 {
          @async.sleep(25)
        }
        if main_title.val != "f=1;v=m;e=1;z=1;c=1;p=0" {
          failure.val = "main input did not update to sentinel: \{main_title.val}"
          return
        }
        // Add child WebContentsView, focus its input, and send Ctrl+V: only child changes.
        ignore(
          context
          .handle()
          .add_view(
            "child",
            @proton.view(
              child_page + shortcuts,
              x=250,
              y=0,
              width=250,
              height=240,
            ),
          ) catch {
            err => {
              failure.val = "failed to add child view: " + err.message()
              return
            }
          },
        )
        for i = 0
            i < 400 &&
           (
             !child_loaded.val ||
             !child_title.val.has_prefix("c:f=") ||
             !linux_first_view_ready()
           )
            i = i + 1 {
          @async.sleep(25)
        }
        if !child_loaded.val ||
          !child_title.val.has_prefix("c:f=") ||
          !linux_first_view_ready() {
          linux_log_focus_state()
          failure.val = "child view did not become ready: child=\{child_title.val}"
          return
        }
        for i = 0
            i < 400 && !child_title.val.has_prefix("c:f=0;h=1;")
            i = i + 1 {
          if i % 4 == 0 {
            let x = if i / 4 % 2 == 0 { 373 } else { 375 }
            let hover_rc = linux_hover_host_point(x, 120)
            if hover_rc != 0 {
              linux_log_focus_state()
              failure.val = "child hover readiness failed at line \{hover_rc}"
              return
            }
          }
          @async.sleep(25)
        }
        if !child_title.val.has_prefix("c:f=0;h=1;d=0;") {
          linux_log_focus_state()
          failure.val = "child input did not accept hover before click: \{child_title.val}"
          return
        }
        let child_click = linux_click_host_point(375, 120)
        if child_click != 0 {
          linux_log_focus_state()
          failure.val = "child click failed at line \{child_click}"
          return
        }
        for i = 0
            i < 200 &&
           (
             !child_title.val.has_prefix("c:f=1;") ||
             !linux_first_view_has_x11_focus()
           )
            i = i + 1 {
          @async.sleep(25)
        }
        if !child_title.val.has_prefix("c:f=1;") ||
          !linux_first_view_has_x11_focus() {
          linux_log_focus_state()
          failure.val = "child input did not gain DOM+X11 focus after single click: \{child_title.val}"
          return
        }
        let paste_rc = linux_send_key(118, 1)
        if paste_rc != 0 {
          linux_log_focus_state()
          failure.val = "Ctrl+V failed at line \{paste_rc}"
          return
        }
        for i = 0; i < 200 && child_title.val != "c:f=1;v=abcd;p=1"; i = i + 1 {
          @async.sleep(25)
        }
        if child_title.val != "c:f=1;v=abcd;p=1" {
          linux_log_focus_state()
          failure.val = "child input did not receive Ctrl+V paste: main=\{main_title.val} child=\{child_title.val}"
          return
        }
        if !linux_page_receives_shortcuts(child_title) {
          failure.val = "child view missed Ctrl+T or Ctrl+P: \{child_title.val}"
          return
        }
        @async.sleep(100)
      }),
    )
  })
  app.run()
  assert_eq(failure.val, "")
  assert_eq(child_title.val, "shortcuts:tp")
  assert_eq(main_title.val, "f=1;v=m;e=1;z=1;c=1;p=0")
}

///|
#cfg(not(platform="windows"))
async fn linux_page_receives_shortcuts(title : Ref[String]) -> Bool {
  if linux_send_key(116, 1) != 0 || linux_send_key(112, 1) != 0 {
    return false
  }
  for i = 0; i < 200 && title.val != "shortcuts:tp"; i = i + 1 {
    @async.sleep(25)
  }
  title.val == "shortcuts:tp"
}

///|
// Keep this GTK X11 focus-changing test under the same dedicated Xvfb opt-in
// as the XTest scenario so ordinary local desktop runs do not alter the user's
// X11 keyboard focus.
#cfg(not(platform="windows"))
test "Linux frame focus reaches CEF and restores the previously focused view" {
  if !linux_platform_supported() || !linux_xtest_enabled() {
    return
  }
  assert_eq(linux_browser_focus_test(), 0)
}

///|
#cfg(not(platform="windows"))
test "Linux menu shortcuts respect consumed Shift and route edits to the originating browser" {
  if !linux_platform_supported() {
    return
  }
  assert_eq(linux_menu_accel_and_edit_routing_test(), 0)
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
