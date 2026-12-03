///|
fn Contents::live_handles(
  self : Contents,
) -> (@native_ffi.WindowHandle, @native_ffi.ViewHandle) raise NativeError {
  match self {
    PrimaryPage(window) => (window.live_handle(), @native_ffi.view_null())
    ChildView(view) => (@native_ffi.window_null(), view.live_handle())
  }
}

///|
/// Shared across documents on the runtime's owner thread.
let next_page_css_key : Ref[Int64] = Ref(1L)

///|
fn Contents::eval_css_script(
  self : Contents,
  script : String,
) -> Unit raise NativeError {
  let (window, view) = self.live_handles()
  check_status(
    @native_ffi.contents_eval(
      window,
      view,
      @ffi.to_cstr(script),
      @ffi.to_cstr("proton://page-css.js"),
    ),
  )
}

///|
pub fn Contents::insert_page_css(
  self : Contents,
  css : String,
) -> Int64 raise NativeError {
  let key = next_page_css_key.val
  let script =
    $|(() => {
    $|  const head = document.head || document.documentElement;
    $|  if (!head) return;
    $|  const key = "proton-css-\{key}";
    $|  let style = document.querySelector('style[data-proton-css-key="' + key + '"]');
    $|  if (!style) {
    $|    style = document.createElement("style");
    $|    style.setAttribute("data-proton-css-key", key);
    $|    head.appendChild(style);
    $|  }
    $|  style.textContent = \{Json::string(css).stringify()};
    $|})();
  self.eval_css_script(script)
  next_page_css_key.val += 1
  key
}

///|
pub fn Contents::remove_page_css(
  self : Contents,
  key : Int64,
) -> Unit raise NativeError {
  if key <= 0 {
    raise invalid_argument("inserted CSS key is invalid")
  }
  let script =
    $|document.querySelector('style[data-proton-css-key="proton-css-\{key}"]')?.remove();
  self.eval_css_script(script)
}

///|
pub fn Contents::find_in_page(
  self : Contents,
  text : String,
  forward : Bool,
  match_case : Bool,
  find_next : Bool,
) -> Int32 raise NativeError {
  if text.is_empty() {
    raise invalid_argument("find text must not be empty")
  }
  let (window, view) = self.live_handles()
  let request_id = Ref(0)
  check_status(
    @native_ffi.contents_find_in_page(
      window,
      view,
      @ffi.to_cstr(text),
      runtime_config_bool(forward),
      runtime_config_bool(match_case),
      runtime_config_bool(find_next),
      request_id,
    ),
  )
  request_id.val
}

///|
pub fn Contents::stop_find_in_page(
  self : Contents,
  clear_selection : Bool,
) -> Unit raise NativeError {
  let (window, view) = self.live_handles()
  check_status(
    @native_ffi.contents_stop_find_in_page(
      window,
      view,
      runtime_config_bool(clear_selection),
    ),
  )
}
