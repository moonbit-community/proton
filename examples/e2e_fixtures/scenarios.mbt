///|
let async_extension_add_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>MoonBit Async Add Extension</title></head>
  #|<body><h1>Async Add</h1></body></html>

///|
#derive(ToJson, FromJson)
struct AsyncAddPayload {
  left : Int32
  right : Int32
}

///|
pub extend AsyncAddPayload with ToJson::{to_json}

///|
pub extend AsyncAddPayload with FromJson::{from_json}

///|
let async_add_contract : @proton_contract.ExtensionContract = @proton_contract.extension(
  id="examples/async-add",
  js_namespace="add",
)

///|
let async_add_command : @proton_contract.Command[AsyncAddPayload, Int32] = async_add_contract.command(
  "slowAdd",
)

///|
fn async_add_extension() -> @proton_extension.Extension {
  @proton_extension.typed(async_add_contract, fn(registrar) raise {
    registrar.bind(async_add_command, (_context, payload) => {
      @async.sleep(1000)
      payload.left + payload.right
    })
  })
}

///|
pub async fn run_async_extension_add() -> Unit {
  let app = @proton.html(
    "MoonBit Async Add Extension",
    async_extension_add_resource,
    width=840,
    height=560,
    debug=true,
  )..capability(@proton_extension.capability(async_add_extension()))
  app..identifier("dev.proton.e2e-fixtures").run_or_abort()
}

///|
let sync_async_extensions_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>MoonBit Sync + Async Extensions</title></head>
  #|<body><h1>Sync + Async Extensions</h1></body></html>

///|
#derive(ToJson, FromJson)
struct SyncDoublePayload {
  value : Int32
}

///|
pub extend SyncDoublePayload with ToJson::{to_json}

///|
pub extend SyncDoublePayload with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct SyncDoubleReply {
  value : Int32
  doubled : Int32
  source : String
}

///|
pub extend SyncDoubleReply with ToJson::{to_json}

///|
pub extend SyncDoubleReply with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct AsyncSumPayload {
  left : Int32
  right : Int32
  delay_ms : Int32?
}

///|
pub extend AsyncSumPayload with ToJson::{to_json}

///|
pub extend AsyncSumPayload with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct AsyncSumReply {
  total : Int32
  waited_ms : Int32
  source : String
}

///|
pub extend AsyncSumReply with ToJson::{to_json}

///|
pub extend AsyncSumReply with FromJson::{from_json}

///|
let sync_math_contract : @proton_contract.ExtensionContract = @proton_contract.extension(
  id="examples/sync-math",
  js_namespace="math",
)

///|
let sync_double_command : @proton_contract.Command[
  SyncDoublePayload,
  SyncDoubleReply,
] = sync_math_contract.command("double")

///|
let async_sum_contract : @proton_contract.ExtensionContract = @proton_contract.extension(
  id="examples/async-add",
  js_namespace="add",
)

///|
let async_sum_command : @proton_contract.Command[AsyncSumPayload, AsyncSumReply] = async_sum_contract.command(
  "slowAdd",
)

///|
fn sync_math_fixture_extension() -> @proton_extension.Extension {
  @proton_extension.typed(sync_math_contract, fn(registrar) raise {
    registrar.bind(sync_double_command, (_context, payload) => {
      value: payload.value,
      doubled: payload.value * 2,
      source: "sync command extension",
    })
  })
}

///|
fn async_add_fixture_extension() -> @proton_extension.Extension {
  @proton_extension.typed(async_sum_contract, fn(registrar) raise {
    registrar.bind(async_sum_command, (_context, payload) => {
      let delay_ms = payload.delay_ms.unwrap_or(10)
      @async.sleep(delay_ms)
      {
        total: payload.left + payload.right,
        waited_ms: delay_ms,
        source: "async command extension",
      }
    })
  })
}

