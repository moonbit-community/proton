///|
let default_package = "app"

///|
let default_config_file = "proton.project.json"

///|
#derive(Debug, Eq)
pub(all) suberror BuildUsageError {
  InvalidArguments(message~ : String)
}

///|
pub extend BuildUsageError with Eq::{not_equal, equal}

///|
pub extend BuildUsageError with Debug::{to_repr}

///|
pub extend BuildUsageError with Show::{to_string, output}

///|
#derive(Debug, Eq)
pub(all) suberror BuildConfigError {
  NotFound(path~ : String?)
  Invalid(path~ : String, error~ : @proton_config.AppConfigError)
  InvalidRelease(message~ : String)
}

///|
pub extend BuildConfigError with Eq::{not_equal, equal}

///|
pub extend BuildConfigError with Debug::{to_repr}

///|
pub extend BuildConfigError with Show::{to_string, output}

///|
#derive(Debug, Eq)
pub(all) suberror BuildPathError {
  Missing(role~ : String, path~ : String)
  WrongKind(role~ : String, path~ : String, expected~ : String)
}

///|
pub extend BuildPathError with Eq::{not_equal, equal}

///|
pub extend BuildPathError with Debug::{to_repr}

///|
pub extend BuildPathError with Show::{to_string, output}

///|
#derive(Debug, Eq)
pub(all) suberror BuildProcessError {
  Start(command~ : String, detail~ : String)
  Exit(command~ : String, code~ : Int32)
  InvalidOutput(command~ : String, detail~ : String)
}

///|
pub extend BuildProcessError with Eq::{not_equal, equal}

///|
pub extend BuildProcessError with Debug::{to_repr}

///|
pub extend BuildProcessError with Show::{to_string, output}

///|
pub fn BuildUsageError::message(self : BuildUsageError) -> String {
  match self {
    InvalidArguments(message~) => message
  }
}

///|
pub fn BuildConfigError::message(self : BuildConfigError) -> String {
  match self {
    NotFound(path~) =>
      match path {
        Some(path) => "proton build config not found: " + path
        None => "proton build config not found: proton.project.json"
      }
    Invalid(path~, error~) =>
      "invalid proton build config " + path + ": " + error.message()
    InvalidRelease(message~) => message
  }
}

///|
pub fn BuildPathError::message(self : BuildPathError) -> String {
  match self {
    Missing(role~, path~) => role + " does not exist: " + path
    WrongKind(role~, path~, expected~) =>
      role + " is not " + expected + ": " + path
  }
}

///|
pub fn BuildProcessError::message(self : BuildProcessError) -> String {
  match self {
    Start(command~, detail~) => "failed to run " + command + ": " + detail
    Exit(command~, code~) => command + " exited with code " + code.to_string()
    InvalidOutput(command~, detail~) =>
      command + " returned invalid output: " + detail
  }
}

///|
impl Show for BuildUsageError with fn output(self, logger) {
  logger.write_string(self.message())
}

///|
impl Show for BuildConfigError with fn output(self, logger) {
  logger.write_string(self.message())
}

///|
impl Show for BuildPathError with fn output(self, logger) {
  logger.write_string(self.message())
}

///|
impl Show for BuildProcessError with fn output(self, logger) {
  logger.write_string(self.message())
}

///|
#derive(Debug, Eq)
struct RawBuildOptions {
  app_package : String?
  config_path : String?
  moon_target_dir : String?
  icons : Array[String]?
  run_frontend_build : Bool
  moon_args : Array[String]
}

///|
pub extend RawBuildOptions with Eq::{not_equal, equal}

///|
pub extend RawBuildOptions with Debug::{to_repr}

///|
/// Returns the declarative `proton_cli build` command specification.
pub fn command() -> @argparse.Command {
  Command(
    "build",
    about="Build a Proton application for the native target",
    flags=[
      FlagArg(
        "no-frontend",
        about="Do not run the configured frontend build command",
      ),
    ],
    options=[
      OptionArg("package", about="MoonBit application package"),
      OptionArg("config", about="Proton project config"),
      OptionArg(
        "moon-target-dir",
        about="Target directory for the internal Moon build",
      ),
    ],
    positionals=[
      PositionArg(
        "moon-build-args",
        num_args=ValueRange(lower=0),
        about="Arguments passed to moon build after --",
      ),
    ],
  )
}

