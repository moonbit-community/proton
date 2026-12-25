///|
priv enum WindowsSigningConfig {
  Command(String)
  Certificate(certificate~ : String, password~ : String, timestamp~ : String?)
}

///|
fn windows_app_path(spec : PackageSpec) -> String {
  path_join(spec.output, executable_name(spec.product_name))
}

///|
fn windows_staging_path(spec : PackageSpec) -> String {
  path_join(spec.output, "." + executable_name(spec.product_name) + ".staging")
}

///|
fn windows_zip_path(spec : PackageSpec) -> String {
  path_join(spec.output, executable_name(spec.product_name) + ".zip")
}

///|
fn windows_signing_config_from(
  sign_command : String?,
  certificate : String?,
  password : String?,
  timestamp_url : String?,
) -> WindowsSigningConfig raise WindowsPackagingError {
  let command = match sign_command {
    Some(value) if value.trim().to_owned() != "" =>
      Some(value.trim().to_owned())
    _ => None
  }
  let cert = match certificate {
    Some(value) if value.trim().to_owned() != "" =>
      Some(value.trim().to_owned())
    _ => None
  }
  match (command, cert) {
    (Some(_), Some(_)) =>
      raise InvalidConfiguration(
        detail="set either PROTON_WINDOWS_SIGN_COMMAND or PROTON_WINDOWS_CERTIFICATE, not both",
      )
    (Some(cmd), None) => Command(cmd)
    (None, Some(certificate)) => {
      let timestamp = match timestamp_url {
        Some(value) if value.trim().to_owned().to_lower() == "none" => None
        Some(value) if value.trim().to_owned() != "" =>
          Some(value.trim().to_owned())
        _ => Some("http://timestamp.digicert.com")
      }
      Certificate(certificate~, password=password.unwrap_or(""), timestamp~)
    }
    (None, None) =>
      raise InvalidConfiguration(
        detail="signing requires PROTON_WINDOWS_CERTIFICATE or PROTON_WINDOWS_SIGN_COMMAND",
      )
  }
}

///|
fn windows_signing_config() -> WindowsSigningConfig raise WindowsPackagingError {
  windows_signing_config_from(
    @env.get_env_var("PROTON_WINDOWS_SIGN_COMMAND"),
    @env.get_env_var("PROTON_WINDOWS_CERTIFICATE"),
    @env.get_env_var("PROTON_WINDOWS_CERTIFICATE_PASSWORD"),
    @env.get_env_var("PROTON_WINDOWS_TIMESTAMP_URL"),
  )
}

///|
fn decode_windows_tool_output(output : @process.ProcessResult) -> String {
  @utf8.decode_lossy(output.stdout_binary())
}