///|
pub async fn run_sync_async_extensions() -> Unit {
  let app = @proton.html(
      "MoonBit Sync + Async Extensions",
      sync_async_extensions_resource,
      width=900,
      height=620,
      debug=true,
    )
    ..capability(@proton_extension.capability(sync_math_fixture_extension()))
    ..capability(@proton_extension.capability(async_add_fixture_extension()))
  app..identifier("dev.proton.e2e-fixtures").run_or_abort()
}

///|
let attribute_codegen_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>Proton Attribute Codegen</title></head>
  #|<body><h1>Attribute Codegen</h1></body></html>

///|
pub async fn run_attribute_codegen_commands() -> Unit {
  let app = @proton.html(
    "Proton Attribute Codegen",
    attribute_codegen_resource,
    width=840,
    height=560,
    debug=true,
  )..capability(@proton_extension.capability(extension()))
  app..identifier("dev.proton.e2e-fixtures").run_or_abort()
}

///|
let event_broadcast_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>MoonBit Event Broadcast</title></head>
  #|<body><h1>Event Broadcast</h1></body></html>

///|
#derive(ToJson, FromJson)
struct EventStartPayload {
  run_id : Int32
  count : Int32
  interval_ms : Int32
}

///|
pub extend EventStartPayload with ToJson::{to_json}

///|
pub extend EventStartPayload with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct EventTick {
  run_id : Int32
  index : Int32
  total : Int32
  remaining : Int32
}

///|
pub extend EventTick with ToJson::{to_json}

///|
pub extend EventTick with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct EventDone {
  run_id : Int32
  total : Int32
}

///|
pub extend EventDone with ToJson::{to_json}

///|
pub extend EventDone with FromJson::{from_json}

///|
#derive(ToJson, FromJson)
struct EventTickerResult {
  ticks : Array[EventTick]
  done : EventDone
}

///|
pub extend EventTickerResult with ToJson::{to_json}

///|
pub extend EventTickerResult with FromJson::{from_json}

///|
let event_ticker_contract : @proton_contract.ExtensionContract = @proton_contract.extension(
  id="examples/event-ticker",
  js_namespace="ticker",
)

///|
let event_start_command : @proton_contract.Command[
  EventStartPayload,
  EventTickerResult,
] = event_ticker_contract.command("start")

///|
let event_tick_event : @proton_contract.Event[EventTick] = event_ticker_contract.event(
  "tick",
)

///|
let event_done_event : @proton_contract.Event[EventDone] = event_ticker_contract.event(
  "done",
)

///|
fn clamp_event_value(value : Int32, min : Int32, max : Int32) -> Int32 {
  if value < min {
    min
  } else if value > max {
    max
  } else {
    value
  }
}

///|
fn event_ticker_extension() -> @proton_extension.Extension {
  @proton_extension.typed(event_ticker_contract, fn(registrar) raise {
    registrar.bind(event_start_command, run_event_ticker)
  })
}

///|
async fn run_event_ticker(
  context : @proton.CommandContext,
  payload : EventStartPayload,
) -> EventTickerResult {
  let count = clamp_event_value(payload.count, 1, 20)
  let interval_ms = clamp_event_value(payload.interval_ms, 100, 2000)
  let ticks : Array[EventTick] = []
  for index in 1..<=count {
    @async.sleep(interval_ms)
    let tick = EventTick::{
      run_id: payload.run_id,
      index,
      total: count,
      remaining: count - index,
    }
    ticks.push(tick)
    context.emit(event_tick_event, tick)
  }
  let done = EventDone::{ run_id: payload.run_id, total: count, }
  context.emit(event_done_event, done)
  { ticks, done, }
}

///|
pub async fn run_event_broadcast() -> Unit {
  let app = @proton.html(
    "MoonBit Event Broadcast",
    event_broadcast_resource,
    width=900,
    height=620,
    debug=true,
  )..capability(@proton_extension.capability(event_ticker_extension()))
  app..identifier("dev.proton.e2e-fixtures").run_or_abort()
}

///|
pub async fn run_multi_window() -> Unit {
  match run_multi_window_bridge() {
    Ok(_) => ()
    Err(message) => abort(message)
  }
}

