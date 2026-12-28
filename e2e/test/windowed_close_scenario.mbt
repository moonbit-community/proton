///|
async fn spawn_windowed_close_probe(
  group : @async.TaskGroup,
  root : String,
  output_root : String,
  run_id : Int32,
  mode : String,
) -> SpawnedScenarioApp {
  let (program, args) = scenario_app_command()
  let output_path = join_path(output_root, "windowed-close-\{mode}.log")
  let env = app_process_env(root, output_root, "windowed_close", run_id)
  env["PROTON_HEADLESS"] = "0"
  env["PROTON_E2E_CLOSE_CASE"] = mode
  let process = spawn_app_process(
    group,
    program,
    args,
    cwd=root,
    extra_env=env,
    stdout=ToFile(output_path),
    stderr=DuplicateStdout,
  )
  { process, output_path, }
}

///|
#cfg(any(platform="windows", platform="linux"))
let windowed_close_modes : ReadOnlyArray[String] = ["renderer", "forced"]

///|
#cfg(not(any(platform="windows", platform="linux")))
let windowed_close_modes : ReadOnlyArray[String] = ["appearance"]

///|
async fn run_windowed_close_probe(root : String, timeout : Int32) -> Unit {
  let output_root = @fs.tmpdir(prefix="proton-e2e-windowed-close-")
  defer remove_dev_extension_tree(output_root)
  install_scenario_subprocess(root, output_root)
  for mode in windowed_close_modes {
    run_e2e_operation_with_timeout(timeout + 2000, "windowed close: " + mode, () => {
      let run_id = next_app_run_id()
      @async.with_task_group(group => {
        let app = spawn_windowed_close_probe(
          group, root, output_root, run_id, mode,
        )
        let mut stopped = false
        defer (if !stopped { app.process.cancel() })
        wait_for_app_exit(app, timeout)
        stopped = true
      })
    })
    println("Windowed close passed: " + mode)
  }
}
