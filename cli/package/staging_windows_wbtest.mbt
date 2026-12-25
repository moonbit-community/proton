///|
fn windows_test_spec(
  root : String,
  targets : Array[String],
  sign : Bool,
) -> PackagePlan {
  {
    ..test_staging_plan(root),
    product_name: "Demo App",
    version: "1.0.0",
    formats: targets.map(target => {
      match target {
        "app" => App
        "zip" => Zip
        _ => abort("unsupported test target")
      }
    }),
    output: resolve_path(root, "output with spaces"),
    sign,
    frontend_dist: Some(resolve_path(root, "frontend/dist")),
    resources: [resolve_path(root, "bundle resources/**")],
  }
}

///|
test "Windows signing includes runtime DLLs and configured resource binaries or trees" {
  let root = "fixtures/proton-package-windows-configured-signing"
  let spec = windows_test_spec(root, ["app"], true)
  spec.sign_binaries.push(resolve_path(root, "helpers/worker.exe"))
  spec.sign_binaries.push(resolve_path(root, "seekmoon/**"))
  let targets = windows_package_sign_targets(spec)
  assert_true(targets.contains("cef_process.exe"))
  assert_true(targets.contains("libcef.dll"))
  assert_true(targets.contains("chrome_elf.dll"))
  assert_false(targets.contains("d3dcompiler_47.dll"))
  assert_false(targets.contains("dxil.dll"))
  assert_true(targets.contains("Resources/helpers/worker.exe"))
  assert_true(targets.contains("Resources/seekmoon/**"))
}

///|
test "Windows signing rejects binaries outside the project" {
  let spec = windows_test_spec("/tmp/proton-package", ["app"], true)
  spec.sign_binaries.push("/tmp/worker.exe")
  try ignore(windows_package_sign_targets(spec)) catch {
    InputOutsideBase(path="/tmp/worker.exe") => ()
    _ => abort("expected an outside-project error")
  } noraise {
    _ => abort("expected the signing target to be rejected")
  }
}
