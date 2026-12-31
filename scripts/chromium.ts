#!/usr/bin/env node
/** Build uw from pinned Chromium source with upstream tools. */

import { spawn, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import {
  accessSync, appendFileSync, constants, existsSync, mkdirSync, mkdtempSync, readFileSync,
  readdirSync, realpathSync, rmSync, statfsSync, statSync, writeFileSync,
} from "node:fs";
import { homedir, networkInterfaces, tmpdir, totalmem } from "node:os";
import { delimiter, dirname, isAbsolute, join, relative, resolve, sep } from "node:path";
import { fileURLToPath } from "node:url";
import { parseArgs } from "node:util";
import { PatchSet } from "./patches.ts";
import { SourceLinks } from "./source-links.ts";

export const REPO = fileURLToPath(new URL("../", import.meta.url));
export const CHROMIUM_URL = "https://chromium.googlesource.com/chromium/src.git";
export const DEPOT_TOOLS_URL = "https://chromium.googlesource.com/chromium/tools/depot_tools.git";
export const MARKER = ".uw-chromium-root";
export const MARKER_TEXT = "uw browser Chromium build checkout\n";
export const SYNC_STAMP = ".uw-sync.json";
const CONFIG_SEAL = ".uw-gclient.sha256";
const DEPENDENCY_HISTORY = ".uw-dependencies.json";
const ROOT_PREFIX = "UW_CHECKOUT_ROOT=";
export const OUTPUT = "out/uw";
export const CHECKS_OUTPUT = "out/uw-checks";
export const GIB = 1024 ** 3;
export const WINDOW_VM = "uw-window-tests";
export const COMMAND_CHECK_TEST = "CommandCheckBrowserTest.MANUAL_JudgesTheExamples";
const GUEST_SHARES = "/Volumes/My Shared Files";
const GUEST_CRASH_REPORTS = "find ~/Library/Logs/DiagnosticReports -name 'browser_tests-*.ips'";

export interface Pins {
  version: string;
  chromium_revision: string;
  depot_tools_revision: string;
  macos_sdk_min: string;
  macos_vm_ipsw: string;
}

export interface Layout {
  readonly root: string;
  readonly tools: string;
  readonly source: string;
  readonly output: string;
  readonly binary: string;
}

export interface CommandOptions {
  cwd?: string;
  env?: NodeJS.ProcessEnv;
  timeout?: number;
  input?: string;
  inherit?: boolean;
  rawOutput?: boolean;
}

export type Runner = (command: readonly string[], options?: CommandOptions) => string;

export interface Runtime {
  run: Runner;
  start: (command: readonly string[]) => void;
  env: NodeJS.ProcessEnv;
  platform: string;
  arch: string;
  nodeVersion: string;
  memoryBytes: number;
  freeBytes: (path: string) => number;
  addresses: () => { address: string; netmask: string }[];
  log: (message: string) => void;
}

type Report = (name: string, ok: boolean, detail: string) => void;
type Probe = (name: string, operation: () => string, hint: string) => void;

export class BuildError extends Error {
  readonly exitCode: number;

  constructor(message: string, exitCode = 1) {
    super(message);
    this.name = "BuildError";
    this.exitCode = exitCode;
  }
}

export function execute(command: readonly string[], options: CommandOptions = {}): string {
  const [program, ...args] = command;
  if (!program) throw new BuildError("An executable is required");
  const result = spawnSync(program, args, {
    cwd: options.cwd,
    env: options.env,
    encoding: "utf8",
    input: options.input,
    stdio: options.inherit ? "inherit" : "pipe",
    timeout: options.timeout ?? (options.inherit ? undefined : 30_000),
    maxBuffer: 256 * 1024 * 1024,
  });
  if (result.error || result.status !== 0) {
    const detail = result.error?.message ?? result.stderr?.trim() ?? result.signal ?? "";
    throw new BuildError(
      `${program} failed${result.status === null ? "" : ` with exit ${result.status}`}: ${detail}`,
      result.signal === "SIGINT" ? 130 : 1,
    );
  }
  return options.rawOutput ? result.stdout ?? "" : result.stdout?.trim() ?? "";
}

export function nativeRuntime(): Runtime {
  return {
    run: execute, start: ([program, ...args]) => spawn(program!, args, { stdio: "ignore" }).unref(),
    env: { ...process.env }, platform: process.platform, arch: process.arch,
    nodeVersion: process.versions.node, memoryBytes: totalmem(), log: console.log,
    freeBytes: (path) => { const stat = statfsSync(path); return stat.bavail * stat.bsize; },
    addresses: () => Object.values(networkInterfaces()).flatMap((list) => list ?? []).filter(({ family }) => family === "IPv4"),
  };
}

export function nearestExisting(path: string): string {
  while (!existsSync(path)) path = dirname(path);
  return path;
}

export function checkoutPath(value: string): string {
  const expanded = value === "~" ? homedir() : value.startsWith("~/") ? join(homedir(), value.slice(2)) : value;
  const absolute = resolve(expanded);
  const existing = nearestExisting(absolute);
  const path = resolve(realpathSync(existing), relative(existing, absolute));
  if (/\s/.test(path)) throw new BuildError("Chromium checkout paths must not contain spaces or whitespace", 2);
  return path;
}

// A Mac builds uw for macOS; a Linux host cross-builds it for Windows.
export function layoutAt(root = process.env.UW_CHROMIUM_ROOT || join(REPO, ".chromium"), platform: string = process.platform, output = OUTPUT): Layout {
  const normalized = checkoutPath(root);
  return {
    root: normalized, tools: join(normalized, "depot_tools"), source: join(normalized, "src"), output,
    binary: join(normalized, "src", output, platform === "darwin" ? "uw.app/Contents/MacOS/uw" : "chrome.exe"),
  };
}

export function loadPins(path = join(REPO, "chromium/pins.json")): Pins {
  const raw: unknown = JSON.parse(readFileSync(path, "utf8"));
  const patterns = {
    version: /^\d+\.\d+\.\d+\.\d+$/,
    chromium_revision: /^[0-9a-f]{40}$/,
    depot_tools_revision: /^[0-9a-f]{40}$/,
    macos_sdk_min: /^\d+\.\d+(?:\.\d+)?$/,
    macos_vm_ipsw: /^https:\/\/updates\.cdn-apple\.com\/\S+_[0-9A-Z]+_Restore\.ipsw$/,
  };
  if (typeof raw !== "object" || raw === null || Array.isArray(raw) ||
      Object.keys(raw).sort().join() !== Object.keys(patterns).sort().join()) {
    throw new BuildError(`${path}: expected exactly ${Object.keys(patterns).join(", ")}`);
  }
  const values = raw as Record<string, unknown>;
  const field = (key: keyof Pins): string => {
    const value = values[key];
    if (typeof value !== "string" || !patterns[key].test(value)) throw new BuildError(`${path}: invalid ${key}`);
    return value;
  };
  return {
    version: field("version"), chromium_revision: field("chromium_revision"),
    depot_tools_revision: field("depot_tools_revision"), macos_sdk_min: field("macos_sdk_min"),
    macos_vm_ipsw: field("macos_vm_ipsw"),
  };
}

function syncStamp({ version, chromium_revision, depot_tools_revision, macos_sdk_min }: Pins): string {
  return JSON.stringify({ version, chromium_revision, depot_tools_revision, macos_sdk_min });
}

function atLeast(version: string, minimum: string): boolean {
  if (!/^\d+(?:\.\d+){1,2}$/.test(version)) return false;
  const actual = version.split(".").map(Number);
  const required = minimum.split(".").map(Number);
  for (let index = 0; index < 3; index++) {
    const difference = (actual[index] ?? 0) - (required[index] ?? 0);
    if (difference !== 0) return difference > 0;
  }
  return true;
}

function within(root: string, path: string): boolean {
  const child = relative(root, path);
  return child !== ".." && !child.startsWith(`..${sep}`) && !isAbsolute(child);
}

export function requireOwnedRoot(layout: Layout, create = false): void {
  const marker = join(layout.root, MARKER);
  if (existsSync(marker) && readFileSync(marker, "utf8") === MARKER_TEXT) return;
  if (create && (!existsSync(layout.root) || readdirSync(layout.root).length === 0)) {
    mkdirSync(layout.root, { recursive: true });
    writeFileSync(marker, MARKER_TEXT);
    return;
  }
  throw new BuildError(`${layout.root} is not a managed uw checkout. Choose a dedicated empty --checkout-dir and run sync.`);
}

export function requireCleanWorktrees(
  layout: Layout, run: Runner = execute, extraRoots: string[] = [], checkSource?: () => void,
): void {
  const pending = [layout.source, layout.tools, ...extraRoots];
  const checked = new Set<string>();
  while (pending.length) {
    const path = checkoutPath(pending.pop()!);
    if (!within(layout.root, path)) throw new BuildError(`Dependency path escapes the checkout: ${path}`);
    if (checked.has(path) || !existsSync(join(path, ".git"))) continue;
    checked.add(path);
    const git = ["git", "-C", path];
    // Allow dependency revision drift after interruption; inspect each worktree
    // separately and still reject staged gitlink edits.
    const work = run([...git, "status", "--porcelain", "--untracked-files=normal", "--ignore-submodules=all"], { timeout: 300_000 });
    const staged = run([...git, "diff", "--cached", "--name-only", "--ignore-submodules=none"]);
    if (path === layout.source && checkSource) checkSource();
    else if (work || staged) throw new BuildError(`${path} has local changes. Preserve them before running sync.`);
    for (const entry of run([...git, "ls-files", "--stage", "-z"], { timeout: 300_000 }).split("\0")) {
      if (entry.startsWith("160000 ")) {
        const separator = entry.indexOf("\t");
        if (separator < 0) throw new BuildError(`Invalid gitlink entry in ${path}`);
        pending.push(join(path, entry.slice(separator + 1)));
      }
    }
  }
}

export class Chromium {
  readonly layout: Layout;
  readonly pins: Pins;
  readonly runtime: Runtime;
  readonly patches: PatchSet;
  readonly sources: SourceLinks;

  constructor(layout: Layout, pins: Pins, runtime = nativeRuntime()) {
    this.layout = layout;
    this.pins = pins;
    this.runtime = runtime;
    this.patches = new PatchSet(layout.source, join(REPO, "chromium/patches"),
      join(layout.root, ".uw-patches.json"), this.capture.bind(this), runtime.env);
    this.sources = new SourceLinks(layout.source, REPO);
  }

  environment(): NodeJS.ProcessEnv {
    return {
      ...this.runtime.env, PATH: `${this.layout.tools}${delimiter}${this.runtime.env.PATH ?? ""}`,
      DEPOT_TOOLS_UPDATE: "0", DEPOT_TOOLS_METRICS: "0", DEPOT_TOOLS_DIR: this.layout.tools,
      DEPOT_TOOLS_BOOTSTRAP_PYTHON3: "1", GIT_TERMINAL_PROMPT: "0",
    };
  }

  capture(command: readonly string[], options: CommandOptions = {}): string {
    return this.runtime.run(command, { env: this.runtime.env, ...options });
  }

  run(command: readonly string[], cwd: string): void {
    this.runtime.log(`[${cwd}] ${command.map((value) => JSON.stringify(value)).join(" ")}`);
    this.runtime.run(command, { cwd, env: this.environment(), inherit: true });
  }

  doctor(): boolean {
    let failures = 0;
    const report = (name: string, ok: boolean, detail: string): void => {
      if (!ok) failures++;
      this.runtime.log(`${ok ? "OK" : "FAIL"} ${name}: ${detail}`);
    };
    const probe = (name: string, operation: () => string, hint: string): void => {
      try { report(name, true, operation()); } catch { report(name, false, hint); }
    };
    report("Node.js", atLeast(this.runtime.nodeVersion, "24.13.0"), this.runtime.nodeVersion);
    const mac = this.runtime.platform === "darwin";
    report("Platform", mac || this.runtime.platform === "linux", `${this.runtime.platform} ${this.runtime.arch}`);
    if (!mac && this.runtime.platform !== "linux") return false;
    report("Architecture", (mac ? ["arm64", "x64"] : ["x64"]).includes(this.runtime.arch), this.runtime.arch);
    for (const tool of ["git", "curl"]) {
      probe(tool, () => this.capture([tool, "--version"]).split("\n")[0] ?? "",
        `${tool} is not usable on PATH; check \`${tool} --version\` in your shell`);
    }
    this.runtime.log(`Checkout: ${this.layout.root}`);
    if (mac) this.doctorMac(report, probe);
    else this.doctorWindowsCross(report, probe);
    const existing = nearestExisting(this.layout.root);
    const free = this.runtime.freeBytes(existing) / GIB;
    const required = existsSync(join(this.layout.source, "DEPS")) ? 50 : 100;
    report("Free disk", free >= required, `${free.toFixed(1)} GiB at ${existing}; required >= ${required} GiB`);
    if (mac) this.checkApfs(existing, report);
    report("Memory", true, `${(this.runtime.memoryBytes / GIB).toFixed(0)} GiB; start with --jobs 2 on a 16 GiB machine`);
    return failures === 0;
  }

  private doctorMac(report: Report, probe: Probe): void {
    probe("Xcode", () => {
      const version = this.capture(["xcodebuild", "-version"]);
      this.capture(["xcodebuild", "-checkFirstLaunchStatus"]);
      return version.replaceAll("\n", ", ");
    }, "install/open full Xcode and finish first-launch setup; select it with DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer");
    try {
      const sdk = this.capture(["xcrun", "--sdk", "macosx", "--show-sdk-version"]);
      report("macOS SDK", atLeast(sdk, this.pins.macos_sdk_min), `${sdk}; required >= ${this.pins.macos_sdk_min}`);
    } catch { report("macOS SDK", false, "xcrun could not locate a usable macOS SDK"); }
    probe("Metal compiler", () => this.capture(["xcrun", "metal", "--version"]).split("\n")[0] ?? "",
      "install the Metal Toolchain with `xcodebuild -downloadComponent MetalToolchain`");
  }

  // Chromium's cross build reads Visual Studio and the Windows SDK from a zip
  // packaged once on a Windows machine, and mounts it case-insensitively with
  // FUSE. See .chromium/src/docs/win_cross.md.
  private doctorWindowsCross(report: Report, probe: Probe): void {
    const base = this.runtime.env.DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL ?? "";
    const zips = Object.entries(this.runtime.env)
      .filter(([key, value]) => key.startsWith("GYP_MSVS_HASH_") && value)
      .map(([, value]) => join(base, `${value}.zip`));
    const zip = base ? zips.find((path) => existsSync(path)) : undefined;
    report("Windows toolchain", zip !== undefined, zip ??
      "package Visual Studio and the Windows SDK on a Windows machine, then set DEPOT_TOOLS_WIN_TOOLCHAIN_BASE_URL and GYP_MSVS_HASH_<hash>; see README.md");
    probe("FUSE", () => this.capture(["fusermount", "-V"]).split("\n")[0] ?? "",
      "install FUSE; Chromium mounts the Windows SDK with ciopfs");
  }

  private checkApfs(existing: string, report: Report): void {
    try {
      const device = this.capture(["df", "-P", existing]).split("\n").at(-1)?.split(/\s+/)[0];
      if (!device) throw new BuildError("df returned no filesystem");
      const plist = this.capture(["diskutil", "info", "-plist", device]);
      const filesystem = this.capture(["plutil", "-extract", "FilesystemType", "raw", "-o", "-", "--", "-"], { input: plist });
      report("Filesystem", filesystem === "apfs", `${filesystem} on ${device}; APFS required`);
    } catch { report("Filesystem", false, "could not verify the checkout volume with diskutil/plutil"); }
  }

  requireHost(): void {
    if (!this.doctor()) throw new BuildError("Preflight failed. See README.md#build-host-requirements before retrying.");
  }

  requireJobsForMemory(jobs: number): void {
    // autoninja and gclient sync both scale memory with job count. High job
    // counts on small Macs die to OOM kills that look like flaky builds.
    if (this.runtime.memoryBytes < 24 * GIB && jobs > 2) {
      throw new BuildError(
        `This host has ${(this.runtime.memoryBytes / GIB).toFixed(0)} GiB of memory; ` +
        `use --jobs 2. Higher job counts exhaust memory and fail mid-build.`, 2);
    }
  }

  verifyRepo(path: string, url: string, revision?: string): void {
    if (!existsSync(join(path, ".git")) || !statSync(join(path, ".git")).isDirectory()) {
      throw new BuildError(`${path}: expected a Git checkout; run sync in a dedicated checkout root`);
    }
    const git = ["git", "-C", path];
    if (checkoutPath(this.capture([...git, "rev-parse", "--show-toplevel"])) !== checkoutPath(path)) {
      throw new BuildError(`${path}: unexpected Git root`);
    }
    if (this.capture([...git, "remote", "get-url", "origin"]) !== url) throw new BuildError(`${path}: origin must be ${url}`);
    if (revision && this.capture([...git, "rev-parse", "HEAD"]) !== revision) {
      throw new BuildError(`${path}: revision differs from chromium/pins.json; run sync`);
    }
  }

  configHash(): string {
    return createHash("sha256").update(readFileSync(join(this.layout.root, ".gclient"))).digest("hex");
  }

  verifyConfig(): void {
    const seal = join(this.layout.root, CONFIG_SEAL);
    if (!existsSync(seal) || readFileSync(seal, "utf8") !== this.configHash()) {
      throw new BuildError("The upstream-generated .gclient configuration is unrecorded or changed; preserve it and use a dedicated checkout.");
    }
  }

  verifyCheckout(requireSynced = true): void {
    requireOwnedRoot(this.layout);
    const stamp = join(this.layout.root, SYNC_STAMP);
    if (requireSynced && (!existsSync(stamp) || readFileSync(stamp, "utf8") !== syncStamp(this.pins))) {
      throw new BuildError("Sync has not completed for the current pins. Run sync before building.");
    }
    this.verifyConfig();
    this.verifyRepo(this.layout.tools, DEPOT_TOOLS_URL, this.pins.depot_tools_revision);
    this.verifyRepo(this.layout.source, CHROMIUM_URL, this.pins.chromium_revision);
    const versionFile = join(this.layout.source, "chrome/VERSION");
    const fields = new Map(readFileSync(versionFile, "utf8").split("\n").filter((line) => line.includes("=")).map((line) => {
      const separator = line.indexOf("=");
      return [line.slice(0, separator), line.slice(separator + 1)] as const;
    }));
    const actual = ["MAJOR", "MINOR", "BUILD", "PATCH"].map((key) => fields.get(key) ?? "").join(".");
    if (actual !== this.pins.version) throw new BuildError(`${versionFile}: version ${actual} does not match pin ${this.pins.version}`);
  }

  dependencyRoots(): string[] {
    if (!existsSync(join(this.layout.root, ".gclient_entries"))) return [];
    // Let upstream read its own configuration instead of evaluating it here.
    const output = this.capture([
      join(this.layout.tools, "gclient"), "recurse", "--no-progress", "--jobs", "1", "--scm=git",
      process.execPath, "-e", `console.log('${ROOT_PREFIX}' + JSON.stringify(process.cwd()))`,
    ], { cwd: this.layout.root, env: this.environment(), timeout: 300_000 });
    const roots = output.split("\n").filter((line) => line.startsWith(ROOT_PREFIX)).map((line) => {
      const path: unknown = JSON.parse(line.slice(ROOT_PREFIX.length));
      if (typeof path !== "string") throw new BuildError("Invalid dependency path from gclient");
      return checkoutPath(path);
    });
    if (!roots.includes(this.layout.source)) throw new BuildError("gclient did not report the source checkout; dependency discovery is incomplete");
    return roots;
  }

  recordedRoots(): string[] {
    const history = join(this.layout.root, DEPENDENCY_HISTORY);
    if (!existsSync(history)) {
      if (existsSync(join(this.layout.root, ".gclient_entries"))) {
        throw new BuildError("Dependency history is missing. Preserve this checkout and use a dedicated empty checkout directory.");
      }
      return [];
    }
    const paths: unknown = JSON.parse(readFileSync(history, "utf8"));
    if (!Array.isArray(paths) || paths.some((path: unknown) => typeof path !== "string")) {
      throw new BuildError(`${history}: expected recorded dependency paths`);
    }
    return (paths as string[]).map((path) => checkoutPath(resolve(this.layout.root, path)));
  }

  rememberRoots(roots: string[]): void {
    const paths = [...new Set(roots.map((path) => checkoutPath(path)))].sort();
    for (const path of paths) {
      if (!within(this.layout.root, path)) throw new BuildError(`Dependency path escapes the checkout: ${path}`);
    }
    writeFileSync(join(this.layout.root, DEPENDENCY_HISTORY), JSON.stringify(paths.map((path) => relative(this.layout.root, path))));
  }

  sync(jobs: number): void {
    this.requireHost();
    this.requireJobsForMemory(jobs);
    requireOwnedRoot(this.layout, true);
    const config = join(this.layout.root, ".gclient");
    if (existsSync(config)) this.verifyConfig();
    if (existsSync(this.layout.source)) this.verifyRepo(this.layout.source, CHROMIUM_URL);
    if (existsSync(this.layout.tools)) this.verifyRepo(this.layout.tools, DEPOT_TOOLS_URL);
    const previousRoots = this.recordedRoots();
    const check = (roots: string[] = []): void => requireCleanWorktrees(
      this.layout, this.capture.bind(this), roots, () => { this.sources.check(); this.patches.check(); });
    check(previousRoots);
    this.sources.remove();
    if (existsSync(this.layout.source)) this.patches.unapply();
    if (!existsSync(this.layout.tools)) {
      this.run(["git", "clone", "--depth", "1", DEPOT_TOOLS_URL, this.layout.tools], this.layout.root);
    }
    rmSync(join(this.layout.root, SYNC_STAMP), { force: true });
    this.run(["git", "fetch", "--depth", "1", "origin", this.pins.depot_tools_revision], this.layout.tools);
    this.run(["git", "checkout", "--detach", this.pins.depot_tools_revision], this.layout.tools);
    this.run([join(this.layout.tools, "ensure_bootstrap")], this.layout.tools);
    // Upstream's bootstrap can return zero after a failed package download.
    const runtime = readFileSync(join(this.layout.tools, "python3_bin_reldir.txt"), "utf8").trim();
    const interpreter = resolve(this.layout.tools, runtime, "python3");
    if (!within(this.layout.tools, interpreter)) throw new BuildError("Invalid upstream runtime path");
    accessSync(interpreter, constants.X_OK);
    if (!existsSync(config)) {
      this.run([join(this.layout.tools, "gclient"), "config", "--name", "src", "--unmanaged", CHROMIUM_URL], this.layout.root);
      if (this.runtime.platform !== "darwin") appendFileSync(config, "target_os = ['win']\n");
      writeFileSync(join(this.layout.root, CONFIG_SEAL), this.configHash());
    }
    const knownRoots = [...previousRoots, ...this.dependencyRoots()];
    check(knownRoots);
    // Keep old roots across failed updates and removals from the current DEPS
    // graph, without interpreting upstream's configuration language.
    this.rememberRoots(knownRoots);
    this.run([join(this.layout.tools, "gclient"), "sync", "--no-history",
      "--revision", `src@${this.pins.chromium_revision}`, "--jobs", String(jobs)], this.layout.root);
    this.verifyCheckout(false);
    this.rememberRoots([...knownRoots, ...this.dependencyRoots()]);
    this.patches.apply();
    this.sources.prepare();
    writeFileSync(join(this.layout.root, SYNC_STAMP), syncStamp(this.pins));
    this.runtime.log(`Synced Chromium ${this.pins.version} at ${this.pins.chromium_revision}`);
  }

  prepare(): void {
    this.verifyCheckout();
    this.sources.check();
    this.patches.apply();
    this.sources.prepare();
    this.runtime.log("Prepared uw customizations from chromium/patches/series");
  }

  /**
   * `windows` adds a Windows release's arguments and installer, and numbers the
   * build's last version part `patch` while it builds, per
   * docs/adr/0027-windows-uw-numbers-its-releases-from-chromiums-version.md.
   */
  build(jobs: number, symbols = false, release = false, windows?: { args: string[]; patch: number }): void {
    this.requireHost();
    this.requireJobsForMemory(jobs);
    this.prepare();
    const written = readFileSync(join(REPO, "chromium/args.gn"), "utf8");
    const gnArgs = this.layout.output === CHECKS_OUTPUT ? withChecks(written) : written;
    // Without it, the build is uw dev. See docs/adr/0028-local-builds-are-uw-dev.md.
    const identity = release ? ["uw_release = true"] : [];
    const args = [symbols ? withSymbols(gnArgs) : gnArgs, ...this.hostArgs(symbols), ...identity, ...windows?.args ?? []];
    const version = join(this.layout.source, "chrome/VERSION");
    const unstamped = windows ? readFileSync(version, "utf8") : "";
    if (windows) writeFileSync(version, unstamped.replace(/^PATCH=\d+$/m, `PATCH=${windows.patch}`));
    try {
      this.run([join(this.layout.tools, "gn"), "gen", this.layout.output, `--args=${args.join("\n")}`, "--fail-on-unused-args"],
        this.layout.source);
      this.run([join(this.layout.tools, "autoninja"), "-C", this.layout.output, `-j${jobs}`, "chrome", ...windows ? ["mini_installer"] : []],
        this.layout.source);
    } finally {
      if (windows) writeFileSync(version, unstamped);
    }
    if (!existsSync(this.layout.binary)) throw new BuildError(`Build returned successfully but ${this.layout.binary} is missing`);
    this.runtime.log(`Built ${this.layout.binary}`);
  }

  hostArgs(symbols: boolean): string[] {
    // Windows uw keeps Chromium's log, chrome_debug.log, which Report an Issue
    // asks for. See docs/plans/windows.md.
    if (this.runtime.platform !== "darwin") {
      return ['target_os = "win"', 'target_cpu = "x64"', "chrome_enable_logging_by_default = true"];
    }
    return [
      "use_system_xcode = true",
      ...(this.runtime.arch === "arm64" ? ["use_lld = false"] : []),
      ...(symbols ? ["enable_dsyms = true"] : []),
    ];
  }

  smoke(timeout: number): void {
    this.verifyCheckout();
    this.patches.verify();
    this.sources.verify();
    if (!existsSync(this.layout.binary)) throw new BuildError(`${this.layout.binary} is missing. Run build first.`);
    const version = this.capture([this.layout.binary, "--version"], { timeout });
    if (version !== `uw ${this.pins.version}`) {
      throw new BuildError(`Built browser reported ${version}; expected uw ${this.pins.version}`);
    }
    const html = "<html><body><script>document.body.setAttribute('data-uw-smoke', 'passed');" +
      "document.title = 'uw Chromium smoke';</script></body></html>";
    const profile = mkdtempSync(join(tmpdir(), "uw-chromium-smoke-"));
    let dom: string;
    try {
      dom = this.capture([
        this.layout.binary, "--headless", "--incognito", "--no-first-run", "--no-default-browser-check",
        "--disable-background-networking", "--disable-component-update", "--use-mock-keychain",
        "--disable-features=DialMediaRouteProvider", `--user-data-dir=${profile}`,
        "--dump-dom", `data:text/html,${encodeURIComponent(html)}`,
      ], { timeout });
    } finally { rmSync(profile, { recursive: true, force: true }); }
    if (!dom.includes('data-uw-smoke="passed"')) {
      throw new BuildError(
        "Browser started but the JavaScript/DOM smoke check failed. " +
        "For a crash, record the quit time, then check the newest report: " +
        "ls -lt ~/Library/Logs/DiagnosticReports/uw*.ips | head -3");
    }
    this.runtime.log(`${version}\nPASS: headless navigation and JavaScript in an isolated profile`);
  }

  verify(jobs: number, timeout: number): void {
    this.build(jobs);
    const suites = Object.keys(TEST_SUITES);
    this.run([join(this.layout.tools, "autoninja"), "-C", this.layout.output, `-j${jobs}`, ...suites], this.layout.source);
    this.smoke(timeout);
    for (const [suite, tests] of Object.entries(TEST_SUITES)) {
      this.run([join(this.layout.source, this.layout.output, suite), `--gtest_filter=${tests.join(":")}`], this.layout.source);
    }
    this.runtime.log("PASS: build, smoke test, and the focused Chromium test suites");
  }

  windowTests(args: readonly string[]): void {
    const tests = join(this.layout.source, this.layout.output, "browser_tests");
    if (!existsSync(tests)) throw new BuildError(`${tests} is missing. Build browser_tests first.`);
    const filtered = args.some((arg) => arg.startsWith("--gtest_filter"));
    const run = filtered ? args : [`--gtest_filter=${this.uwWindowTests().join(":")}`, ...args];
    this.requireWindowVm();
    const release = this.holdWindowVm();
    const results = mkdtempSync(join(tmpdir(), "uw-window-tests-"));
    try {
      this.runtime.log(`Starting the ${WINDOW_VM} VM`);
      this.startWindowVm(results);
      try { this.runInWindowVm(run); } finally { this.capture(["tart", "stop", WINDOW_VM], { timeout: 120_000 }); }
    } finally {
      release();
      if (readdirSync(results).length) this.runtime.log(`Crash reports from the VM: ${results}`);
      else rmSync(results, { recursive: true, force: true });
    }
  }

  private uwWindowTests(): string[] {
    const root = join(this.layout.source, "uw");
    const names: string[] = [];
    for (const folder of ["browser", "components"].map((name) => join(root, name)).filter(existsSync)) {
      for (const file of readdirSync(folder, { recursive: true, encoding: "utf8" })) {
        if (!/_browsertest\.(cc|mm)$/.test(file)) continue;
        const text = readFileSync(join(folder, file), "utf8");
        for (const [, suite, test] of text.matchAll(/IN_PROC_BROWSER_TEST_F\(\s*(\w+),\s*(MANUAL_\w+)\s*\)/g)) {
          if (`${suite}.${test}` !== COMMAND_CHECK_TEST) names.push(`${suite}.${test}`);
        }
      }
    }
    if (!names.length) throw new BuildError(`No uw MANUAL_ tests under ${root}. Run pnpm run prepare:chromium to link uw's source.`);
    return names.sort();
  }

  private windowKey(): string {
    return join(this.runtime.env.HOME ?? homedir(), ".ssh", WINDOW_VM);
  }

  private requireWindowVm(): void {
    const setup = "Set it up as README.md#real-window-tests describes.";
    try { this.capture(["tart", "--version"]); } catch { throw new BuildError(`Tart is not installed. ${setup}`); }
    if (!this.windowVmState()) throw new BuildError(`The ${WINDOW_VM} VM is missing. ${setup}`);
    if (!existsSync(this.windowKey())) throw new BuildError(`The SSH key ${this.windowKey()} is missing. ${setup}`);
  }

  private windowVmState(): string | undefined {
    const vms = JSON.parse(this.capture(["tart", "list", "--format", "json"])) as { Name: string; State: string }[];
    return vms.find(({ Name }) => Name === WINDOW_VM)?.State;
  }

  private holdWindowVm(): () => void {
    const lock = join(this.layout.root, ".uw-window-tests.lock");
    let waiting = false;
    for (;;) {
      try {
        writeFileSync(lock, String(process.pid), { flag: "wx" });
        return () => rmSync(lock, { force: true });
      } catch (error) {
        if ((error as NodeJS.ErrnoException).code !== "EEXIST") throw error;
      }
      const owner = lockOwner(lock);
      if (!owner) { pause(200); continue; }
      if (!running(owner)) { rmSync(lock, { force: true }); continue; }
      if (!waiting) this.runtime.log(`Waiting for another window-tests run (process ${owner}) to finish`);
      waiting = true;
      pause(5_000);
    }
  }

  private startWindowVm(results: string): void {
    if (this.windowVmState() === "running") this.capture(["tart", "stop", WINDOW_VM], { timeout: 120_000 });
    const screenshots = this.runtime.env.UW_SCREENSHOT_DIR;
    this.runtime.start([
      "tart", "run", WINDOW_VM, "--no-graphics", "--no-audio", `--dir=src:${this.layout.source}:ro`, `--dir=results:${results}`,
      ...(screenshots ? [`--dir=shots:${resolve(screenshots)}`] : []),
    ]);
  }

  private runInWindowVm(args: readonly string[]): void {
    const ip = this.capture(["tart", "ip", WINDOW_VM, "--wait", "180"], { timeout: 200_000 });
    this.runtime.log(`Waiting for admin to log in at ${ip}`);
    this.waitForLogin(ip);
    const build = this.guest(ip, "sw_vers -buildVersion");
    const pinned = /_([0-9A-Z]+)_Restore\.ipsw$/.exec(this.pins.macos_vm_ipsw)![1];
    if (build !== pinned) {
      throw new BuildError(`The ${WINDOW_VM} VM runs macOS build ${build}; chromium/pins.json pins ${pinned}. ` +
        "Recreate it as README.md#real-window-tests describes.");
    }
    this.guest(ip, `${GUEST_CRASH_REPORTS} -delete`);
    try {
      this.guest(ip, windowTestCommand(this.layout.output, args, Boolean(this.runtime.env.UW_SCREENSHOT_DIR)), true);
    } finally {
      this.guest(ip, `${GUEST_CRASH_REPORTS} -exec cp {} ${quote(`${GUEST_SHARES}/results`)} ';'`);
    }
  }

  private waitForLogin(ip: string): void {
    const deadline = Date.now() + 300_000;
    for (;;) {
      try { this.guest(ip, "who | grep -q '^admin  *console'"); return; } catch {
        if (Date.now() > deadline) {
          throw new BuildError(`The ${WINDOW_VM} VM did not log admin in within 5 minutes. Check its automatic login.`);
        }
      }
      pause(3_000);
    }
  }

  private guest(ip: string, script: string, inherit = false): string {
    const bridge = this.runtime.addresses().find((local) => sameNetwork(ip, local));
    const command = [
      "ssh", ...(bridge ? ["-b", bridge.address] : []), "-i", this.windowKey(), "-o", "IdentitiesOnly=yes", "-o", "StrictHostKeyChecking=no",
      "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=10",
      "-o", "ServerAliveInterval=15", "-o", "ServerAliveCountMax=4", `admin@${ip}`, script,
    ];
    if (!inherit) return this.capture(command, { timeout: 120_000 });
    this.run(command, this.layout.source);
    return "";
  }
}

function sameNetwork(ip: string, { address, netmask }: { address: string; netmask: string }): boolean {
  const number = (value: string) => value.split(".").reduce((total, part) => total * 256 + Number(part), 0);
  return (number(ip) & number(netmask)) === (number(address) & number(netmask));
}

function quote(value: string): string {
  return `'${value.replaceAll("'", `'\\''`)}'`;
}

function windowTestCommand(output: string, args: readonly string[], screenshots: boolean): string {
  return [
    `cd ${quote(`${GUEST_SHARES}/src`)} &&`,
    ...(screenshots ? [`UW_SCREENSHOT_DIR=${quote(`${GUEST_SHARES}/shots`)}`] : []),
    `./${output}/browser_tests`, "--run-manual", "--headful-mode", ...args.map(quote),
  ].join(" ");
}

function lockOwner(lock: string): number {
  try { return Number(readFileSync(lock, "utf8")) || 0; } catch { return 0; }
}

function running(pid: number): boolean {
  try { process.kill(pid, 0); return true; } catch (error) { return (error as NodeJS.ErrnoException).code === "EPERM"; }
}

function pause(milliseconds: number): void {
  Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, milliseconds);
}

const TEST_SUITES = {
  unit_tests: [
    "PageTreeTest.*", "AiProtocolTest.*", "PlacementTest.*", "TintTest.*", "SquircleTest.*", "IconColorTest.*", "VerticalTabStripPrefsTest.*",
    "VerticalTabStripStateControllerTest.*", "ShellHostTest.*", "ShellQuoteTest.*", "ShellSessionTest.*",
    "PageTextTest.*", "AgentProtocolTest.*", "AgentContextTest.*", "SkillsTest.*", "SuggestionsTest.*", "ProvidersTest.*", "FormatsTest.*", "CatalogTest.*",
    "ConnectorConfigTest.*", "McpTest.*", "ConnectorToolsTest.*", "OAuthTest.*", "ShellEnvironmentTest.*", "ConnectorCatalogTest.*", "UsageTest.*", "ChatUsageTest.*",
    "ScheduleTest.*", "ChatSchedulerTest.*", "RunReportTest.*", "ScheduledChatTest.*",
    "CommandCheckTest.*", "ProviderAddressTest.*", "ShellHostPromptTest.*", "ThemeTest.*", "ThemePrefsTest.*",
    "CommandSettingsTest.*", "CommandMessagesTest.*", "SplitLayoutTest.*",
    "BrowsingHistoryHandlerTest.AHandlerThatGoesMidQueryDropsTheReply",
  ],
  browser_tests: [
    "LittleWindowBrowserTest.*",
    "TabOrganizationControllerBrowserTest.*", "AutomaticOrganizerBrowserTest.*", "OrganizerLogBrowserTest.*",
    "UwOrganizationPageBrowserTest.*", "MenuKeysBrowserTest.*", "ReleaseVersionBrowserTest.*", "UpdateBrowserTest.*", "OldBuildBrowserTest.*", "AboutUpdatesBrowserTest.*", "ProblemReportsBrowserTest.*", "WebUIErrorReportsBrowserTest.*", "GoogleRequestsBrowserTest.*", "CodecsBrowserTest.*", "CodecsWithoutAcceleratedDecodingBrowserTest.*", "UwShortcutsPageBrowserTest.*",
    "WindowScreenshotBrowserTest.*", "TintBrowserTest.*", "WindowButtonsBrowserTest.*", "GlassBrowserTest.*", "UwDevBrowserTest.*", "ReadmeScreenshotsBrowserTest.*", "UwSchemeBrowserTest.*", "PageClipboardBrowserTest.*", "UwTerminalBrowserTest.*",
    "UwTerminalMenuBrowserTest.*", "BusyTerminalWarningBrowserTest.*", "WorkingChatWarningBrowserTest.*",
    "AgentEngineBrowserTest.*", "AgentToolsBrowserTest.*", "TabToolsBrowserTest.*", "AgentMemoryBrowserTest.*", "MemoryStoreBrowserTest.*", "RunWindowBrowserTest.*", "ChatRunBrowserTest.*", "ScheduledChatsBrowserTest.*", "ScheduledChatTriggersBrowserTest.*", "ScheduledPageBrowserTest.*", "InboxBrowserTest.*", "WatchCardBrowserTest.*", "AgentLoopBrowserTest.*",
    "UwChatBrowserTest.*", "NewTabBrowserTest.*", "TaskKeysBrowserTest.*", "KeyCardBrowserTest.*", "LinksFromOtherAppsBrowserTest.*", "CommandBarBrowserTest.*", "CommandBarRowsBrowserTest.*", "CommandBarRatesBrowserTest.*", "CommandBarTwoScreensBrowserTest.*",
    "UwProvidersBrowserTest.*", "ConnectorsBrowserTest.*", "PinsBrowserTest.*",
    "WorkspacesBrowserTest.*", "WorkspacesAfterACrashBrowserTest.*", "WorkspaceViewsBrowserTest.*", "MoveTaskMenuBrowserTest.*",
    "OneTabListBrowserTest.*", "OneTabListSwitchedBrowserTest.*", "SpareWindowBrowserTest.*", "WorkspaceListBrowserTest.*",
    "AgentCheckBrowserTest.*", "AgentLanguageCheckBrowserTest.*", "AgentLanguageCheckWithoutCatalogBrowserTest.*", "AgentTerminalBrowserTest.*", "CommandBarForATaskBrowserTest.*",
    "MouseActionsBrowserTest.*", "BranchDragBrowserTest.*", "PageColorsBrowserTest.*", "ThemePickerBrowserTest.*", "UndoShortcutBrowserTest.*",
    "UwChatDarkModeBrowserTest.*", "UwChatSensitiveSiteBrowserTest.*", "UwChatTerminalBrowserTest.*", "WorkspaceReadyBrowserTest.*", "WorkspaceSwipeBrowserTest.*",
    "SharedTabsBrowserTest.*", "SharedTabsFirstLaunchBrowserTest.*", "SharedTabsOffBrowserTest.*", "SharedTabsOrganizerBrowserTest.*", "SharedTabsRestartBrowserTest.*", "TopButtonsBrowserTest.*", "UnloadedTabsBrowserTest.*",
    "WorkspacesOffBrowserTest.*", "BusyTerminalWarningOffBrowserTest.*", "WorkingChatWarningOffBrowserTest.*",
    "MiniPlayerBrowserTest.*", "UwCommandBrowserTest.*", "UwCommandToolsBrowserTest.*", "UwCommandSectionBrowserTest.*",
    "UwCommandConnectorsBrowserTest.*", "UwCommandChatBrowserTest.*", "SplitViewBrowserTest.*",
    "PageTranslationBrowserTest.*", "TranslationEnginesBrowserTest.*", "TranslationUiBrowserTest.*",
    "Seeds/RandomActionsBrowserTest.*",
  ],
} as const;

const descriptions = {
  root: "Print the resolved checkout path without creating it.",
  doctor: "Check the Mac, or the Linux host for Windows builds, without creating a checkout or downloading sources.",
  sync: "Download pinned Chromium and dependencies, then apply uw patches; refuse local source edits.",
  prepare: "Apply the ordered uw patches to a synced checkout without downloading or compiling.",
  build: "Prepare uw customizations, generate build files, and compile the chrome target.",
  smoke: "Verify the built version and run an isolated headless JavaScript/DOM check.",
  verify: "Build, smoke-test, and run the focused Chromium unit and browser test suites.",
  "window-tests": `Run the browser tests that need a real window in the ${WINDOW_VM} VM, off your screen.`,
} as const;

function help(command?: keyof typeof descriptions): string {
  const usage = command ?? "<root|doctor|sync|prepare|build|smoke|verify|window-tests>";
  return `${command ? descriptions[command] : "Build uw from pinned Chromium source with upstream tools."}\n\n` +
    `Usage: node scripts/chromium.ts ${usage} [options]\n` +
    "  --checkout-dir PATH  Dedicated root; defaults to UW_CHROMIUM_ROOT or .chromium/\n" +
    (takesJobs(command) ? "  --jobs NUMBER        Parallel jobs; default: 2\n" : "") +
    (takesTimeout(command) ? "  --timeout SECONDS    Browser command timeout; default: 120\n" : "") +
    (command === "build" ? "  --symbols            Keep symbols for crash reports, as releases do\n" : "") +
    (command === "build" ? "  --release            Build the installed uw, not uw dev, as releases do\n" : "") +
    (takesChecks(command) ? `  --checks             Use ${CHECKS_OUTPUT}, where tests run with Chromium's development checks on\n` : "") +
    (command === "window-tests" ? "  Other options go to browser_tests; without --gtest_filter it runs uw's MANUAL_ tests\n" : "") +
    "  --help, -h           Show this help\n\nExamples:\n" +
    `  node scripts/chromium.ts ${command ?? "doctor"}\n` +
    (command === "window-tests"
      ? "  node scripts/chromium.ts window-tests --gtest_filter='CommandBarBrowserTest.MANUAL_*' --gtest_repeat=100\n"
      : `  node scripts/chromium.ts ${command ?? "sync"} --checkout-dir /Volumes/Build/uw-chromium\n`);
}

function splitPassedArgs(args: readonly string[]): [string[], string[]] {
  const own: string[] = [];
  const passed: string[] = [];
  for (let index = 0; index < args.length; index++) {
    const arg = args[index]!;
    if (arg === "--checkout-dir") own.push(arg, args[++index] ?? "");
    else if (arg.startsWith("--checkout-dir=") || arg === "--help" || arg === "-h" || arg === "--checks") own.push(arg);
    else passed.push(arg);
  }
  return [own, passed];
}

// Releases keep line tables so Sentry can read their crash reports. A Mac
// build adds dSYMs. See docs/plans/distribution.md, "Build flags".
export function withSymbols(args: string): string {
  if (!/^symbol_level = 0$/m.test(args)) throw new BuildError("chromium/args.gn must set symbol_level = 0 for --symbols to replace");
  return args.replace(/^symbol_level = 0$/m, "symbol_level = 1");
}

export function withChecks(args: string): string {
  const off = [/^dcheck_always_on = false$/m, /^enable_dangling_raw_ptr_checks = false$/m] as const;
  if (!off.every((line) => line.test(args))) {
    throw new BuildError("chromium/args.gn must set dcheck_always_on = false and enable_dangling_raw_ptr_checks = false for --checks to turn on");
  }
  return args.replace(off[0], "dcheck_always_on = true").replace(off[1], "enable_dangling_raw_ptr_checks = true");
}

function takesChecks(command?: string): boolean {
  return command === "build" || command === "verify" || command === "window-tests";
}

function takesJobs(command?: string): boolean {
  return command === "sync" || command === "build" || command === "verify";
}

function takesTimeout(command?: string): boolean {
  return command === "smoke" || command === "verify";
}

function positiveInteger(value: string, flag: string): number {
  const number = Number(value);
  if (!/^\d+$/.test(value) || !Number.isSafeInteger(number) || number < 1) {
    throw new BuildError(`${flag} must be a positive integer`, 2);
  }
  return number;
}

export function main(argv = process.argv.slice(2)): number {
  try {
    if (!argv.length || argv[0] === "--help" || argv[0] === "-h") { console.log(help()); return 0; }
    const command = argv[0];
    if (!command || !Object.hasOwn(descriptions, command)) throw new BuildError("Choose root, doctor, sync, prepare, build, smoke, verify, or window-tests. Use --help for examples.", 2);
    const name = command as keyof typeof descriptions;
    const [own, passed] = name === "window-tests" ? splitPassedArgs(argv.slice(1)) : [argv.slice(1), []];
    const { values, positionals } = parseArgs({
      args: own, strict: true, allowPositionals: false,
      options: {
        help: { type: "boolean", short: "h" }, "checkout-dir": { type: "string" },
        ...(takesJobs(name) ? { jobs: { type: "string" as const } } : {}),
        ...(takesTimeout(name) ? { timeout: { type: "string" as const } } : {}),
        ...(name === "build" ? { symbols: { type: "boolean" as const }, release: { type: "boolean" as const } } : {}),
        ...(takesChecks(name) ? { checks: { type: "boolean" as const } } : {}),
      },
    });
    if (positionals.length) throw new BuildError("Unexpected positional argument", 2);
    if (values.help) { console.log(help(name)); return 0; }
    const jobs = positiveInteger(String(values.jobs ?? "2"), "--jobs");
    const timeout = positiveInteger(String(values.timeout ?? "120"), "--timeout") * 1000;
    if (values.checks && (values.symbols || values.release)) throw new BuildError("--checks is for tests; a release is built without it", 2);
    const layout = layoutAt(values["checkout-dir"], process.platform, values.checks ? CHECKS_OUTPUT : OUTPUT);
    if (name === "root") { console.log(layout.root); return 0; }
    const chromium = new Chromium(layout, loadPins());
    if (name === "doctor") return chromium.doctor() ? 0 : 1;
    if (name === "sync") chromium.sync(jobs);
    if (name === "prepare") chromium.prepare();
    if (name === "build") chromium.build(jobs, values.symbols === true, values.release === true);
    if (name === "smoke") chromium.smoke(timeout);
    if (name === "verify") chromium.verify(jobs, timeout);
    if (name === "window-tests") chromium.windowTests(passed);
    return 0;
  } catch (error) {
    console.error(`Error: ${error instanceof Error ? error.message : String(error)}`);
    if (error instanceof BuildError) return error.exitCode;
    return error instanceof Error && "code" in error && String(error.code).startsWith("ERR_PARSE_ARGS") ? 2 : 1;
  }
}

if (import.meta.main) process.exitCode = main();