///|
/// Runs the build workflow from parsed command matches.
pub async fn run(cwd : String, matches : @argparse.Matches) -> Unit {
  run_with_options(cwd, build_options_from_matches(matches))
}

///|
/// Builds the application executable requested by the package workflow and
/// returns the artifact path reported by Moon.
pub async fn build_executable(
  cwd : String,
  app_package : String,
  config_path : String,
  release : Bool,
  icons? : Array[String],
) -> String {
  let invocation = prepare_build(cwd, {
    app_package: Some(app_package),
    config_path: Some(config_path),
    moon_target_dir: None,
    icons,
    run_frontend_build: true,
    moon_args: [],
  })
  let executable = run_moon_build_only(
    invocation.backend_path,
    invocation.app_package,
    release,
    invocation.windows_resource,
  )
  executable
}

///|
async fn run_with_options(cwd : String, raw : RawBuildOptions) -> Unit {
  let invocation = prepare_build(cwd, raw)
  run_moon_build(
    invocation.backend_path,
    invocation.app_package,
    invocation.moon_args,
    invocation.moon_target_dir,
    invocation.windows_resource,
  )
}

///|
priv struct BuildInvocation {
  backend_path : String
  app_package : String
  moon_target_dir : String?
  moon_args : Array[String]
  windows_resource : WindowsAppResource?
}

///|
async fn prepare_build(cwd : String, raw : RawBuildOptions) -> BuildInvocation {
  let (cwd, project) = load_build_project(cwd, raw)
  let config = project.config
  validate_release_config(config)
  let invocation = project_build_invocation(cwd, project, raw)
  ignore(@cef_store.setup_default())
  if raw.run_frontend_build {
    run_frontend_build(project.base_dir, config)
  }
  validate_release_files(project.base_dir, config)
  invocation
}

///|
async fn load_build_project(
  cwd : String,
  raw : RawBuildOptions,
) -> (String, @project.Project) {
  let cwd = @path.Path(cwd).resolve().to_string()
  let config_path = resolve_build_config_path(cwd, raw)
  let config = load_project_config(config_path)
  (cwd, config)
}

///|
async fn project_build_invocation(
  cwd : String,
  project : @project.Project,
  raw : RawBuildOptions,
) -> BuildInvocation {
  let config = project.config
  let backend = config.backend
  let backend_path = resolve_backend_path(
    project.base_dir,
    backend.map(fn(backend) { backend.path }),
  )
  let app_package = match raw.app_package {
    Some(app_package) => app_package
    None =>
      match backend {
        Some(backend) => backend.app_package
        None => default_package
      }
  }
  let moon_target_dir = raw.moon_target_dir.map(path => {
    @fsutil.resolve_path(cwd, path)
  })
  {
    backend_path,
    app_package,
    moon_target_dir,
    moon_args: raw.moon_args,
    windows_resource: windows_app_resource(
      @path.sep == '\\',
      project.base_dir,
      config,
      raw.icons,
      moon_target_dir,
    ),
  }
}

///|
fn windows_cl_utf8_env(configured_cl : String?) -> String {
  match configured_cl {
    Some(value) if value.trim() != "" => {
      let trimmed = value.trim().to_owned()
      if trimmed.contains("/utf-8") || trimmed.contains("-utf-8") {
        trimmed
      } else {
        trimmed + " /utf-8"
      }
    }
    _ => "/utf-8"
  }
}

///|
fn native_moon_process_env_for(
  windows : Bool,
  macos : Bool,
  configured_cc : String?,
  configured_cl~ : String? = None,
) -> Map[String, String] {
  let env : Map[String, String] = Map([])
  if windows {
    env["_CL_"] = windows_cl_utf8_env(configured_cl)
  } else {
    // Selecting a host compiler makes Moon build its C runtime from source
    // instead of linking libmoonbitrun.o, whose process-wide allocator symbols
    // would otherwise interpose on CEF and libc allocations.
    env["MOON_CC"] = match configured_cc {
      Some(value) if value.trim() != "" => value
      _ => "cc"
    }
  }
  if macos {
    env["MACOSX_DEPLOYMENT_TARGET"] = "12.0"
  }
  env
}