///|
async fn run_signtool(args : Array[String], stage : String) -> Unit {
  let output = @process.run(
    "signtool",
    args,
    no_console_window=true,
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    error =>
      raise WindowsPackagingError::ToolFailure(
        stage~,
        detail=@debug.render(Repr(error)),
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise WindowsPackagingError::ToolFailure(
      stage~,
      detail="exit code " +
        code.to_string() +
        ": " +
        decode_windows_tool_output(output),
    )
  }
}

///|
fn format_windows_sign_invocation(command : String, path : String) -> String {
  let quoted = "\"\{path}\""
  if command.contains("{file}") {
    command.replace_all(old="{file}", new=quoted)
  } else {
    "\{command} \{quoted}"
  }
}

///|
async fn run_windows_sign_command(command : String, path : String) -> Unit {
  let invocation = format_windows_sign_invocation(command, path)
  let output = @process.run(
    "cmd",
    ["/d", "/c", "%PROTON_WINDOWS_SIGN_INVOCATION%"],
    extra_env={
      "PROTON_WINDOWS_SIGN_TARGET": path,
      "PROTON_WINDOWS_SIGN_INVOCATION": invocation,
    },
    no_console_window=true,
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    error =>
      raise WindowsPackagingError::ToolFailure(
        stage="sign Windows executable",
        detail=@debug.render(Repr(error)),
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise WindowsPackagingError::ToolFailure(
      stage="sign Windows executable",
      detail="exit code " +
        code.to_string() +
        ": " +
        decode_windows_tool_output(output),
    )
  }
}

///|
async fn sign_windows_executable(path : String) -> Unit {
  guard path_is_file(path) else {
    raise WindowsPackagingError::MissingTarget(path~)
  }
  match windows_signing_config() {
    Command(command) => run_windows_sign_command(command, path)
    Certificate(certificate~, password~, timestamp~) => {
      guard path_is_file(certificate) else {
        raise WindowsPackagingError::InvalidConfiguration(
          detail="Windows signing certificate is missing: " + certificate,
        )
      }
      let args = ["sign", "/fd", "SHA256", "/f", certificate]
      if password != "" {
        args.push("/p")
        args.push(password)
      }
      match timestamp {
        Some(timestamp) => {
          args.push("/tr")
          args.push(timestamp)
          args.push("/td")
          args.push("SHA256")
        }
        None => ()
      }
      args.push(path)
      run_signtool(args, "sign Windows executable")
    }
  }
  verify_windows_executable(path)
}

///|
fn strip_windows_tree_glob(target : String) -> String? {
  let normalized = target.replace_all(old="\\", new="/")
  if normalized.has_suffix("/**") {
    let prefix = normalized[:normalized.length() - 3].to_owned()
    if prefix != "" {
      return Some(prefix)
    }
  }
  None
}

///|
async fn collect_windows_signable_files(
  directory : String,
  out : Array[String],
) -> Unit {
  let entries = @async_fs.readdir(directory) catch {
    error =>
      raise WindowsPackagingError::ToolFailure(
        stage="scan Windows signing tree",
        detail=directory + ": " + @debug.render(Repr(error)),
      )
  }
  entries.sort()
  for entry in entries {
    let child = path_join(directory, entry)
    if path_is_dir(child) {
      collect_windows_signable_files(child, out)
    } else if path_is_file(child) {
      let lower = entry.to_lower()
      if lower.has_suffix(".exe") || lower.has_suffix(".dll") {
        out.push(child)
      }
    }
  }
}

///|
async fn resolve_windows_sign_targets(
  staging : String,
  staged_executable : String,
  configured : Array[String],
) -> Array[String] {
  let targets = [staged_executable]
  for target in configured {
    match strip_windows_tree_glob(target) {
      Some(prefix) => {
        let tree_root = path_join(staging, prefix)
        guard path_is_dir(tree_root) else {
          raise WindowsPackagingError::MissingTarget(path=tree_root)
        }
        let discovered : Array[String] = []
        collect_windows_signable_files(tree_root, discovered)
        for path in discovered {
          if !targets.contains(path) {
            targets.push(path)
          }
        }
      }
      None => {
        let path = path_join(staging, target)
        if !targets.contains(path) {
          targets.push(path)
        }
      }
    }
  }
  targets
}

///|
async fn verify_windows_executable(path : String) -> Unit {
  guard path_is_file(path) else {
    raise WindowsPackagingError::MissingTarget(path~)
  }
  run_signtool(
    ["verify", "/pa", "/all", "/v", path],
    "verify Windows executable",
  )
}

///|
/// Moves a finished artifact from the short temporary work directory into
/// `spec.output` before running `promote`. Falls back to a copy when `%TEMP%`
/// and `spec.output` live on different volumes so the final swap inside
/// `spec.output` stays atomic.
async fn promote_windows_work_artifact(
  work_artifact : String,
  output_staging : String,
  destination : String,
  is_dir~ : Bool,
) -> Unit {
  remove_tree(output_staging)
  errdefer discard_tree(output_staging)
  @async_fs.rename(work_artifact, output_staging) catch {
    _ =>
      if is_dir {
        copy_tree(work_artifact, output_staging)
      } else {
        copy_file(work_artifact, output_staging)
      }
  }
  promote(output_staging, destination)
}

///|
async fn create_windows_zip(
  source : String,
  root_name : String,
  destination : String,
  work_dir : String,
) -> Unit {
  let work_zip = path_join(work_dir, "a.zip")
  remove_tree(work_zip)
  let script =
    #|& {
    #|  [Console]::OutputEncoding = [System.Text.Encoding]::UTF8
    #|  $ErrorActionPreference = "Stop"
    #|  Add-Type -AssemblyName System.IO.Compression
    #|  Add-Type -AssemblyName System.IO.Compression.FileSystem
    #|  $src = [System.IO.Path]::GetFullPath($env:PROTON_PACKAGE_ZIP_SOURCE)
    #|  $dst = [System.IO.Path]::GetFullPath($env:PROTON_PACKAGE_ZIP_DESTINATION)
    #|  $root = $env:PROTON_PACKAGE_ZIP_ROOT
    #|  $prefixLen = $src.TrimEnd('\', '/').Length + 1
    #|  $archive = [System.IO.Compression.ZipFile]::Open($dst, [System.IO.Compression.ZipArchiveMode]::Create)
    #|  try {
    #|    $items = @(Get-ChildItem -LiteralPath $src -Recurse)
    #|    if ($items.Count -eq 0) {
    #|      [void]$archive.CreateEntry("$root/")
    #|    }
    #|    foreach ($item in $items) {
    #|      $rel = $item.FullName.Substring($prefixLen).Replace('\', '/')
    #|      if ($item.PSIsContainer) {
    #|        if (@(Get-ChildItem -LiteralPath $item.FullName).Count -eq 0) {
    #|          [void]$archive.CreateEntry("$root/$rel/")
    #|        }
    #|      } else {
    #|        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
    #|          $archive,
    #|          $item.FullName,
    #|          "$root/$rel",
    #|          [System.IO.Compression.CompressionLevel]::Optimal
    #|        )
    #|      }
    #|    }
    #|  } finally {
    #|    $archive.Dispose()
    #|  }
    #|}
  let output = @process.run(
    "powershell",
    ["-NoProfile", "-NonInteractive", "-Command", script],
    extra_env={
      "PROTON_PACKAGE_ZIP_SOURCE": source,
      "PROTON_PACKAGE_ZIP_ROOT": root_name,
      "PROTON_PACKAGE_ZIP_DESTINATION": work_zip,
    },
    no_console_window=true,
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    error =>
      raise WindowsPackagingError::ToolFailure(
        stage="create Windows zip",
        detail=@debug.render(Repr(error)),
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise WindowsPackagingError::ToolFailure(
      stage="create Windows zip",
      detail="exit code " +
        code.to_string() +
        ": " +
        decode_windows_tool_output(output),
    )
  }
  promote_windows_work_artifact(
    work_zip,
    destination + ".staging.zip",
    destination,
    is_dir=false,
  )
}

///|
async fn package_windows(
  spec : PackageSpec,
  customization : PackageCustomization,
  prepare : async (PackageLayout) -> Unit,
) -> Array[String] {
  guard path_is_file(spec.executable) else {
    raise PackagePlanError::MissingExecutable(path=spec.executable)
  }
  if spec.formats.contains(Nsis) {
    validate_windows_installer_executable(spec)
    if spec.nsis_include is Some(include_path) {
      guard path_is_file(include_path) else {
        raise PackagePlanError::MissingInput(path=include_path)
      }
    }
  }
  let work_dir = @async_fs.tmpdir(prefix="p-")
  defer discard_tree(work_dir)
  let staging = path_join(work_dir, "a")
  ensure_dir(staging)
  let name = executable_name(spec.product_name) + ".exe"
  let staged_executable = path_join(staging, name)
  copy_file(spec.executable, staged_executable)
  copy_payloads(spec, path_join(staging, "Resources"), staging, staging)
  stage_windows_icon(
    spec,
    staged_executable,
    embedded=customization.windows_icon_embedded,
  )
  let layout = PackageLayout::{
    root: staging,
    executable: staged_executable,
    resources: path_join(staging, "Resources"),
    libraries: staging,
    executables: staging,
  }
  prepare(layout)
  if spec.sign {
    let targets = resolve_windows_sign_targets(
      staging,
      staged_executable,
      customization.windows_sign_targets,
    )
    for target in targets {
      sign_windows_executable(target)
    }
    for target in customization.windows_verify_targets {
      verify_windows_executable(path_join(staging, target))
    }
  }
  let outputs : Array[String] = []
  if spec.formats.contains(Zip) {
    let zip = windows_zip_path(spec)
    create_windows_zip(
      staging,
      executable_name(spec.product_name),
      zip,
      work_dir,
    )
    outputs.push(zip)
  }
  if spec.formats.contains(Nsis) {
    create_windows_installer(spec, staging, false, work_dir~)
    outputs.push(windows_installer_path(spec))
  }
  if spec.formats.contains(App) {
    let app = windows_app_path(spec)
    promote_windows_work_artifact(
      staging,
      windows_staging_path(spec),
      app,
      is_dir=true,
    )
    outputs.insert(0, app)
  }
  outputs
}
