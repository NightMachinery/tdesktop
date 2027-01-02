# Purple agent and feature guide

Read this guide before doing any Purple work. It collects the Purple-specific
project requirements and feature documentation referenced by AGENTS.md and README.md.

## External test tooling

Private build-machine notes live in the private purple-build repo; when it is cloned at ~/.purple-build, see ~/.purple-build/readme.md.

See [Music on Desktop](music.md) for the native library and its local index.

## Build and test

### Build scheduling

Full Purple Telegram desktop and Android application builds may run whenever
the user explicitly authorizes the build and grants access to the machine.
Night scheduling is an option when the user requests it, not a standing time
restriction. Do not leave an active agent waiting for a requested window to
open. The short `purple/test_config.sh` core harness and non-building static
checks may run at any time.

### Build commands and release configuration

Use these Debug commands for development and verification builds. They are not
the macOS installation workflow for the Purple fork. See the macOS rules below
before replacing `/Applications/Purple Telegram.app`.

Never build the Purple Telegram application in the literal CMake `Release`
configuration. It is extremely heavy and is not the packaged configuration
used by this fork. This does not apply to dependency builds whose documented
workflow explicitly requires `Release`, such as the patched Qt build.

### macOS build and install rules

For the Purple fork, distinguish a test build from the installed daily-use
client:

- Development and disposable test bundles use `Debug`.
- `/Applications/Purple Telegram.app` must be built with the default
  `RelWithDebInfo` configuration from `purple/build_app.sh`, then installed
  with `purple/install.sh`. Do not pass `BuildType=Debug` for this target.
- Do not use literal CMake `Release` for the Purple Telegram application;
  `RelWithDebInfo` is the optimized, symbolicated configuration intended for
  an installed Purple client.
- A non-Windows `_DEBUG` build first tries `cExeDir()` as its working directory.
  If an installed app bundle is writable, that can create a fresh `tdata`
  beside the executable and make the app appear logged out even though the
  established account remains under
  `~/Library/Application Support/Purple Telegram/tdata`. Never install a Debug
  bundle over the daily-use Purple app. Give Debug builds a separate
  `BuildPath`, install them to a separate `Target`, pass that same `BuildPath`
  to `purple/install.sh`, and launch them with an explicit isolated `-workdir`.

## Best Practices

1. Use Debug for ordinary development and verification.
2. Use `RelWithDebInfo` for the installed macOS Purple client.
3. Never build the Purple Telegram application in the literal CMake `Release`
   configuration; follow documented configuration requirements for dependency
   builds.

## Sharing the build machine

- Work in your own worktree under the scratch volume. Never switch the
  branch of the owner's main checkout, and never keep a worktree in a folder
  the owner empties at will (a "delete-me" folder).
- Create a self-contained scratch clone when sharing objects with another
  repository. Use `git clone --reference <repo> --dissociate` and verify
  connectivity with `git fsck --connectivity-only` before relying on the clone.
  Treat partial submodule metadata stores as release evidence.
- Several workers share one compiler. Hold the machine-wide compiler hold only
  while compiling or linking, release it during runtime-only test phases, and
  queue with `--wait` rather than asking for a window. Owner-reported bug fixes
  go first.
- For delivery, reuse a build whose source tree and configuration exactly match
  the landed commit instead of rebuilding it.
- Copy a macOS `.app` bundle with `tar` or `ditto`. `scp -r` flattens the
  framework symlinks and the bundle no longer verifies.

## GUI and device testing

For notice routing on a disposable Desktop fixture, configure with
`-DPURPLE_BUILD_NOTICE_TEST_PROBES=ON` and launch the isolated test bundle
with `PURPLE_TEST_NOTICE_PROBES=1`. In the active fixture account window,
`Ctrl+Shift+F9` submits a dialog notice and `Ctrl+Shift+F10` submits an
acknowledgement, including while passcode-locked or with modal keys off.
To test the privacy cover, add Alt (Option on macOS) to either shortcut,
then activate the cover before the probe fires six seconds later. The stock fallback appends
“(stock toast)” to its text. These probes call the in-memory notice router
directly and perform no settings writes or sync. The build option defaults
to off and the probe is omitted in the CMake Release configuration.