///|
/// Returns the environment required for a Proton native Moon command.
pub async fn native_moon_process_env() -> Map[String, String] noraise {
  let macos = @fsutil.path_exists(
    "/System/Library/CoreServices/SystemVersion.plist",
  ) catch {
    _ => false
  }
  native_moon_process_env_for(
    @path.sep == '\\',
    macos,
    @env.get_env_var("MOON_CC"),
    configured_cl=@env.get_env_var("_CL_"),
  )
}

///|
fn build_options_from_matches(
  matches : @argparse.Matches,
) -> RawBuildOptions raise BuildUsageError {
  guard matches.values
    is {
      "moon-build-args"? : Some(moon_args)
      | (None with moon_args = []),
      "package"? : Some(app_package)
      | (None with app_package = []),
      "config"? : Some(config_path)
      | (None with config_path = []),
      "moon-target-dir"? : Some(moon_target_dir)
      | (None with moon_target_dir = []),
      ..
    }
  guard matches.flags
    is {
      "no-frontend"? : Some(no_frontend)
      | (None with no_frontend = false),
      ..
    }
  validate_moon_build_args(moon_args)
  {
    app_package: app_package.get(0),
    config_path: config_path.get(0),
    moon_target_dir: moon_target_dir.get(0),
    icons: None,
    run_frontend_build: !no_frontend,
    moon_args,
  }
}

///|
fn validate_moon_build_args(args : Array[String]) -> Unit raise BuildUsageError {
  for arg in args {
    if arg == "--target" || arg.has_prefix("--target=") {
      raise InvalidArguments(
        message="proton build always uses --target native; remove --target from the arguments after `--`",
      )
    }
  }
}

///|
async fn resolve_build_config_path(
  cwd : String,
  raw : RawBuildOptions,
) -> String? {
  match raw.config_path {
    Some(path) => Some(@fsutil.resolve_path(cwd, path))
    None => {
      let cwd_config = @fsutil.path_join(cwd, default_config_file)
      if @fsutil.path_exists(cwd_config) {
        Some(cwd_config)
      } else {
        None
      }
    }
  }
}

///|
async fn load_project_config(config_path : String?) -> @project.Project {
  match config_path {
    None => raise NotFound(path=None)
    Some(path) => {
      if !@fsutil.path_exists(path) {
        raise NotFound(path=Some(path))
      }
      read_project_config(path)
    }
  }
}

///|
async fn run_frontend_build(
  root : String,
  config : @proton_config.AppConfig,
) -> Unit {
  match config.frontend {
    None => ()
    Some(frontend) =>
      match frontend.before_build {
        None => ()
        Some(command) => {
          let cwd = resolve_frontend_path(root, frontend.path)
          @output.info("Building frontend: " + command)
          @output.info("Frontend cwd: " + cwd)
          let (program, args) = @project.shell_command(command)
          let code = @process.run(program, args, cwd~).exit_code catch {
              err =>
                raise BuildProcessError::Start(
                  command="frontend build",
                  detail=@debug.render(Repr(err)),
                )
            }
          if code != 0 {
            raise BuildProcessError::Exit(command="frontend build", code~)
          }
        }
      }
  }
}

///|
async fn resolve_frontend_path(
  root : String,
  frontend_path : String?,
) -> String {
  match frontend_path {
    None => root
    Some(configured_path) => {
      let path = @fsutil.resolve_path(root, configured_path)
      if !@fsutil.path_exists(path) {
        raise Missing(role="frontend path", path~)
      }
      if !@fsutil.path_is_dir(path) {
        raise WrongKind(role="frontend path", path~, expected="a directory")
      }
      path
    }
  }
}

///|
async fn resolve_backend_path(root : String, backend_path : String?) -> String {
  match backend_path {
    None => root
    Some(configured_path) => {
      let path = @fsutil.resolve_path(root, configured_path)
      if !@fsutil.path_exists(path) {
        raise Missing(role="backend path", path~)
      }
      if !@fsutil.path_is_dir(path) {
        raise WrongKind(role="backend path", path~, expected="a directory")
      }
      path
    }
  }
}

///|
fn validate_release_config(
  config : @proton_config.AppConfig,
) -> Unit raise BuildConfigError {
  match config.frontend {
    Some(frontend) =>
      match frontend.dist {
        Some(_) => ()
        None =>
          raise InvalidRelease(
            message="frontend.dist is required for release builds when frontend is configured",
          )
      }
    None => ()
  }
}

