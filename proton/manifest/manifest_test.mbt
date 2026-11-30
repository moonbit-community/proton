///|
test "app manifest constructor copies mutable inputs" {
  let windows = [
    @manifest.AppWindowManifest::AppWindowManifest(
      "settings",
      WindowManifest("Settings", 420, 320),
      File("settings.html"),
    ),
  ]
  let manifest = @manifest.AppManifest::AppManifest(
    WindowManifest("Main", 960, 720),
    Html("<html></html>"),
    windows~,
  )

  windows.push(
    AppWindowManifest(
      "later",
      WindowManifest("Later", 320, 240),
      File("later.html"),
    ),
  )
  assert_eq(manifest.windows.length(), 1)
}
