import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import test, { before, after } from "node:test";
import { fileURLToPath } from "node:url";
import { iconBytes } from "../scripts/windows_icon_fixture.mjs";

const moduleDir = path.dirname(fileURLToPath(import.meta.url));
const build = fs.mkdtempSync(path.join(os.tmpdir(), "proton-prebuild-"));
after(() => fs.rmSync(build, { recursive: true, force: true }));
const gui = "/SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup";
let wasm, moonrun;

before(() => {
  const result = spawnSync("moon", ["--target-dir", build, "run", "build.mbtx", "--target", "wasm", "--build-only"], {
    cwd: moduleDir, encoding: "utf8",
  });
  assert.equal(result.status, 0, result.stderr);
  [wasm] = JSON.parse(result.stdout).artifacts_path;
  // Resolve moonrun before tests narrow PATH to exercise SDK discovery.
  const binary = process.platform === "win32" ? "moonrun.exe" : "moonrun";
  moonrun = process.env.PATH.split(path.delimiter).map(dir => path.join(dir, binary)).find(file => fs.existsSync(file));
  assert.ok(moonrun);
});

function config(fixture, env = {}) {
  const request = fixture && { icon: fixture.icon, output_dir: path.join(path.dirname(fixture.icon), "target/proton/windows-resources") };
  const result = spawnSync(moonrun, [wasm], {
    cwd: moduleDir,
    env: { ...process.env, MOON_HOST_OS: "windows", MOON_HOST_ARCH: "x86_64",
      MOON_MOD: path.join(moduleDir, "moon.mod"), MOON_BUILD_DIR: path.toNamespacedPath(fixture?.buildDir ?? build),
      PROTON_WINDOWS_APP_RESOURCE: JSON.stringify(request), ...env },
    input: "not a JSON payload", encoding: "utf8",
  });
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error(result.stderr + result.stdout);
  return JSON.parse(result.stdout);
}

function appFlags(request, env) {
  return config(request, env).link_configs.find(entry => entry.package === "moonbit-community/proton").link_flags;
}

function fixture(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), "proton icon 测试 "));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const buildDir = fs.mkdtempSync(path.join(root, "prebuild-"));
  return { icon: path.join(root, "application icon.ico"), buildDir };
}

test("bootstrap reads the environment without parsing stdin", () => {
  assert.deepEqual(config(null, { PROTON_CEF_SETUP_BOOTSTRAP: "1" }), { vars: {}, link_configs: [] });
});

test("no icon needs no SDK and keeps the GUI subsystem", () => {
  const withoutIcon = config(undefined);
  assert.equal(withoutIcon.link_configs.find(entry => entry.package === "moonbit-community/proton").link_flags, gui);
  const ffi = withoutIcon.link_configs.find(entry => entry.package.endsWith("/internal/native/ffi"));
  assert.match(ffi.link_flags, /\bdelayimp\.lib\b/);
  assert.match(ffi.link_flags, /\/DELAYLOAD:libcef\.dll\b/);
  assert.equal(appFlags(null), gui);
});

test("missing icon and missing SDK report the unavailable input", t => {
  const request = fixture(t);
  assert.throws(() => config(request), /application icon\.ico/);
  fs.writeFileSync(request.icon, iconBytes(255));
  assert.throws(() => config(request, { PATH: "", WindowsSdkDir: "", "ProgramFiles(x86)": "" }), /rc.exe from the Windows SDK/);
});

test("compiler discovery honors PATH and numeric SDK versions", { skip: process.platform === "win32" }, t => {
  const request = fixture(t);
  const sdk = path.dirname(request.icon);
  for (const version of ["10.0.9.0", "10.0.10.0"]) {
    const dir = path.join(sdk, "bin", version, "x64");
    fs.mkdirSync(dir, { recursive: true });
    fs.writeFileSync(path.join(dir, "rc.exe"), `#!/bin/sh\nprintf '%s' '${version}' > app.res\n`, { mode: 0o755 });
  }
  for (const [i, [env, expected]] of [
    [{}, "10.0.10.0"],
    [{ WindowsSDKVersion: "10.0.9.0\\" }, "10.0.9.0"],
    [{ PATH: path.join(sdk, "bin", "10.0.9.0", "x64") }, "10.0.9.0"],
  ].entries()) {
    fs.writeFileSync(request.icon, iconBytes(i));
    appFlags(request, { PATH: "", WindowsSdkDir: sdk, WindowsSDKVersion: "", ...env });
    const resource = cachedResource(request);
    assert.equal(fs.readFileSync(resource, "utf8"), expected);
  }
});

function cachedResource(request) {
  const key = createHash("sha256").update("proton-windows-icon-v1\0").update(fs.readFileSync(request.icon)).digest("hex");
  return path.join(request.buildDir, key + ".res");
}

test("real SDK embeds Unicode icon paths and reuses content-keyed resources", { skip: process.platform !== "win32" }, t => {
  const request = fixture(t);
  fs.writeFileSync(request.icon, "not an ICO");
  assert.throws(() => config(request), /Windows icon compilation failed for .*application icon\.ico/);
  assert.deepEqual(fs.readdirSync(request.buildDir), []);
  const outputs = [];
  for (const color of [255, 128]) {
    fs.writeFileSync(request.icon, iconBytes(color));
    const configWithIcon = config(request);
    const output = cachedResource(request);
    const quoted = `"${output.replaceAll("\\", "/")}"`;
    const app = configWithIcon.link_configs.find(entry => entry.package === "moonbit-community/proton");
    assert.equal(app.link_flags, `${gui} ${quoted}`);
    const ffi = configWithIcon.link_configs.find(entry => entry.package.endsWith("/internal/native/ffi"));
    assert.ok(!ffi.link_flags.includes(quoted));
    assert.ok(fs.statSync(output).size > 0);
    assert.equal(appFlags(request, { PATH: "", WindowsSdkDir: "", "ProgramFiles(x86)": "" }), app.link_flags);
    outputs.push(output);
  }
  assert.notDeepEqual(fs.readFileSync(outputs[0]), fs.readFileSync(outputs[1]));
  assert.deepEqual(fs.readdirSync(request.buildDir).sort(), outputs.map(file => path.basename(file)).sort());
});