A test that only checks behaviour misses ugly UI. Several Purple surfaces (a
plain-text recording strip, unstyled floating-round buttons, a truncated
recording bin, seek labels drawn over a music title) passed functional device
runs and were found by the owner. So:

- Any change to visible UI names the stock component it reuses: the stock
  drawables, colours, shapes, paddings and text styles of this Telegram version,
  not an imitation of them.
- Its device pass includes side-by-side screenshots of the Purple surface and
  the nearest stock equivalent in the same app, in light and dark, with long
  text and one right-to-left check. The review judges that comparison as well as
  the behaviour. "Works" is not "passes".
- A GUI runner looks at a real screenshot after every step and uses judgment.
  Scripts are only for precise timing. Combine each action with its screenshot
  in one call and shrink the screenshot; it halves the turns.
- A runner stops only for real hard rules: session loss, a phone-number or code
  prompt, a deletion, or a broken safety rule. Every other surprise is a result
  to describe. An accidental chat open is closed at once and logged in one line
  without its contents. The test account's "Someone just got access... Is it
  you?" card is expected after a test login: it gets no tap and is not a stop.
  Check what is behind any stop rule before writing it into a brief.
- Launch a desktop test stage only through LaunchServices:
  `open -n "<stage>.app" --env XDG_CONFIG_HOME=<dir>/config --env XDG_CACHE_HOME=<dir>/cache --env XDG_DATA_HOME=<dir>/data --args -workdir <dir>`.
  Without the XDG variables the stage reads and writes the owner's real config.
  Confirm in its log that settings are read from the test directory before
  doing anything else.
- The installed `/Applications` Purple has the same bundle id as every stage.
  Never touch it; act on a stage only by its verified PID, and activate it and
  confirm it is frontmost before every synthetic click, since a click lands on
  whatever is in front.
- A macOS camera is unavailable while the lid is closed; check before reading a
  failed round recording as a product bug.
- Test the fresh-login path at least once for every sync change. A fresh device
  once could not enable sync at all, because the binding cache was written with
  ordinary file modes and the private-directory check refused it.

## Coordinating Purple workers

Lessons from coordinating Codex workers through Paseo on this fork:

- Only an agent's first run notifies its parent when it finishes. After
  every follow-up `paseo send`, arm a waiter (`paseo wait <id>`, then message
  the coordinator), or the coordinator sits idle while the worker has stopped.
  A waiter that watches another machine must report when that machine is
  unreachable instead of retrying silently.
- Land a change once its one review has no P1 findings and the must-pass
  device checks hold; P2 findings become follow-ups. Deliver (install the
  desktop build, send the APK) as soon as it lands; delivery needs no extra
  approval.
- After installing a desktop build into `/Applications`, restart Purple with
  the idle timer instead of asking the owner to (see the next section).
- Write each brief as a file the worker reads, with the exact paths, hashes,
  rules and the result file to write. Copy the accident-handling rules into
  every GUI brief, since a runner treats anything unmentioned as a stop.
- Give each worker its own worktree and build directory, and order compiler
  use by priority instead of letting workers race for it.

## Quitting the fork on macOS: never by name

Several Telegram clients are usually installed side by side, and their names
collide:

    /Applications/Purple Telegram.app   com.tdesktop.PurpleTelegram
    /Applications/Telegram.app          com.tdesktop.Telegram
    /Applications/Telegram_macOS.app    ru.keepcoder.Telegram

`osascript -e 'quit app "Purple Telegram"'` resolves the name through
LaunchServices rather than targeting one bundle, and has quit the user's real
Telegram instead of the fork. Losing someone's messaging client mid-conversation
to a build step is not an acceptable side effect of installing.

Target the bundle identifier, which is unambiguous:

```bash
osascript -e 'tell application id "com.tdesktop.PurpleTelegram" to quit'
```

Or signal explicit pids, matched against the full executable path rather than a
process name:

```bash
Binary="/Applications/Purple Telegram.app/Contents/MacOS/Purple Telegram"
ps -Ao pid=,comm= | awk -v b="$Binary" '$0 ~ b { print $1 }'
```

