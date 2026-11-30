///|
async test "loading preserves path spelling without requiring referenced files" {
  let root = @fs.tmpdir(prefix="proton-project-paths-")
  defer @fs.remove(root, recursive=true)
  let source = @fsutil.path_join(root, "proton.project.json")
  for
    path in [
      @fsutil.path_join(root, "not-created"),
      "C:\\external\\assets",
      "\\\\server\\share\\assets",
      "../frontend",
      "assets\\icon.png",
    ] {
    let config = @proton_config.AppConfig(
      "com.example.paths",
      backend=Some(BackendConfig(path, "app")),
      frontend=Some(FrontendConfig(path=Some(path), dist=Some(path))),
      package_config=Some(
        PackageConfig(
          "Paths",
          "1.0.0",
          icons=[path],
          resources=[path],
          output=path,
          sign=Some(SignConfig(binaries=[path])),
        ),
      ),
    )
    @fs.write_text(
      source,
      config.to_json().stringify(),
      create_mode=CreateOrTruncate,
    )
    let project = load(source)
    assert_eq(project.base_dir, root)
    assert_eq(project.config, config)
  }
}
