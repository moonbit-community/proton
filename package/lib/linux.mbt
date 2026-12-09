///|
fn linux_appdir_path(spec : PackageSpec) -> String {
  path_join(
    spec.output,
    "." +
    executable_name(spec.product_name, identifier=spec.identifier) +
    ".AppDir",
  )
}

///|
async fn linux_arch() -> String {
  let output = @process.run(
    "uname",
    ["-m"],
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    error =>
      raise LinuxPackagingError::ToolFailure(
        stage="detect architecture",
        detail=@debug.render(Repr(error)),
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise LinuxPackagingError::ToolFailure(
      stage="detect architecture",
      detail="uname exited with code " + code.to_string(),
    )
  }
  match (output.stdout_text() catch { _ => "" }).trim().to_owned() {
    "x86_64" | "amd64" => "x86_64"
    "aarch64" | "arm64" => "aarch64"
    arch =>
      raise LinuxPackagingError::InvalidConfiguration(
        detail="unsupported AppImage architecture: " + arch,
      )
  }
}

///|
fn linux_desktop_entry(spec : PackageSpec, name : String) -> String {
  let prefix =
    #|[Desktop Entry]
    #|Type=Application
    #|Terminal=false
    #|Categories=Utility;
  let mime_types = if spec.url_schemes.length() == 0 {
    ""
  } else {
    "\nMimeType=" +
    spec.url_schemes.map(scheme => "x-scheme-handler/" + scheme).join(";") +
    ";"
  }
  prefix +
  "\nName=" +
  spec.product_name +
  "\n" +
  "Exec=" +
  name +
  " %U" +
  "\n" +
  "Icon=" +
  name +
  "\n" +
  "X-AppImage-Version=" +
  spec.version +
  mime_types +
  "\n"
}

///|
fn linux_desktop_name(spec : PackageSpec) -> String {
  spec.identifier + ".desktop"
}

///|
fn linux_apprun(name : String, desktop_name : String) -> String {
  let prefix =
    #|#!/bin/sh
    #|HERE="$APPDIR"
  prefix +
  "\nexport CHROME_DESKTOP=\"" +
  desktop_name +
  "\"\nexec \"$HERE/usr/bin/" +
  name +
  "\" \"$@\"\n"
}

///|
async fn package_linux(
  spec : PackageSpec,
  customization : PackageCustomization,
  prepare : async (PackageLayout) -> Unit,
) -> Array[String] {
  guard path_is_file(spec.executable) else {
    raise PackagePlanError::MissingExecutable(path=spec.executable)
  }
  let icon = match first_icon(spec, ".png") {
    Some(icon) => icon
    None =>
      raise LinuxPackagingError::InvalidConfiguration(
        detail="the appimage format requires a PNG icon",
      )
  }
  guard path_is_file(icon) else {
    raise PackagePlanError::MissingIcon(path=icon)
  }
  let appdir = linux_appdir_path(spec)
  remove_tree(appdir)
  errdefer discard_tree(appdir)
  let name = executable_name(spec.product_name, identifier=spec.identifier)
  let bin = path_join(appdir, "usr/bin")
  let resources = path_join(
    appdir,
    customization.linux_resources_path.unwrap_or("usr/share/" + name),
  )
  let libraries = path_join(appdir, "usr/lib")
  for directory in [bin, resources, libraries] {
    ensure_dir(directory)
  }
  let staged_executable = path_join(bin, name)
  copy_file(spec.executable, staged_executable)
  @async_fs.chmod(staged_executable, 0o755)
  copy_payloads(spec, resources, libraries, bin)
  copy_file(icon, path_join(appdir, name + ".png"))
  copy_file(icon, path_join(appdir, ".DirIcon"))
  write_text(
    path_join(appdir, linux_desktop_name(spec)),
    linux_desktop_entry(spec, name),
  )
  let apprun = path_join(appdir, "AppRun")
  write_text(apprun, linux_apprun(name, linux_desktop_name(spec)))
  @async_fs.chmod(apprun, 0o755)
  prepare({
    root: appdir,
    executable: staged_executable,
    resources,
    libraries,
    executables: bin,
  })
  let arch = linux_arch()
  let destination = path_join(
    spec.output,
    name + "-" + spec.version + "-" + arch + ".AppImage",
  )
  let staging = destination + ".staging"
  remove_tree(staging)
  errdefer discard_tree(staging)
  let output = @process.run(
    "appimagetool",
    ["--no-appstream", appdir, staging],
    extra_env={ "ARCH": arch },
    stdout=Collect,
    stderr=DuplicateStdout,
  ) catch {
    error =>
      raise LinuxPackagingError::ToolFailure(
        stage="create AppImage",
        detail=@debug.render(Repr(error)),
      )
  }
  let code = output.exit_code
  guard code == 0 else {
    raise LinuxPackagingError::ToolFailure(
      stage="create AppImage",
      detail="exit code " +
        code.to_string() +
        ": " +
        (output.stdout_text() catch { _ => "non-UTF-8 output" }),
    )
  }
  promote(staging, destination)
  remove_tree(appdir)
  [destination]
}
