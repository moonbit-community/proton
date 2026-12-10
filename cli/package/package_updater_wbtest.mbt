///|
test "renders a fragment the updater module accepts" {
  let fragment = updater_fragment_json(
    "darwin-arm64", "0.2.0", "2026-08-01T00:00:00Z", "https://example.com/releases/Draw.app.zip",
    234881024L, "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
  )
  // Emitting and decoding are implemented in different modules, so the shape
  // is asserted against the text rather than against the decoder here; the
  // decoder's own tests cover the schema.
  inspect(
    fragment,
    content=(
      $|{
      $|  "schema_version": 3,
      $|  "version": "0.2.0",
      $|  "published_at": "2026-08-01T00:00:00Z",
      $|  "platforms": {
      $|    "darwin-arm64": {
      $|      "kind": "full",
      $|      "url": "https://example.com/releases/Draw.app.zip",
      $|      "size": 234881024,
      $|      "sha256": "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
      $|      "signature": ""
      $|    }
      $|  }
      $|}
      $|
    ),
  )
}

///|
test "leaves the signature empty because signing needs the private key" {
  let fragment = updater_fragment_json(
    "win32-x64",
    "1.0.0",
    "2026-08-01T00:00:00Z",
    "https://example.com/App.zip",
    1024L,
    "0".repeat(64),
  )
  assert_true(fragment.contains("\"signature\": \"\""))
}

///|
test "the emitted fragment decodes with the runtime parser" {
  // Emitting and decoding live in different modules, so a fragment that the
  // runtime cannot read is a realistic failure. Packaging checks it rather
  // than leaving it to be discovered at an installation.
  verify_fragment_decodes(
    updater_fragment_json(
      "darwin-arm64", "0.2.0", "2026-08-01T00:00:00Z", "https://example.com/releases/Draw.app.zip",
      4294967296L, "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
    ),
  )
}

///|
fn decode_failure(fragment : String) -> UpdaterMetadataError {
  verify_fragment_decodes(fragment) catch {
    error => return error
  }
  abort("expected the fragment to be rejected")
}

///|
test "a malformed fragment is caught at package time" {
  let bad_version = updater_fragment_json(
    "darwin-arm64",
    "0.2",
    "2026-08-01T00:00:00Z",
    "https://example.com/app.zip",
    1024L,
    "0".repeat(64),
  )
  assert_true(decode_failure(bad_version) is UndecodableFragment(_))
  let bad_instant = updater_fragment_json(
    "darwin-arm64",
    "0.2.0",
    "2026-08-01 12:00:00",
    "https://example.com/app.zip",
    1024L,
    "0".repeat(64),
  )
  assert_true(decode_failure(bad_instant) is UndecodableFragment(_))
}

///|
test "updater metadata selects an artifact returned by the packager" {
  let artifacts = ["/tmp/Draw.app", "/tmp/Draw.dmg", "/tmp/Draw.app.zip"]
  assert_eq(
    updater_artifact_path(artifacts, "darwin-arm64"),
    Some("/tmp/Draw.app.zip"),
  )
  assert_eq(
    updater_artifact_path(
      ["C:\\dist\\draw.zip", "C:\\dist\\draw-setup.exe"],
      "win32-x64",
    ),
    Some("C:\\dist\\draw-setup.exe"),
  )
  assert_eq(
    updater_artifact_path(["/tmp/Draw.app", "/tmp/Draw.dmg"], "darwin-arm64"),
    None,
  )
  assert_eq(updater_artifact_path(["C:\\dist\\draw.zip"], "win32-x64"), None)
  assert_eq(
    updater_artifact_path(["/tmp/draw.AppImage"], "linux-x64"),
    Some("/tmp/draw.AppImage"),
  )
}

///|
test "percent-encodes spaces and UTF-8 bytes in updater artifact URLs" {
  assert_eq(encode_uri_path_segment("Draw.app.zip"), "Draw.app.zip")
  assert_eq(
    encode_uri_path_segment("开放探索 Preview#1?.app.zip"),
    "%E5%BC%80%E6%94%BE%E6%8E%A2%E7%B4%A2%20Preview%231%3F.app.zip",
  )
  let fragment = updater_fragment_json(
    "darwin-arm64",
    "1.2.3",
    "2026-12-09T00:00:00Z",
    "https://example.com/releases/" +
    encode_uri_path_segment("开放探索 Preview.app.zip"),
    2048L,
    "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08",
  )
  assert_true(
    fragment.contains(
      "\"url\": \"https://example.com/releases/%E5%BC%80%E6%94%BE%E6%8E%A2%E7%B4%A2%20Preview.app.zip\"",
    ),
  )
  verify_fragment_decodes(fragment)
  assert_eq(shell_display_arg("./Draw.app.zip"), "./Draw.app.zip")
  assert_eq(shell_display_arg("./-Preview.app.zip"), "./-Preview.app.zip")
  assert_eq(shell_display_arg("./Budget $5.app.zip"), "'./Budget $5.app.zip'")
  assert_eq(shell_display_arg("./R&D.app.zip"), "'./R&D.app.zip'")
  assert_eq(
    shell_display_arg("./Bob's App.app.zip"),
    "'./Bob'\\''s App.app.zip'",
  )
  assert_eq(
    shell_display_arg("./开放探索 Preview.app.zip"),
    "'./开放探索 Preview.app.zip'",
  )
  let dash_hint = updater_signing_hint("-Preview.app.zip")
  assert_true(
    dash_hint.contains(
      "openssl dgst -sha256 -sign updater.pem -out ./-Preview.app.zip.sig ./-Preview.app.zip",
    ),
  )
  assert_true(dash_hint.contains("xxd -p -c 1024 ./-Preview.app.zip.sig"))
}