///|
pub async fn run_web_contents_view() -> Unit {
  match run_web_contents_view_app() {
    Ok(_) => ()
    Err(message) => abort(message)
  }
}

///|
pub async fn run_asset_sidecar() -> Unit {
  let entry = @env.get_env_var("PROTON_E2E_ASSET_SIDECAR_ENTRY").unwrap_or(
    "examples/46_asset_sidecar_resources/app/app.html",
  )
  let app = @proton.asset(
    "Asset Sidecar Resources",
    entry,
    width=760,
    height=500,
    debug=true,
  )..capability(@proton_extension.capability(asset_sidecar_extension()))
  app
  ..add_window(
    "authored-base",
    WindowConfig(
      "Authored Base",
      File(@path.Path(entry).dirname().join("base.html").to_string()),
    ),
  )
  ..identifier("dev.proton.e2e-fixtures")
  .run_or_abort()
}

///|
let devtools_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>Proton DevTools API</title></head>
  #|<body><h1>DevTools Bridge Lifecycle</h1></body></html>

///|
pub async fn run_devtools() -> Unit {
  @proton.html(
    "Proton DevTools API",
    devtools_resource,
    width=900,
    height=700,
    debug=true,
  )
  ..setup_window(context => context.handle().web_contents().open_devtools())
  ..identifier("dev.proton.e2e-fixtures")
  .run_or_abort()
}

///|
#cfg(platform="linux")
fn appearance_window_preferences() -> Array[@proton.WindowThemePreference] {
  // Linux supports following the system, but not per-window overrides.
  [System]
}

///|
#cfg(not(platform="linux"))
fn appearance_window_preferences() -> Array[@proton.WindowThemePreference] {
  [Dark, Light, System]
}

///|
pub async fn run_windowed_close() -> Unit {
  match @env.get_env_var("PROTON_E2E_CLOSE_CASE") {
    Some("forced") => return run_intercepted_close(true)
    Some("renderer") => return run_intercepted_close(false)
    _ => ()
  }
  let appearance_events = Ref(0)
  @proton.html(
    "Proton Windowed Close",
    "<h1>Windowed close lifecycle</h1>",
    width=640,
    height=480,
  )
  ..on_system_appearance_change(fn(_) noraise { appearance_events.val += 1 })
  ..setup_window(context => {
    let handle = context.handle()
    ignore(
      context
      .task_group()
      .spawn(
        () => {
          let mut attempts = 0
          while !handle.is_visible() && attempts < 100 {
            @async.sleep(10)
            attempts = attempts + 1
          }
          guard handle.is_visible() else {
            abort("window did not become visible before close")
          }
          handle.focus()
          attempts = 0
          while !handle.is_focused() && attempts < 100 {
            @async.sleep(10)
            attempts = attempts + 1
          }
          guard handle.is_focused() else {
            abort("window did not become focused before close")
          }
          // Window preferences must not override system queries or produce
          // system appearance events, including the initial registration.
          @async.sleep(100)
          assert_eq(appearance_events.val, 0)
          let system = @proton.system_appearance()
          for preference in appearance_window_preferences() {
            handle.set_theme(preference)
            @async.sleep(100)
            assert_eq(@proton.system_appearance(), system)
            assert_eq(appearance_events.val, 0)
          }
          handle.close()
        },
        no_wait=true,
      ),
    )
  })
  ..identifier("dev.proton.e2e-fixtures")
  .run_or_abort()
}

///|
let i18n_resource : String =
  #|<!doctype html>
  #|<html><head><meta charset="utf-8"><title>Proton I18n E2E</title></head>
  #|<body><h1>Internationalization</h1></body></html>

///|
pub async fn run_i18n() -> Unit {
  let locale = @proton.Locale::parse("zh-CN") catch {
    error => abort(error.message())
  }
  @proton.html(
    "Proton I18n E2E",
    i18n_resource,
    width=720,
    height=480,
    debug=true,
  )
  ..locale(locale)
  ..identifier("dev.proton.e2e-fixtures")
  .run_or_abort()
}
