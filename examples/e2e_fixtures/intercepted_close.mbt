///|
// The parent runner bounds the whole process, including native shutdown.
// A window-closed event alone does not prove that CEF finished closing.
async fn run_intercepted_close(forced : Bool) -> Unit {
  let decisions = Ref(0)
  let loaded = Ref(false)
  let response = Ref("")
  let requested = Ref(false)
  let app = @proton.App(
    @proton.WindowConfig(
      "Windowed close interception",
      Html("<title>ready</title><p>Close interception</p>"),
      width=480,
      height=320,
      close_handler=fn(_) {
        decisions.val += 1
        println("Close decision \{decisions.val}")
        if decisions.val == 1 {
          Deny
        } else {
          Allow
        }
      },
    ),
  )..identifier("dev.proton.intercepted-close")
  app.on_web_contents_event(fn(_, event) noraise {
    match event {
      DidFinishLoad => loaded.val = true
      TitleUpdated(title~) if title == "closed" || title == "resumed" =>
        response.val = title
      _ => ()
    }
  })
  app.setup(context => {
    ignore(
      context
      .task_group()
      .spawn(no_wait=true, () => {
        wait_for_close_step("initial load", () => loaded.val)
        requested.val = true
        if forced {
          println("Requesting forced exit")
          context.exit()
          return
        }
        guard context.windows().find("main") is Some(window) else {
          fail("missing main window")
        }
        let page = window.web_contents()
        page.eval("window.close()")
        wait_for_close_step("first decision", () => decisions.val > 0)
        page.eval("document.title = window.closed ? 'closed' : 'resumed'")
        wait_for_close_step("page response after denial", () => {
          response.val != ""
        })
        assert_eq(response.val, "resumed")
        println("Page responded after denial")
        page.eval("window.close()")
        wait_for_close_step("second decision", () => decisions.val == 2)
      }),
    )
  })
  app.run()
  assert_true(requested.val)
  assert_eq(decisions.val, if forced { 0 } else { 2 })
}

///|
async fn wait_for_close_step(step : String, done : () -> Bool) -> Unit {
  for i = 0; i < 300; i = i + 1 {
    if done() {
      return
    }
    @async.sleep(20)
  }
  fail("Timed out waiting for " + step)
}