Do not use `killall Telegram`, `pkill Telegram`, or any `-f` pattern containing
"Telegram": the first two match by short name across every client, and `-f`
additionally matches the shell running the command itself.

Only quit what the current task started. Never quit a client you did not
launch on the assumption that it is "probably the fork".

### Restarting the installed fork after an install

The owner's standing rule: after replacing `/Applications/Purple Telegram.app`,
restart the running fork on an idle timer, on every Mac you installed to, and do
not ask the owner to restart it. Start the timer detached in the same step as the
install:

```bash
nohup purple/restart_when_idle.sh >/tmp/purple-restart.log 2>&1 </dev/null &
# on scion, copy the script over first and run it the same way through ssh
```

The script records the PIDs running the `/Applications` executable (never a
stage or another Telegram client), waits until macOS reports 15 minutes without
keyboard or mouse input (`HIDIdleTime`; pass another number of minutes as its
argument), quits those PIDs through `NSRunningApplication.terminate` (the same
graceful quit the Dock sends, with no Automation prompt), and reopens the
`/Applications` bundle by path. It exits without acting when Purple is not
running or the owner restarts it first, and leaves Purple running if it does not
quit within 60 seconds. Read its log afterwards and report the result.

## The Purple fork

Everything this fork adds beyond upstream lives under `Purple::` and is findable
with `git grep Purple::`. Read the docs before changing any of it:

- **`roadmap.md`** - what the Android port has and what is left
- **`../mac/build.md`** - the packaged macOS build, install and symbolication
- **`premium.md`** - the client-side-only Premium unlocks
- **`defaults.md`** - the values this fork decides differently from
  upstream before anybody configures anything
- **`config.md`** - `settings.toml`, `state.toml`, live reload
- **`work_mode.md`** - presets, lists, visibility and notify gating
- **`proxy_file.md`** - `proxy.toml`, this machine's proxies before login
- **`low_data.md`** - text-only mode for a connection of a few KB/s
- **`search_pins.md`** - people pinned in the search panel's round row
- **`birthday_reminders.md`** - Desktop reminder audiences and exclusions
- **`translation.md`** - per-chat Don't Translate This Chat exclusion
- **`sync.md`** - moving `settings.toml` between installs through
  Saved Messages, and the alternatives that were not built
- **`version.md`** - the Purple version line in Settings and the
  rule for bumping its number
- **`upstream_hooks.md`** - the hook registry: every Purple edit
  in an upstream file, the refactor batch that moves it, and how often
  upstream edits next to it
- **`../remote-build-and-test/readme.md`** - the private build-notes entry point

The parser, the splice engine, the state store and the resolution engine are the
Work Mode core, and they live in the `purple-core` submodule at
`Telegram/ThirdParty/purple_core` so the Android app compiles the very same
sources. Only the platform layer around them is in
`Telegram/SourceFiles/purple/`. Schema and core changes are made in the
purple-core repository, committed and pushed there, and the submodule pointer
bumped here.

`purple/test_config.sh` compiles that core into a standalone harness and runs it
in about a second. Run it after touching the core or anything in
`Telegram/SourceFiles/purple/`; a full app build to test a config change is
never necessary.

### Running every host gate

Before delivering a patch, run the full host gate set on the exact base you
deliver against, and again after any rebase:

```bash
python3 purple/run_host_gates.py --tree <tree> --build-dir <Debug build> \
    --output-dir <dir outside the tree> --compile-wrapper '<hold wrapper>'
```

`purple/host_gates.json` is the canonical list: every static route check and
compiled host test, with each variant. A patch that adds, renames or removes a
driver, a variant, a `purple/test_*.cpp` fixture or a program under
`Telegram/SourceFiles/purple/tests/` updates that list in the same commit. A
program no driver compiles yet is recorded under `undriven` with the reason. The
runner refuses to start while any driver or program is missing from the list,
while a listed file does not exist, or while a configuration of a driver with
several lists fixtures other than the ones its arguments select (a file name in
its arguments, or a flag mapped under `variants`). A variant may name multiple
fixtures when the driver compiles them together. Use `{qt}` for the Qt prefix
when a driver takes it as an argument. `--list` prints the list and
runs only that check.

