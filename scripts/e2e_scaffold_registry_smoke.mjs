#!/usr/bin/env node

import { spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import { setTimeout as sleep } from "node:timers/promises";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const repoRoot = fileURLToPath(new URL("..", import.meta.url));
const cli = process.env.PROTON_REGISTRY_CLI ?? "proton_cli";
const tempDir = process.env.RUNNER_TEMP ?? os.tmpdir();
const tempRoot = fs.mkdtempSync(
  path.join(tempDir, "proton-scaffold-registry-"),
);
const projectDir = path.join(tempRoot, "todo");
const smokeEnv = { ...process.env, PROTON_NO_UPDATE_CHECK: "1" };
for (const name of ["PROTON_RUNTIME_ROOT", "PROTON_RUNTIME_STORE", "PROTON_SUBPROCESS_PATH", "PROTON_CEF_SETUP_BOOTSTRAP"]) {
  delete smokeEnv[name];
}

function moduleVersion(relativePath) {
  if (process.env.PROTON_REGISTRY_VERSION) return process.env.PROTON_REGISTRY_VERSION;
  const source = fs.readFileSync(path.join(repoRoot, relativePath), "utf8");
  const match = source.match(/^version\s*=\s*"([^"]+)"/m);
  if (!match) {
    throw new Error(`${relativePath} is missing its module version`);
  }
  return match[1];
}

function run(command, args, options = {}) {
  console.log(`+ ${command} ${args.join(" ")}`);
  const result = spawnSync(command, args, {
    cwd: options.cwd ?? tempRoot,
    env: smokeEnv,
    encoding: "utf8",
    stdio: options.capture ? "pipe" : "inherit",
    timeout: options.timeout ?? 300000,
  });
  if (result.error) {
    throw result.error;
  }
  if (result.status !== 0) {
    throw new Error(`${command} exited with status ${result.status}`);
  }
  return `${result.stdout ?? ""}${result.stderr ?? ""}`;
}

function verifyInstalledCliVersion() {
  const expected = moduleVersion("cli/moon.mod");
  const output = run(cli, ["--version"], { capture: true }).trim();
  const match = output.match(/^proton_cli\s+(\S+)$/);
  if (!match) {
    throw new Error(`could not parse installed CLI version: ${output}`);
  }
  if (match[1] !== expected) {
    throw new Error(
      `registry smoke requires proton_cli ${expected}, installed ${match[1]}`,
    );
  }
}

function usePublishedRelease() {
  // main's templates use already-published versions. After publication, exercise
  // this release with the normal dependency upgrade command, without overrides.
  for (const [directory, dependency] of [
    ["shared", "contract"],
    ["frontend", "contract"],
    ["frontend", "client"],
    ["frontend", "rabbita"],
    ["backend", "contract"],
    ["backend", "proton"],
  ]) {
    const module = dependency === "proton" ? "proton" : `proton_${dependency}`;
    run("moon", ["-C", directory, "add", "--upgrade", `moonbit-community/${module}@${moduleVersion(`${dependency}/moon.mod`)}`, "--no-update"], { cwd: projectDir });
  }
}