///|
async fn validate_release_files(
  root : String,
  config : @proton_config.AppConfig,
) -> Unit {
  match config.frontend {
    Some(frontend) =>
      match frontend.dist {
        Some(dist) => {
          let frontend_root = frontend.path
            .map(path => @fsutil.resolve_path(root, path))
            .unwrap_or(root)
          let path = @fsutil.resolve_path(frontend_root, dist)
          if !@fsutil.path_exists(path) {
            raise Missing(role="frontend dist", path~)
          }
          if !@fsutil.path_is_dir(path) {
            raise WrongKind(role="frontend dist", path~, expected="a directory")
          }
        }
        None => ()
      }
    None => ()
  }
}

///|
async fn read_project_config(
  path : String,
) -> @project.Project raise BuildConfigError {
  @project.load(path) catch {
    error => raise Invalid(path~, error~)
  }
}

///|
async fn run_moon_build(
  root : String,
  app_package : String,
  moon_args : Array[String],
  moon_target_dir : String?,
  windows_resource : WindowsAppResource?,
) -> Unit {
  let args = moon_build_args_with_target_dir(
    app_package, moon_args, moon_target_dir,
  )
  @output.info("Building Proton app: moon " + args.join(" "))
  let code = @process.run(
      "moon",
      args,
      cwd=root,
      extra_env=app_build_process_env(windows_resource),
    ).exit_code catch {
      err =>
        raise BuildProcessError::Start(
          command="MoonBit build",
          detail=@debug.render(Repr(err)),
        )
    }
  if code != 0 {
    raise BuildProcessError::Exit(command="MoonBit build", code~)
  }
}

///|
fn moon_build_args(
  app_package : String,
  moon_args : Array[String],
) -> Array[String] {
  let args : Array[String] = ["build", app_package]
  for arg in moon_args {
    args.push(arg)
  }
  args.push("--target")
  args.push("native")
  args
}

///|
fn moon_build_args_with_target_dir(
  app_package : String,
  moon_args : Array[String],
  moon_target_dir : String?,
) -> Array[String] {
  let args : Array[String] = []
  match moon_target_dir {
    Some(target_dir) => {
      args.push("--target-dir")
      args.push(target_dir)
    }
    None => ()
  }
  for arg in moon_build_args(app_package, moon_args) {
    args.push(arg)
  }
  args
}

///|
fn moon_build_only_args(app_package : String, release : Bool) -> Array[String] {
  [
    "run",
    app_package,
    "--target",
    "native",
    if release {
      "--release"
    } else {
      "--debug"
    },
    "--build-only",
  ]
}

///|
#derive(FromJson)
priv struct MoonBuildOutput {
  artifacts_path : Array[String]
}

///|
fn artifact_path_from_build_output(
  output : String,
) -> String raise BuildProcessError {
  let build_output : MoonBuildOutput = @json.from_json(@json.parse(output)) catch {
    error =>
      raise InvalidOutput(
        command="MoonBit executable build",
        detail=@debug.render(Repr(error)),
      )
  }
  guard build_output.artifacts_path is [path] else {
    raise InvalidOutput(
      command="MoonBit executable build",
      detail="expected exactly one executable artifact",
    )
  }
  path
}

///|
async fn run_moon_build_only(
  root : String,
  app_package : String,
  release : Bool,
  windows_resource : WindowsAppResource?,
) -> String {
  let args = moon_build_only_args(app_package, release)
  @output.info("Building Proton executable: moon " + args.join(" "))
  let stdout = @process.run(
    "moon",
    args,
    cwd=root,
    extra_env=app_build_process_env(windows_resource),
    stdout=Collect,
  ) catch {
    error =>
      raise BuildProcessError::Start(
        command="MoonBit executable build",
        detail=@debug.render(Repr(error)),
      )
  }
  let code = stdout.exit_code
  if code != 0 {
    raise BuildProcessError::Exit(command="MoonBit executable build", code~)
  }
  let output = stdout.stdout_text() catch {
    error =>
      raise BuildProcessError::InvalidOutput(
        command="MoonBit executable build",
        detail="failed to decode stdout: " + @debug.render(Repr(error)),
      )
  }
  artifact_path_from_build_output(output)
}