`purple/test_cases.py --case <name>` builds and runs one program under
`Telegram/SourceFiles/purple/tests/` from the Debug build's recipes: the
production units it needs, the tree's `purple_core` where it uses the core, and
the build's own objects and libraries for the rest. The WebP cases compile a few
production functions on their own (sliced from their files at run time), and a
small Qt program writes a synthetic 512 by 512 WebP and PNG for them, so no
artwork is checked in. Before compiling `webp_paste_cases.mm` the driver checks
that it still uses only a pasteboard it creates by unique name, under a
`QCoreApplication`.

The compiled gates reuse the recipes and objects of an existing Debug build, which
may come from another checkout. The runner keeps that checkout's include roots,
because the build's precompiled header was made from them, and puts in front of
each root an overlay holding the tree's new or changed files there, plus an
`#error` stub for every header the tree deleted. The source each recipe compiles
is always the tree's. The tree needs the `purple_core` submodule populated.

A configuration is STALE, not PASS, when anything it compiled or reused may not
match the tree. Three checks decide it:

- Every compile leaves a dependency file (the runner adds `-MD -MF` where the
  driver does not ask for one). A file read from the build's checkout whose tree
  copy differs or is gone makes the gate STALE. That covers what the overlays
  cannot intercept: a header included from its own directory, a root without an
  overlay, and the precompiled header.
- For every object, archive member and precompiled header the gate linked or
  force-included, and every generated header it read, ninja is asked whether it
  would rebuild it: a dry run (`-n -d explain`) from a copy of `build.ninja`
  outside the build, with no regeneration edge and without the order-only
  dependencies that only order a first build. Any planned step makes the gate
  STALE, and `results.json` lists the steps and ninja's explanations. This is
  ninja's own answer, so a generated header that is behind its `.strings`,
  `.style`, `.palette` or `.tl` source counts too. Only ninja's exact
  "no work to do" is clean: the status format is pinned (`NINJA_STATUS`), and a
  dry run that fails or prints anything of another shape fails the gate. A
  manifest behind its CMake inputs makes every gate that reuses the build STALE.
  The runner learns that from a dry run of `build.ninja` in the same copy, whose
  regeneration edge has lost the `CONFIGURE_DEPENDS` glob check that is dirty on
  every run, so ninja compares the CMake files themselves. A glob that has gained
  files is still visible only to a real build.
- The same reused targets are compared with the tree by content: an input the
  tree changes or deletes, a missing or out-of-date dependency record, or an
  output older than an input. Inputs inside a submodule the tree leaves
  unpopulated count as changed when the build's copy is not at the tree's
  gitlink or has local changes. Changed generator inputs in the tree make every
  gate that reuses the build STALE.

A configuration that reuses the output of a STALE one is STALE too. Refresh the
build and run again; `--accept-stale` counts STALE configurations as passing,
but the summary then starts with `STALE ACCEPTED` and names them.

Automatic-sync, record transport, archive, picker and Wait gates compile the
automatic-sync policy and record codec from the tree under test. They also compare
borrowed core objects' Ninja dependencies against the current core and rebuild
affected units in their
gate output directory. This keeps a read-only Debug build usable after core
changes; all reused inputs still pass the same freshness checks.
The refresh also rebuilds a core unit when one of its core dependencies is newer
than the borrowed object, including when the build and test source paths refer
to the same checkout. Comparing the current file with itself cannot identify
what an older object compiled.

Compiles run one at a time. `--compile-wrapper` is a command prefix around each
compiler or linker call, for example a script that takes a short
`compiler:local` hold, runs `"$@"` and releases it. A compiling gate that makes
no call through it fails. The gates that do not compile run in parallel
(`--jobs`). `--only` and `--skip` select configurations; `--only` also runs
whatever a selected configuration reuses.