async function verifyRegistryCdp() {
  const consumer = path.join(tempRoot, "cdp-consumer");
  fs.mkdirSync(consumer);
  fs.writeFileSync(path.join(consumer, "moon.mod"), `name = "registry/cdp_smoke"
version = "0.0.0"
import { "moonbit-community/proton_cdp@${moduleVersion("cdp/moon.mod")}" }
preferred_target = "native"
`);
  fs.writeFileSync(path.join(consumer, "moon.pkg"), `import {
  "moonbitlang/core/async",
  "moonbitlang/core/env",
  "moonbit-community/proton_cdp/client",
  "moonbit-community/proton_cdp/page",
}
supported_targets = "+native"
pkgtype(kind: "executable")
options("allow-experimental-packages": true)
`);
  fs.writeFileSync(path.join(consumer, "main.mbt"), `///|
async fn main {
  @async.with_task_group(tasks => {
    let target = @client.parse_cdp_target(@env.args()[1])
    let page = @page.Page::connect(tasks, target)
    assert_eq(page.evaluate("1 + 1"), Json(2))
    println("Registry CDP evaluation passed")
    let browser = @client.connect_cdp_browser_target_with_timeout(tasks, target)
    ignore(@client.cdp_response_result_json(browser.send_schema_command("Browser.close")))
  })
}
`);
  run("moon", ["update"], { cwd: consumer });
  run("moon", ["build", "--target", "native"], { cwd: consumer });
  // Chrome's network service can still flush its cache after the browser exits.
  // Keep that profile outside the scaffold and its failure artifact.
  const profile = fs.mkdtempSync(path.join(tempDir, "proton-registry-chrome-"));
  const log = fs.openSync(path.join(consumer, "chrome.log"), "w");
  const browser = spawn(process.env.PROTON_REGISTRY_CHROME ?? "google-chrome", [
    "--headless=new", "--remote-debugging-port=0", `--user-data-dir=${profile}`,
    "--no-first-run", "--no-default-browser-check", "about:blank",
  ], { stdio: ["ignore", log, log] });
  fs.closeSync(log);
  let launchError;
  browser.on("error", error => { launchError = error; });
  const stopped = new Promise(resolve => browser.on("close", resolve));
  try {
    const portFile = path.join(profile, "DevToolsActivePort");
    const deadline = Date.now() + 60000;
    while (!fs.existsSync(portFile)) {
      if (launchError) throw launchError;
      if (browser.exitCode !== null || browser.signalCode || Date.now() >= deadline) {
        throw new Error(`Chrome did not provide a CDP endpoint (exit=${browser.exitCode}); see ${consumer}/chrome.log`);
      }
      await sleep(100);
    }
    const [port, browserPath] = fs.readFileSync(portFile, "utf8").trim().split(/\r?\n/);
    run("moon", ["run", ".", "--target", "native", "--", `ws://127.0.0.1:${port}${browserPath}`], { cwd: consumer });
    const exit = await Promise.race([stopped, sleep(15000, "timeout", { ref: false })]);
    if (exit !== 0) {
      throw new Error(`Chrome failed to exit after Browser.close (${exit ?? browser.signalCode}); see ${consumer}/chrome.log`);
    }
  } catch (error) {
    // A failed or timed-out smoke must not leave the test browser running.
    if (browser.exitCode === null && !browser.signalCode) browser.kill("SIGKILL");
    await stopped;
    throw error;
  } finally {
    // Actions owns RUNNER_TEMP until job teardown, including any late writes.
    if (!process.env.RUNNER_TEMP) fs.rmSync(profile, { recursive: true, force: true });
  }
}

try {
  verifyInstalledCliVersion();
  if (process.platform === "linux") {
    run("appimagetool", ["--version"]);
  }
  run(cli, [
    "-C",
    tempRoot,
    "new",
    "todo",
    "--author",
    "registry_smoke",
  ]);
  run("moon", ["check", "--target", "js,native", "--diagnostic-limit", "80"], {
    cwd: projectDir,
  });
  usePublishedRelease();
  run(cli, ["-C", projectDir, "build"], { timeout: 900000 });
  run("moon", ["check", "--target", "js,native", "--diagnostic-limit", "80"], {
    cwd: projectDir,
  });
  const format = process.platform === "linux" ? "appimage" : "app";
  const packageArgs = ["-C", projectDir, "package", "--release", "--format", format];
  if (process.platform === "linux") {
    // The scaffold has no default icon; AppImage packaging requires a PNG.
    const icon = path.join(projectDir, "registry-smoke.png");
    fs.writeFileSync(icon, Buffer.from(
      "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAAC0lEQVR4nGNgAAIAAAUAAXpeqz8AAAAASUVORK5CYII=",
      "base64",
    ));
    packageArgs.push("--icon", icon);
  }
  run(cli, [...packageArgs, "--dry-run"], { timeout: 900000 });
  run(cli, packageArgs, { timeout: 900000 });
  await verifyRegistryCdp();
  fs.rmSync(tempRoot, { recursive: true, force: true });
} catch (error) {
  console.error(`Registry scaffold artifacts retained at ${tempRoot}`);
  throw error;
}
console.log("Registry scaffold smoke passed.");
