///|
extern "C" fn shortcuts_enabled() -> Bool = "proton_test_shortcuts_enabled"

///|
extern "C" fn windowed_shortcut_style() -> Int32 = "proton_test_windowed_shortcut_style"

///|
async test "window and child use Alloy to avoid Chrome shortcuts" {
  if !shortcuts_enabled() {
    return
  }
  let app = @proton.App(
    @proton.WindowConfig(
      "Shortcut test",
      Html("<p>Main</p>"),
      width=400,
      height=300,
    ),
  )..identifier("dev.proton.test-shortcuts")
  let loaded = Ref(false)
  app.on_web_contents_event(fn(contents, event) noraise {
    match (contents.view_id(), event) {
      (Some("child"), DidFinishLoad) => loaded.val = true
      _ => ()
    }
  })
  let result = Ref(-1)
  app.setup_window(context => {
    ignore(
      context
      .task_group()
      .spawn(no_wait=true, () => {
        defer (context.handle().close() catch { _ => () })
        ignore(
          context
          .handle()
          .add_view(
            "child",
            @proton.view(
              "data:text/html,child",
              x=0,
              y=0,
              width=200,
              height=200,
            ),
          ),
        )
        for i = 0; i < 200 && !loaded.val; i = i + 1 {
          @async.sleep(25)
        }
        if loaded.val {
          result.val = windowed_shortcut_style()
        }
      }),
    )
  })
  app.run()
  assert_true(loaded.val, msg="child did not finish loading")
  assert_eq(result.val, 0)
}