The output directory receives `results.json`, with the list's sha256 and length,
the source tree hash, every submodule's state, and the command, exit code,
duration, log path, reused build targets and stale reasons of every
configuration, plus one log per gate. The tree hash is the one
`git add -A && git write-tree` would give, computed without writing to the
repository. Like write-tree, it records a submodule only by its commit, so the
runner also hashes each populated submodule's files as a git tree (`coreHash` for
`purple_core`) and compares that with the tree the gitlink names; a submodule
whose files differ from its gitlink fails the run. Both hashes are taken again at
the end, and a change fails the run too.

The last line is `N/M PASS` followed by the count of every other status, the
number of programs recorded as undriven and the list's hash, where `M` is always
the length of the canonical list. A run that is not clean says so first: `PARTIAL`
for a run of fewer configurations, `STALE ACCEPTED`, and `NOT CLEAN` when a
submodule is not at its gitlink, the tree changed during the run, or the run
stopped. The exit status is 0 only for a complete run in which everything passed
with nothing stale, so a clean run is exit 0 with a last line starting
`M/M PASS`; 2 when everything passed only because of `--accept-stale`, 3 for a
partial run in which every selected configuration passed, and 1 otherwise.

## Feature overview

This Purple fork adds a [pinned music cache action](pinned_music.md)
to the open-chat menu.

This checkout also carries a local macOS fork build, "Purple Telegram", which
installs alongside the official app for development: [docs/mac/build.md](../mac/build.md).
The installed daily-use bundle is `RelWithDebInfo`; Debug bundles use separate
build paths, install targets, and working directories as described in the
macOS instructions.
It unlocks the Premium features that are gated on the client alone
([docs/purple/premium.md](premium.md)), adds Work Mode - named presets that
decide which chats you can see and which may interrupt you
([docs/purple/work_mode.md](work_mode.md)) - and keeps its own settings in
TOML ([docs/purple/config.md](config.md)). Its other fork defaults and the
automatic text-replacement preferences are documented in
[docs/purple/defaults.md](defaults.md). Local passcodes also accept the
English key sequence entered with a Persian keyboard layout, as described in
[docs/purple/passcode.md](passcode.md). Desktop notification preview
exceptions for selected chats are configured in
[docs/purple/config.md](config.md). Account-backed settings sync and future
playlist sync have shared-core and local-state foundations but are not yet
exposed in the clients; see the
[sync plan](account_sync_plan.md). Current requests and follow-up work are
tracked in [docs/purple/backlog.md](backlog.md).

[Modal keyboard shortcuts](keys.md) add optional Normal mode, command search,
and a local toggle for live chat background artwork.

[Call snapshots](call_snapshot.md) compose decoded call video frames into a
local image that can be saved or copied.

## The required hook rule

The upstream hook rule remains in
[AGENTS.md](../../AGENTS.md#keeping-upstream-merges-easy), including its
source-registration, string-registration, and hook-registry requirements.

Message copying and Markdown export are documented in [copy_markdown.md](copy_markdown.md).
Local saving and screenshot behavior are documented in [user_control.md](user_control.md).

The encrypted account archive adapter is described in [archive_storage.md](archive_storage.md).

Magic Purple Sync and its host qualification boundary are described in [sync_chat.md](sync_chat.md). Startup and account status are described in [sync_chat_service.md](sync_chat_service.md).

Local emoji artwork export is described in [emoji_export.md](emoji_export.md).

Marked chooser WebP paste is documented in [webp_paste.md](webp_paste.md).

Voice and round message playback (double-click restart, round size, the
floating round and the private-chat voice queue) is documented in
[media_playback.md](media_playback.md).

Media recording, so far seek back and forward in the player bar, on the
floating round, by shortcut and from the system media controls, and crash-safe
recordings with the Recording bin, is documented in
[media_recording.md](media_recording.md).

Saved voice transcripts and Copy Transcript are documented in
[voice_transcripts.md](voice_transcripts.md).

Forwarding as copies from chats that restrict forwarding is documented in
[forward_copies.md](forward_copies.md).

The opt-in local control socket and standalone Go command are documented in
[control_socket.md](control_socket.md). Reading and changing posts through it is
documented in [agent_posts.md](agent_posts.md).

Account-specific voice and round auto-replies are described in [media_auto_reply.md](media_auto_reply.md).
