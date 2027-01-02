# Upstream hooks

The semantic keyboard hint hooks in `ui/controls/delete_message_context_action.cpp`,
`history/history_inner_widget.cpp` and `history/view/history_view_context_menu.cpp`
mark native deletion actions when their producers create them. Purple’s hint
menu reads the role for each eligible action independently of its translated title.
Custom action rows still use the existing menu eligibility checks.

Upstream tdesktop is merged into this fork again and again. Every line Purple
changes in an upstream file can conflict in a later merge, so AGENTS.md
("Keeping upstream merges easy") allows only hooks there. Much older Purple
code still sits inside upstream files, and a series of refactor batches (B1 to
B19) is moving it out.

This file is the hook registry. For every upstream file the fork changes it
records what Purple does there today, which batch moves it, what that batch
leaves behind, and how often upstream edited next to it. A batch that changes
an upstream file updates its entry here in the same commit, together with the
feature doc's "Upstream hooks" section. `purple/upstream_report.sh` produces
the numbers.

## Call snapshot

- `calls/group/calls_group_call.h` and `calls/group/calls_group_call.cpp`:
  `GroupCall::TrackQuality()` exposes the current endpoint quality request.
  [Call snapshot](call_snapshot.md#upstream-hooks) uses it to restore each
  request after a temporary boost.

## Modal keyboard shortcuts and chat backgrounds

- `media/view/media_view_overlay_widget.cpp` registers the viewer window,
  its existing `findWindow(false)` lookup and its minimize action with
  `Purple::TrackMxViewer`. M-x can then activate the originating account
  window without closing the viewer or switching accounts.
- `core/application.cpp` and `.h`: key admission, shortcut override, paired key
  release, window deactivation, and IME hooks delegate to Purple's per-window
  state. The Customize hook in `Application::eventFilter()` routes key
  presses, releases, shortcuts, and IME events for its controls through the
  Purple filter before global chat shortcuts. Focused fields retain native
  editing and IME composition. Key presses still update idle state and emit
  the usual activity event. Shortcut override also lets focused, editable
  playlist rows claim Alt+Up/Down. The playlist hook accepts delivery through
  the owning native window on macOS. While Purple's privacy screen is active, `unreadBadge()`
  reports 0, `unreadBadgeChanges()` merges privacy transitions, `tg://` URLs
  and separate-window navigation are gated, new windows inherit the privacy
  overlay, and `closeMediaViewAndPanelsForPrivacy()` closes media view and call
  panels.
- `mainwindow.cpp` and `window/main_window.cpp`: attaches Purple's modal status
  line and docked which-key drawer in `finishFirstShow()`, reserves the
  status-bar height beneath `_main` in `updateControlsGeometry()`, forwards OS
  fullscreen changes, and gives full-height layers precedence over the modal chrome. It raises the
  privacy overlay last when active and unlocked (covering layers and media
  preview while keeping passcode/setup-email locks and their boxes on top),
  blocks `handleStartFiles()` while active, and replaces the window title with
  `Clock`.
- `platform/mac/main_window_mac.mm`: consumes already claimed single-shot
  repeats before Cocoa can reinterpret them as text after a focus or mode change.
- `mainwidget.h`, `mainwidget.cpp`, `window/window_filters_menu.h`, and
  `window/window_session_controller.*`: keeps the chat list and folder strip
  available in Zen fullscreen and hides the third column. The Zen chat-list
  toggle also hides the folder strip and its side shadow. Its resized width
  is temporary. Each layout pass refreshes the modal status segments from
  the live widget bounds and divider positions.
- `history/view/history_view_top_bar_widget.cpp`: adds the Zen chat list action
  and passes the live header menu to the Delete my messages action hook.
- `window/window_adaptive.*`: uses normal bubble and date alignment in
  fullscreen. The measured layout still controls the availability of the
  saved adaptive setting.
- `window/notifications_manager.cpp`, `media/view/media_view_overlay_widget.cpp`,
  `media/system_media_controls_manager.cpp`, `tray.cpp`,
  `tray_accounts_menu.cpp`, and `platform/mac/global_menu_mac.mm`: suppresses
  notification previews and notification-click chat navigation, closes PiP,
  clears OS Now Playing metadata without stopping playback, hides tray account
  actions, and disables macOS global menu actions while Purple's privacy screen
  is active.
- `platform/platform_current_geo_location.h`,
  `platform/mac/current_geo_location_mac.mm`, and `Telegram.plist`: expose
  the macOS location permission status and one-shot lookup for the privacy
  cover, a separate explicit address lookup, and the location-use explanation.
  The macOS adapter accepts both authorized states and bounds the one-shot
  request to 30 seconds. An authorized lookup waits through transient
  undetermined callbacks without requesting permission again. The first
  no-fix error can start an IP lookup while the system request continues.
- `window/window_session_controller.cpp`: records chat visits for the local
  recency palette. `boxes/peer_list_box.*` allows the palette to sort search
  results while preserving the selected row.
- `core/shortcuts.h`: declares the existing pause-aware dispatch overload so
  modal commands can use Telegram's contextual shortcut handlers.
- `dialogs/dialogs_widget.*` and `history/history_widget.*`: focus eligibility
  adapters expose the existing dialogs cursor and eligible history controls.
- `dialogs/dialogs_widget.*` and `dialogs/dialogs_inner_widget.*`: expose the
  visible dialogs list and its keyboard-selected entry to open or preview
  the same row from another pane.
- `dialogs/dialogs_inner_widget.h` and `info/media/info_media_list_widget.h`:
  admit the hint adapters to the stock row geometry and identity checks.
- `platform/mac/main_window_mac.mm`: keeps the preliminary typing notification
  from moving focus to search while Normal mode owns the chat list.
- `history/history_inner_widget.*`: visible message enumeration and geometry
  notifications for labels. The history widget exposes its current message list
  and allows the selection top bar to update while preserving focus.
- `history/view/history_view_{chat,pinned,scheduled}_section.*` and
  `history/view/controls/history_view_compose_controls.*`: explicit nested
  section and composer focus admission, with the chat section preserving
  focus during hint selection.
- `history/history_widget.h`, `history/view/history_view_chat_section.h`,
  `history/view/history_view_scheduled_section.h`, and
  `history/view/controls/history_view_compose_controls.h` grant the attachment
  shortcut access to the native pickers and their attachment controls. That
  access also locates the composer anchors for the status text.
- `history/view/history_view_list_widget.*`: visible enumeration, layout
  cancellation and focus preservation for hint selection.
- `history/view/history_view_message.*` and `iv/markdown/iv_markdown_article*`:
  expose the rendered text geometry for plain and rich message link hints,
  including clipping by collapsed details and scrollable article blocks.
- `history/history_inner_widget.cpp` and `history/view/history_view_list_widget.cpp`:
  accept an explicit hinted item in the native keyboard context menu path.
- `history/history_inner_widget.cpp` and `history/view/history_view_context_menu.*`:
  give the hint actions access to the native message menu before popup and
  defer read receipt and reaction metadata lookups to the full native menu.
- `dialogs/dialogs_inner_widget.*` and `window/window_filters_menu.*`: give the
  hint actions access to the native chat, Archive, and folder menu builders.
- `window/section_widget.cpp`: repaint subscription and an early solid-color
  paint for live history when wallpaper artwork is hidden.
- `window/window_session_controller.cpp`: applies the live chat style through
  Purple so date and service chips can adapt to the flat background.
- `window/window_main_menu.cpp`: passes the stock account toggle and list to
  the modal main menu navigation.
- `settings/settings_key_navigation.*`: exposes selection of the first
  eligible row inside a subsection for entering the expanded account list.
- `ui/boxes/calendar_box.cpp`: moves the stock date highlight and reuses
  the validated single-date callback for keyboard selection. The calendar
  keeps its existing month keys and mouse date-range selection.
- See [keys.md](keys.md).

## Passcode auto-lock during calls

- `core/application.cpp` uses Purple's call activity in
  `Application::checkAutoLock()`. `StartAppServices()` attaches the
  call-state subscriptions and `FinishAppServices()` disconnects them
  before window teardown. The idle clock used for presence and screen
  time measures keyboard and mouse input.

## macOS passcode unlock

- `window/window_lock_widgets.cpp`: sends system unlock requests through
  Purple's native focus check. The visible lock window must be the AppKit
  key window in the active application when the deferred request runs.
  The request names the glyph slot laid out by Purple’s passcode cover.
  Apple’s view attaches there after macOS confirms availability. One
  request can be pending across all Purple windows. Typing, submitting the
  passcode, Escape and opening the logout confirmation cancel that request.
  The stock masked field, Submit handler and confirmation use a compact
  Purple layout over the privacy canvas.
- `settings/sections/settings_local_passcode.cpp` offers the system unlock
  toggle on macOS when the embedded Touch ID or Apple Watch path is available.
- `core/application.cpp` begins the dashboard transition before setting
  the app lock flag and finishes it after the real unlock restores all
  windows. The flag, lock timers, passcode derivation and bad-try counters
  stay in their existing paths.
- `mainwindow.cpp` skips a slide capture and retains the current section stack
  when moving between the privacy dashboard and the passcode strip.

## Purple control socket

- `core/sandbox.cpp`: remove only the CTRL include and command branch;
  upstream CMD, OPEN and XDG activation routes stay in place.
- `core/external_control.cpp` and `.h`: removed with their
  `Telegram/CMakeLists.txt` registrations. Window routing and local consent
  live under Purple; no new implementation enters upstream files. Upstream
  v7.3.3 grew these files into its own local control socket (proxy, lock and
  theme commands); the fork keeps them deleted, so each merge deletes them
  again and drops the CTRL branch upstream adds to `sandbox.cpp`. Moving
  Purple's commands onto upstream's channel instead is a backlog item.
- The existing Purple startup and settings hooks call the owned control service.
  New source registration is in `Telegram/cmake/purple.cmake`. See
  [control_socket.md](control_socket.md).

## Marked chooser WebP paste

- `core/mime_type.cpp` and the existing chat/confirmation admission checks call
  Purple for a valid Qt-produced marker, without reading a file at Check time.

- `history/history_widget.cpp`, `history/view/history_view_chat_section.cpp`,
  `history/view/history_view_scheduled_section.cpp`, `boxes/send_files_box.cpp`:
  one Purple include and an early marked-paste preparation call before ordinary
  URL/image handling.
- `ui/chat/attach/attach_prepare.h`: one false-default per-file original-byte
  extension flag. `ui/chat/attach/attach_prepare.cpp` calls Purple when grouping
  files and recognizing immutable stickers, so each marked sticker forms its own
  send group and remains outside photo albums. Its existing non-groupable type
  supplies slow-mode and editor admission. Caption visibility follows sticker
  policy, and the confirmation uses a sticker preview with either checkbox.
- `apiwrap.cpp`: one Purple include and per-file upload-type hooks in normal
  sending and media replacement. `data/data_chat_participant_status.cpp`
  selects the marked file's sticker permission through Purple before ordinary
  restriction handling.
- `storage/storage_media_prepare.cpp`: one Purple include and a guard preserving
  marked original bytes at the editor-modification boundary. Decisions and byte
  validation live in `purple_webp_paste*`; see [webp_paste.md](webp_paste.md).

## Custom emoji artwork export

- `main/main_account.cpp`: one Purple header and calls before ordinary and forced
  logout revoke the local emoji export immediately. Preference, primary-session,
  passcode, queue, rendering and publication decisions live in
  `purple/purple_emoji_export.*`; see [emoji_export.md](emoji_export.md).

## Playlist account lifecycle

- `main/main_account.cpp` starts local Music indexing for incoming tracks
  after the account session is available. The Music index service checks
  folder membership, route, visibility, and the exact stored source.

- `main/main_account.cpp`: one Purple include and one call before each ordinary
  and forced logout revoke playlist worker authority immediately. Queued edits,
  store closure and callback lifetime checks live in `purple_playlists_service`
  and `purple_playlists_worker`; see [playlists.md](playlists.md).

## Birthday reminders

- `dialogs/suggestions/suggestion_birthday_contacts.cpp` delegates the
  audience, recipient selection and dismissal to Purple while retaining the
  stock chat-list banner. `dialogs/dialogs_top_bar_suggestion.cpp` re-evaluates
  that banner when the account's reminder rules change.
- `history/history_widget.cpp` and
  `history/view/controls/history_view_compose_controls.cpp` use the same rule
  for the birthday-triggered gift button in both composers.

## Half-page list motion

- `dialogs/dialogs_inner_widget.cpp` applies the shared half-page step to the
  stock chat list, archive and forum list.

## Popup menu hints

- `ui/controls/delete_message_context_action.cpp` tags both delete rows as
  destructive and gives the timed row the label used by keyboard hints.
- `Telegram/lib_ui/ui/widgets/menu/menu_action.h` exposes the normal row icon
  so Purple's keyboard menu can render the same icon as the popup.

## Recipient picker visibility

- `boxes/peer_list_box.cpp` shares the modal filter entry and exit keys with
  the chat palette and searchable peer pickers. The handler receives the
  chat-palette classification so pressing Escape closes it directly. A row
  refresh hook preselects the first eligible match until the user moves the
  cursor. The header grants the picker helper access to the visible rows and viewport.

- `boxes/share_box.cpp`: candidate guards for default, folder-filtered and server
  search sources, plus two calls and a friend declaration for the owned share
  refresh bridge. The bridge preserves visible selection while rebuilding indexes.
  The inline destination grid checks visibility before opening and when filtering.
- `boxes/share_topic_grid.cpp` filters community members, checks visibility
  when accepting a selection, and closes or refreshes the grid when policy changes.
- `boxes/peer_list_controllers.cpp` and `.h`: recipient-only registration, shared
  rebuild/append/search guards and narrow friend access for the owned bridge.
  Other chat-list controllers, including privacy/filter editors, retain their
  existing behavior. Cached recipient search is replayed after visibility changes.
  The shared forum-topic picker checks the active policy both when listing a
  topic and when accepting it, including callers without a filter. It closes
  if the parent becomes hidden.
- `window/window_peer_menu.cpp`: both real forward/recipient controller click
  routes recheck picker visibility, including their multi-select overrides.
  Filter and selection-event hooks keep the current folder and Send controls
  consistent when a visibility refresh removes checked rows.
- `boxes/peer_list_box.cpp` and `.h`: a narrow friend/call lets the owned bridge
  dismiss a recipient row's context menu before removal, so no menu action keeps
  a dangling row pointer. Other list controllers are unaffected.
- `boxes/peers/choose_peer_box.cpp` and `add_bot_to_chat_box.cpp`: register the
  bot-requested destination and Add Bot to Chat pickers and guard row eligibility.
  The bot-requested picker's deselection hook also clears its submitted selection
  and updates the selected count when a hidden row is unchecked.
- Decisions, source projection and ActiveChanges reconciliation live in
  `purple/purple_picker.*`; no rating, pin, contact or raw source list is changed.
  Topic, Saved Messages sublist and community child pickers use that predicate
  too, and close when their addressed parent becomes globally hidden.

### Remaining recipient routes

- `boxes/peers/choose_peer_box.cpp`: use the owned confirmation wrapper and
  revalidate the single-peer and newly created peer callbacks.
- `boxes/peers/add_bot_to_chat_box.cpp` and `.h`: register management sections,
  fence rights lookups to the exact request target, and pass the owned action
  guard through confirmations and admin editors. One friend grants the bridge
  narrow cancellation access. The final Add Bot entry also checks visibility.
- `boxes/peers/edit_participants_box.cpp` and `.h`: an optional action guard
  follows recipient admin saves, migration, fallback participant addition and
  retry. Guarded community promotion confirmations close on visibility changes.
  Other callers omit the guard and retain their existing policy.
- `boxes/peer_list_controllers.cpp` and `.h`: opt community members and recipient
  contacts into the owned refresh bridge, grant it contact rebuild access, and
  revalidate community/topic/sublist clicks against their supplied child policy.
  The community-to-topic construction also installs the owned child watcher.
- `boxes/peer_list_box.cpp`: three admission hooks cover append, prepend and
  search rows only for registered recipient controllers. Existing context-menu
  teardown now includes those controllers before their row is removed.
- `window/window_peer_menu.cpp`: direct media-drop topic and sublist children
  receive the owned filter, watcher and final-dispatch visibility check.
- `boxes/star_gift_box.cpp` and `.h`, and `boxes/gift_credits_box.cpp`: opt only
  recipient uses into contact/custom-list refresh and guarded callbacks. The
  optional star-gift recipient flag fences asynchronous preparation and the
  owned gift box; direct gift entry points retain their default behavior.

- `boxes/star_gift_auction_box.cpp` and `.h`, `boxes/star_gift_resale_box.cpp`
  and `.h`, and `boxes/transfer_gift_box.cpp` and `.h`: optional scoped-show
  arguments carry the recipient action through auction, resale and transfer
  children and their asynchronous continuations. The free transfer retry uses
  the same show. Direct callers retain the default show.
- `boxes/star_gift_box.cpp` and `.h`: gift list and upgrade arguments carry the
  show; a scoped Send Gift entry preserves existing direct call signatures.
  Final gift/form operations check admission and gift invoices retain it.
- `payments/payments_form.h` and `.cpp`: optional gift invoice guards are
  checked by both password and ordinary submit entry points.
- `payments/payments_checkout_process.cpp`: the owned watcher closes a guarded
  checkout when its recipient action is revoked.
- `payments/payments_non_panel_process.cpp` and `.h`: the optional show follows
  non-panel gift payments into balance prompts.
- `boxes/send_credits_box.cpp`: the final stars-form request checks the invoice
  guard, including callbacks resumed after a balance prompt.
- `settings/settings_credits_graphics.cpp`: credit-option invoices retain their
  show admission and resale children preserve the supplied show.

All policy, request ownership and row reconciliation remain in
`purple/purple_picker.*`. The route fixture extracts actual callback bodies and
inventories every listed construction route, beyond the original three children
per parent. See [Work Mode](work_mode.md#recipient-callback-and-child-guards).

## Terms

- **Upstream file**: a path that exists at the merge-base of the fork and
  `upstream/dev`. Files the fork added (all of `Telegram/SourceFiles/purple/`,
  `purple/`, `docs/purple/`, the purple-core submodule) are not upstream
  files.
- **Purple hunk**: one hunk of `git diff -U0 <merge-base> HEAD` in an upstream
  file.
- **Hook**: an edit AGENTS.md allows in an upstream file: one include, one
  guarded call into `Purple::`, or one early return. A Purple menu row written
  as one call (`Purple::AddXRow(...)`) counts as a guarded call.
- **Near-hunk edit**: an upstream commit, in the year before the merge-base,
  that changed a base line within one line of a Purple hunk. For a hunk that
  replaces base lines a to b, the window is lines a-1 to b+1; for a pure
  insertion after line a, it is lines a and a+1. These are exactly the
  upstream edits that would have made git's three-way merge stop with a
  conflict, because git reports one whenever both sides change lines that
  overlap or touch. (Checked on scratch repositories: a change to line 5
  conflicts with a change to line 4 or 6 but not 3 or 7, and an insertion
  after line 5 conflicts with a change to line 5 or 6 but not 4 or 7.) They
  are counted per hunk with `git log -L`.
- **Owner**: the refactor batch that rewrites a Purple hunk. Batch letters and
  their plans are in the coordinator's desktop refactor plan; the short form of
  each batch is under "Batches" below.
- **Account-less Work Mode call**: a call, in an upstream file, of a gate
  function that answers for the running preset without being told which
  account asks: `ActiveResolved`, `ExtraViews`, `ExtraViewPins`, `PresetPins`,
  `PresetOwnsPins`, `Filtering`, `Peeking`, `HideEverywhere`,
  `RecentStaySeconds`, `RecentMarkStyle`, `ShownFolders`, `FoldersRestricted`,
  `ExemptFolders`, `SilencedFolders` or `QuietFolders`. Per-account Work Mode
  lists will resolve through the account, so none of these may stay in an
  upstream file.

## Measuring

```
purple/upstream_report.sh            # lines per upstream file, HEAD
purple/upstream_report.sh --near     # plus near-hunk edits per hunk, ~30 s here
purple/upstream_report.sh --worktree # the working tree instead of HEAD
purple/upstream_report.sh REV        # any other commit
```

The script uses git only. It takes the base from
`git merge-base REV upstream/dev` (`PURPLE_UPSTREAM_REF` picks another
upstream branch) and prints:

- added and removed lines per upstream file, and their totals;
- apart from the totals: AGENTS.md and README.md (B18 moves their Purple
  content to docs/purple/agents.md, leaving the AGENTS hook rule and guide
  pointers), every changed submodule pointer (today only the lib_ui gitlink,
  with the number of times upstream moved it in the window), and the count of
  binary files (the recoloured icons);
- the account-less Work Mode calls in upstream files, per file. Comment lines
  are not counted;
- the callers of `TopPeers::list()`. B12 filters that list at its source, so a
  caller upstream adds later gets the filtered list too; after a merge, check
  any new caller this prints.

With `--near` it also prints, under each file, every Purple hunk as its base
line window, its added and removed lines and its near-hunk edits, and adds a
near-hunk total. Fetch `upstream` first if the base should be current; the
script never touches the network.

**Why some of the plan's figures are higher.** The refactor plan measured
near-hunk edits with an ad hoc script whose window reached one line further:
below a hunk that replaces lines, and above an insertion. That window does
not match git's conflict rule. It is why core/version.h scored 66 there: it
reached the `AppVersion` line two lines below `AppName`, which every release
changes, although a version bump merges cleanly. With the exact window
version.h scores 0 and info_profile_top_bar.cpp 40 instead of 46. A copy of
the script with the window widened the same way, run against the plan's
commit (91b54fe2b1), reproduces the plan's figures: version.h 66,
info_profile_top_bar.cpp 46, history.cpp 0, data_session.cpp 5 and AGENTS.md
8.

## Conventions

**Hook style (rule 4).** A hook that names `Purple::` gets no comment. An edit
that cannot name Purple (a changed default, a widened condition, a new
parameter) gets one `// Purple:` line. The explanations sitting at hooks today
move to the Purple definition or the feature doc when their batch runs.

**One include per upstream file (rule 5).** The single Purple include goes on
the line right after the file's own header include, before the blank line.
Upstream almost never edits those two lines: in the hot files only the commits
that created or moved a file touched them, while the alphabetical spots were
hit up to three times each in the year. So the Purple header must compile on
its own. In an upstream header, the include goes at the end of the include
block. Apply this whenever a batch rewrites an include.

**Build lists (B1).** New Purple sources, and every other Purple build
setting, go in `Telegram/cmake/purple.cmake`. Telegram/CMakeLists.txt keeps
only the one include that pulls that file in. A purple-core source goes in
the purple-core block there, and also in the toml++ property list if it
includes toml++.

**Strings (B2).** New Purple strings go in
`Telegram/Resources/langs/purple.strings`, in lang.strings' format, never in
lang.strings itself. A build step appends purple.strings to upstream's
lang.strings, and codegen_lang reads the result, so `tr::` keys, plurals and
tags work exactly as for upstream's strings. A Purple key may not repeat an
upstream one: codegen_lang stops with "duplicate found for key", which is
also what happens if upstream later adds a key of the same name. Editing
either file needs no CMake reconfigure.

**Facade headers (D5).** A Purple header that exists to be included by
upstream files goes in `Telegram/SourceFiles/purple/hooks/`, and may gather
the declarations of several Purple files. With rule 5, every Purple include in
an upstream file is then one line, right after the file's own header, naming
`purple/hooks/`, which a script can check. Batches create these headers as
they reshape their hooks; the other Purple headers stay flat in
`Telegram/SourceFiles/purple/`.

**Accounts.** Every Work Mode hook the refactor creates (list membership,
folder filtering, notification and unread filtering, chat-list hiding, mute,
temporary rows) carries the account it acts for. Each Work Mode entry below
has an "Account" line, with one of:

- *in hand*: the hook already passes something that names the account, and
  which (a peer, history, thread, entry, session, or `this` for a member of a
  per-session object);
- *must pass*: the planned shape does not show the account yet, and the
  owning batch has to add it;
- *needs account*: the call site has no account to give. It is recorded
  rather than given an invented one;
- *none needed*: a global signal, or a value that is app-wide by design.

Entries without an "Account" line are not Work Mode hooks (Last Seen,
premium, sync, settings rows, build, branding, device-wide screen time).

**Docs travel with the code (rule 6).** The commit that changes a hook updates
its entry here and the feature doc's "Upstream hooks" section. Only
version.md has such a section today ("Upstream files touched"); a batch adds
one to its feature doc the first time it reshapes that feature's hooks.

## Baseline, 2026-10-02

Measured at 1fdc4988e7 plus the commit that added this file, against the
merge-base 8e18cb7110 (2026-08-07). That commit changed only AGENTS.md among
upstream files, by pointing at this registry:

- 90 upstream files changed, +4,100 / -283 lines, in 421 Purple hunks;
- 189 near-hunk edits over those hunks in the year before the base;
- apart from those totals: AGENTS.md +140 / -3 (6 near-hunk edits), README.md
  +32 / -1 (1), the lib_ui gitlink (upstream moved it 214 times in the year,
  so each lib_ui bump conflicts with the fork pointer), and 37 binary files;
- 45 account-less Work Mode calls in 10 upstream files after B11. The count must reach
  0 once B3, B4, B8, B10u, B10d, B11, B12 and B13 have run;
- 3 callers of `TopPeers::list()`: star_gift_box.cpp, dialogs_suggestions.cpp
  and history_view_top_peers_selector.cpp.

The plan quoted 89 files, +4,087 / -284 at 91b54fe2b1. That count included the
lib_ui gitlink's one-line numstat entry; without it the script gives 88 files,
+4,086 / -283 there. The two files added since are settings_main.cpp (the
version footer) and data_document_media.cpp (the sync record download guard).

The per-file figures below are from the same run. "near" is the file's
near-hunk total; re-run the script for current values.

## Batches

The order Evar chose (D9 A) runs every batch before any playlist code. In
short:

- B1 build lists into `Telegram/cmake/purple.cmake`, purple_core first in
  .gitmodules (done 2026-10-03);
- B2 Purple strings in a Purple-owned `purple.strings`, appended to
  lang.strings by a build step (D1 B; done 2026-10-03);
- B5 the settings-offer id out of SessionSettings, kept as a per-account pref
  (D4: keep the offer until the sync chat ships), plus one forced
  SessionSettings rewrite per session start (done in B5);
- B6 Last Seen surfaces; B11 mute; B7 screen time and the composer, keeping
  the call sites (D13); B8 chat menus;
- B9 settings UI and instant replaces (D14: the dash toggle moves into the
  lib_ui fork); B10u the folder strip's UI half and the Normal-mode fix;
- B3 and B4 stage 1 of data_session.cpp and history.cpp (member definitions
  into Purple TUs), with B3c's pin fixes; B13 temporary-row marks;
- B12 suggestions, stories and top peers; B15 app-level and small hooks
  (D15: the Persian-layout legacy passcode retry stays); B17 api_user_privacy;
  B16 the sync receipt chain, replaced by a Purple-owned upload (D3 a);
  B10d the ChatFilters data half;
- B14 header stage 2 (with B10d stage 2), floating; B18 the Purple content of
  AGENTS.md and README.md; B19 upstreamable fixes, held while D7 says no
  upstream PRs; the clang-15 patches stay (D16).

## Build, resources and branding

**`.gitmodules`**: +4 -1, 2 hunks, near 0 after B1 (near 1 before). Done in
B1.
- The lib_ui URL points at the fork.
- The purple_core block is first in the file. It used to be appended at the
  end, where all four upstream .gitmodules commits of the year also appended.
  Git ignores entry order, so `git submodule status` is unchanged.

**`Telegram/CMakeLists.txt`**: +1 -0, 1 hunk, near 0 after B1 (+123 -4, 8
hunks, near 2 before). Done in B1.
- The one line is `include(cmake/purple.cmake)`, right after the
  `build_macstore` endif. Everything Purple used to add here is in
  `Telegram/cmake/purple.cmake`: `purple_core_loc`, the 62 `purple/` source
  lines, the purple-core source block, the include directory, the toml++
  source properties, the bundle id and output name, and the
  `purple_version.cmake` include.
- The line has to stay between that endif and the `bundle_identifier_plist`
  lines below it: the branding overrides upstream's `bundle_identifier` and
  `output_name` after the endif sets them and before the target properties
  and `Telegram.plist` read them. It has to stay an `include()`, not an
  `add_subdirectory()`, because the toml++ source properties are scoped to a
  directory and only `include()` keeps the caller's.
- What B1 changed in the build: every compile command is identical, `-I`
  order included (SourceFiles, then purple_core). The only difference is the
  link line, where the 49 Purple objects now come after all of upstream's
  instead of among them. No upstream initializer calls into Purple, so
  static initialization order does not matter here.

**`Telegram/Resources/langs/lang.strings`**: unchanged from the merge-base
after B2 (+42 -0, 3 hunks, near 1 before). Done in B2.
- Its 41 Purple lines (38 keys: 31 Last Seen Peek lines, 9 pinned-music
  lines and `lng_settings_replace_dashes`) moved, text unchanged, to
  `Telegram/Resources/langs/purple.strings`. See "Strings (B2)" above.

**`Telegram/cmake/td_lang.cmake`**: +1 -1, 1 hunk, near 1. Done in B2.
- The one line is `include(cmake/purple_lang.cmake)`, in place of upstream's
  `generate_lang(td_lang ${res_loc}/langs/lang.strings ${src_loc})`.
  `Telegram/cmake/purple_lang.cmake` adds a build step, which runs
  `purple_lang_merge.cmake` to write lang.strings followed by purple.strings
  to `out/Telegram/purple_lang/lang.strings`. It then makes upstream's call
  with that file.
- It replaces the call instead of adding a line because codegen_lang reads
  exactly one input file, and this call is what names it. The only way to
  redirect it from another line would be to redefine upstream's
  `generate_lang()` function, which hides what the build does.
- The near-hunk edit is upstream's b880396d60 (2026-07-13), which added the
  `${src_loc}` argument to this very line. A change like that conflicts
  here. To resolve it, keep the include and carry the new arguments into the
  `generate_lang()` call at the end of purple_lang.cmake. Both wrong
  resolutions fail loudly: taking upstream's line drops the Purple keys, so
  every Purple `tr::` use stops compiling; and keeping the include without
  carrying over a new required argument stops configure. The exposure is
  the same as lang.strings' was (near 1). The gain is that no new string
  touches an upstream file.
- The merged file is also named lang.strings, because codegen_lang writes
  its input's file name into every generated header. codegen_lang also keeps
  each key's index in `out/Telegram/gen/lang_auto.indices` and each tag's
  number in `lang_auto.tags`, so moving the Purple keys after upstream's
  renumbered nothing in out/. After B2, lang_auto.h, lang_auto_keys.h,
  lang_auto_counts.h, the indices, the tags and all 1,363 subset headers
  were byte-identical. lang_auto.cpp differed only in the order of the cases
  in `IsTagReplaced()`'s switch, which follows file order; each key still
  maps to the same tags.
- A new build directory has neither file, so there codegen_lang numbers keys
  and tags in file order: the Purple keys come after upstream's, the
  Purple-only tags `last_seen` and `age` come last, and `duration` is
  numbered where upstream first uses it. Only generated code sees these
  numbers: the cached language pack stores keys by name.
- codegen_lang's errors name the merged file. Line N after its
  "purple.strings starts here" comment is line N of purple.strings.
- Editing purple.strings or lang.strings reruns the merge and codegen_lang
  without a CMake reconfigure.

**`Telegram/cmake/lib_fido2.cmake`**: +8 -1, 1 hunk, near 2. Stays.
- The `TDESKTOP_VENDORED_FIDO2` option and its condition: a system libfido2
  older than 1.14 lacks functions webauthn needs. It is a candidate upstream
  PR, held by D7.

**`Telegram/SourceFiles/core/version.h`**: +1 -1, 1 hunk, near 0. Stays.
- `AppName = "Purple Telegram"`. A version bump does not conflict with it:
  `AppFile` sits unchanged between it and `AppVersion`.

**`Telegram/SourceFiles/ffmpeg/ffmpeg_utility.h`**: B15 moves the Purple
major-60 ABI assertion and its explanation to `purple/purple_build_checks.cpp`.
`purple.cmake` compiles that source into both `Telegram` and `lib_ffmpeg`; the
FFmpeg dependency selection stays unchanged.

**The lib_ui gitlink** (`Telegram/lib_ui`): stays.
- It points at the fork's lib_ui commit, which adds
  `Integration::systemTextReplacesEnabled`. Every upstream lib_ui bump means
  taking upstream's commit, rebasing the fork commit onto it and pointing at
  the result: 214 times in the year. D14 adds the instant-replace filter hook
  to the same fork commit.

**The 37 recoloured PNGs** (`Telegram/Resources/art/` and
`Telegram/Telegram/Images.xcassets/`): stay. `purple/recolour_icons.py`
regenerates them.

**`AGENTS.md`** (+144 -3, 6 hunks, near 6, after B2's strings bullet) and
**`README.md`** (+32 -1, 4 hunks, near 1): owner B18. Move Purple-specific
build, safety, architecture, and feature-overview content to
`docs/purple/agents.md`; require that guide before Purple work. Keep the full
upstream hook rule in `AGENTS.md`, including the B1 and B2 source and string
registration bullets. Replace the README feature paragraphs with a concise
guide pointer.

## Work Mode core

**`Telegram/SourceFiles/data/data_session.cpp`**: +607 -11, 23 hunks, near 5.
Owners: B3 (stage 1), B11 (two lines), B14 (stage 2).
- Today: Purple view behavior and timers live on the per-session
  `Purple::WorkView`; the upstream `Session` keeps the generic list operations
  and calls the free functions in `purple/hooks/work_view.h` at the existing
  pin, badge, constructor and chat-list seams.
- Leaves after B14: the `WorkView` setup call in `Session`'s constructor, the
  pin and badge dispatch calls, and one refresh or removal dispatch in each
  chat-list entry method. The moved implementation uses the same owning
  `Data::Session` for histories, lists, settings callbacks and folders.
  A preset-owned main view saves pins locally; a mirroring main view re-enters
  upstream with `FilterId(0)` and saves the ordinary server order. The badge
  swaps cannot move because folder badges also read the main-list totals; all
  five near-hunk edits stay on those lines.
- B11 gives the two mute calls inside the Purple block (lines 1881 and 5969)
  their final names, and B3 then moves them verbatim.
- Account: pin hooks and two list calls are in hand (`this`, a `Data::Session`);
  the moved definitions retain their owning `Data::Session`.

**`Telegram/SourceFiles/data/data_session.h`**: +70 -0, 4 hunks, near 0.
Owners: B3, B14.
- Today: the public Purple member accessors and the private Work Mode fields
  have moved out. `Session` owns one `std::unique_ptr<Purple::WorkView>` before
  `_peers`, so peer histories are destroyed before their WorkView.
- Leaves: the incomplete-type forward declaration, friend declaration and
  owner pointer. WorkView keeps actual session ownership; the active preset and
  settings policy remain shared app-wide.

**`Telegram/SourceFiles/history/history.cpp`**: +515 -8, 10 hunks, near 0.
Owners: B4 (stage 1), B14.
- Today: the 365-line block of `History::purple*` definitions has moved to
  `purple/purple_history.cpp`; constructor, unread, membership, time and
  opened-state hooks remain in the upstream files. The destructor calls
  `Purple::ForgetHistory(this)` through the existing history facade, removing
  the peer-keyed opened/grace entry while its owner session still exists.
- Leaves after B4: `_purpleUncounted = Purple::StartsUncounted(peer)`;
  `purpleShowModeSatisfied()` reads real unread under `Purple::Bypass`, and the
  upstream unread computation returns before Purple's zero-count override while
  that guard is active; otherwise the `_purpleUncounted` zero result remains.
  The upstream include is one `purple/hooks/history.h` facade for that call
  and the moved unread-edge helper; the hook calls preserve the owning History.
  `shouldBeInChatList` keeps the `purpleHiddenFromChatList` early return and
  adds `if (purpleKeptForView()) { return true; }`; `adjustedChatListTimeId`
  keeps `if (!result && purpleKeptForView()) { return TimeId(1); }`.
  `setFakeUnreadWhileOpened` keeps `purpleSetOpened` and `purpleRefreshShowMode`.
  The explicit `QtCore/QDateTime` include remains because upstream constructs
  a date at immutable-base source line 4618. About 18 lines.
- Account: the member hooks retain their owning History; `StartsUncounted(peer)`
  is passed from that object. The 13 account-less calls move into
  `purple/purple_history.cpp` with B4.

**`Telegram/SourceFiles/history/history.h`**: +125 -0, 4 hunks, near 0.
Owners: B4, B14.
- Today: the `purple*` member declarations and `_purpleUncounted`; the opened,
  eligibility and grace deadline fields have moved to a `PeerId`-keyed map in
  the owning `Purple::WorkView`.
- Leaves: `_purpleUncounted` and its existing update path. History destruction
  erases the WorkView entry; the map stores no `History*`.

**`Telegram/SourceFiles/history/history_unread_things.cpp`**: +25 -1, 3
hunks, near 0. Owner: B4.
- Today: `setCount` has a Purple mention/reaction edge block outside its
  `inChatList()` branch.
- Leaves: upstream's line back, followed by the owner-aware
  `Purple::UnreadThingEdge(_thread, _type)` call. About 3 lines.
- Account: `UnreadThingEdge` takes `_thread` or its owning history, replacing
  the account-less `Purple::Filtering()` check.

**`Telegram/SourceFiles/dialogs/dialogs_entry.cpp`**: +32 -1, 2 hunks, near
1. Owner: not named in the plan; proposed B4, beside the History hooks.
- Today: `computeSortPosition` puts fixed-on-top entries (the Archive row) on
  top of a preset view; `removeFromChatList` keeps the pin of a chat a preset
  hides, and leaves a view's own pinned list alone.
- Leaves: the two conditions, which the plan lists among the file-local
  pieces that cannot move. Their comments (19 lines) move to work_mode.md.
- Account: *in hand* (`this`, an Entry).

**`Telegram/SourceFiles/dialogs/dialogs_entry.h`**: +26 -0, 1 hunk, near 0.
Owner: B14.
- Today: three virtuals (`purpleHiddenFromChatList`, `purpleHiddenFromView`,
  `purpleShownFromArchive`) that History overrides, with long comments.
- Leaves: the three one-line virtuals; the comments move with B4 or B14.

## Folder strip and views

**`Telegram/SourceFiles/data/data_chat_filters.cpp`**: the `lookupId` Purple
branch now calls `Purple::Filtering(&_owner->session())`, so stock accounts reach
the existing native nonpremium All-first algorithm. That native tail is unchanged.

**`Telegram/SourceFiles/data/data_chat_filters.cpp`**: +190 -4, 10 hunks,
near 0. Owners: B11 (one line), B10d stage 1, B14 with B10d stage 2.
- Before B10d stage 1: `ChatFilter::contains`' `ignorePresetMute` parameter,
  the shown-list builder (`purpleRefreshShown`, `purpleViewFilter`), the
  `chatsList` comment, `chatsListLoaded`, the `saveOrder` refusal and the
  `lookupId` rewrite.
- B10d stage 1 moves the `purpleViewFilter`, `purpleViewCount`,
  `purpleRefreshShown` and `purpleShownList` member definitions into
  `purple/purple_folder_strip.cpp` with unchanged bodies. B10d stage 2 makes
  `Purple::FolderStrip` the owned state and subscription object; the constructor
  installs it at the existing point. `Purple::ShownList(filters)` and
  `Purple::ViewCount(filters)` are the public free accessors. The `chatsList`
  pin-container note moves to work_mode.md.
- Leaves after B10d stage 2: `if (Purple::RefuseFolderOrderSave(...))` in
  `saveOrder`, the early view return in `lookupId` before upstream's restored
  `Expects`, the constructor call, the views' All-chats icon, the
  `ignorePresetMute` term and `chatsListLoaded`.
- Why the two extension points stay: deciding which chats a preset silences
  by folder must ask what "Exclude muted" says without the preset's own mute,
  or the answer feeds itself (silencing a chat takes it out of an
  exclude-muted folder, which un-silences it), and `contains` is upstream's
  member, so a parameter is the smallest way in. `chatsListLoaded` looks a
  list up without creating it; `chatsList()` would build the very lists a
  sweep of the view ids checks are empty.
- B11's `MutedWithoutPreset(history->peer)` hook remains at the member call.
- Account: `saveOrder` passes `&_owner->session()` to
  `RefuseFolderOrderSave`. Restriction still comes from shared app-wide
  settings; the session argument identifies the owner at this folder seam.
  The constructor call and the `lookupId` id test already carry the correct
  context. The moved `Purple::FolderStrip` belongs to one ChatFilters, so to
  one session; its subscription remains at the same point in construction.

**`Telegram/SourceFiles/data/data_chat_filters.h`**: +88 -1, 7 hunks, near 0.
Owner: B10d stage 2 (with B14).
- Today: the view id constants and `IsPurpleView` are in
  `purple/purple_view_ids.h`; `Purple::FolderStrip` is held by one
  `std::unique_ptr`, declared last so its subscription ends before its sources.
  The free accessors are `Purple::ShownList(filters)` and
  `Purple::ViewCount(filters)`.
- Leaves: `ignorePresetMute`, `chatsListLoaded` and one
  `std::unique_ptr<Purple::FolderStrip>`.
- The fixed base has 18 relevant call lines outside data/history: 15 existing
  `Purple::ShownList(session)` uses and three WorkView count calls. The owner-
  session overload remains for the 15 callers; the three count calls use
  `Purple::ViewCount(filters)`.

**`Telegram/SourceFiles/data/data_unread_value.cpp`**: +48 -4, 5 hunks, near
0. Owner: B10d stage 1.
- Before B10d stage 1: the quiet-folder test and the view unread state inside
  `UnreadStateValue`.
- Leaves: calls to `Purple::ViewUnreadStateValue(session, filterId)` and
  `Purple::QuietFolderUnread(session, filterId)`; generic list updates and
  archive subtraction stay in the data layer.
- Account: *in hand*: each call passes the owning session. Quiet-folder names
  remain under the shared preset policy, while the lookup uses that session's
  real folder list and unread lists.

**`Telegram/SourceFiles/ui/widgets/chat_filters_tabs_strip.cpp`**: +62 -19,
16 hunks, near 7. Owner: B10u.
- B10u leaves `ShowViewTabMenu`, `ShownList(session)` token swaps, upstream
  pinned intervals plus the `PinWholeStripIfRestricted(session)` hook, and the
  upstream icon condition with `UseAllFilterIcon` preserving the views' All icon.
  B10d later decides whether the shown-list wrapper
  becomes a free function.
- Account: the strip's session is passed at both pin sites, lines 288 and 456.
  Current preset settings remain shared app-wide.

**`Telegram/SourceFiles/window/window_filters_menu.cpp`**: +54 -13, 13
hunks, near 5. Owner: B10u.
- B10u leaves the `FilterStripChanges` and `ShownList(session)` facade calls,
  upstream pinned intervals plus `PinWholeStripIfRestricted(session)`, and the
  `FillViewMenu` hook. `UseAllFilterIcon` preserves the views' All icon; nonview
  filter icons keep upstream computation.
- Account: `PinWholeStripIfRestricted(session)` carries the owning session at
  lines 364 and 843. Current preset settings remain shared app-wide; the
  session is passed at the seam for its folder data and future account policy.
  The `ActiveChanges()` signal itself is global.

**`Telegram/SourceFiles/dialogs/dialogs_inner_widget.cpp`**: +47 -7, 12
hunks, near 3. Owners: B10u, B3c, B13.
- Today: `refreshWithCollapsedRows`' view term, the temporary-row paint
  block, the `cacheAllowed` term, `savePinnedOrder`'s view branch,
  `refreshShownList`, `refreshEmpty`, `switchToFilter` and `setupShortcuts`.
- B10u leaves: one condition in `refreshShownList`, the original nonzero-id
  predicate in `refreshEmpty`, one guard in `switchToFilter`, one
  `|| Data::IsPurpleView(_filterId)` term in `refreshWithCollapsedRows`, and
  the `ShownList(session)` token swap in `setupShortcuts`. `savePinnedOrder`
  stays with B3c.
- B3c leaves upstream's `else if (_filterId)` in `savePinnedOrder`, preceded
  by `} else if (Purple::SavePinnedViewOrder(&session(), _filterId,
  _openedFolder)) {` with an empty body. The owner-session hook saves an extra
  view or preset-owned view 0 to settings, and re-enters the ordinary API save
  for a mirroring main view. This is the only `savePinnedOrder` edit.
- B13 leaves: `context.purpleMark = Purple::RowMarkFor(row->entry());` in
  place of the 13-line paint block, and the `cacheAllowed` term testing that
  field.
- Account: `SavePinnedViewOrder(&session(), ...)` and
  `RowMarkFor(row->entry())` are *in hand*; the view-id tests need none.

**`Telegram/SourceFiles/dialogs/dialogs_widget.cpp`**: +5 -1, 2 hunks, near
0. Owners: B10u, B12.
- B10u leaves one `Purple::EscapeToHome(controller())` call in `escape()`.
  B12 adds the top-peers restart at line 2151 (see "Suggestions, stories and
  top peers").

**`Telegram/SourceFiles/window/window_session_controller.cpp`**: +41 -14, 7
hunks, near 3. Owners: B10u, B7.
- Today: three includes, the
  `ActiveChanges()` producer in the filters-menu merge, `WatchScreenTime`,
  `checkOpenedFilter` rewritten, home-filter literals in `openFolder` and
  `openCommunity`, and the `CheckAndJumpToNearChatsFilter` swap.
- B10u leaves `Purple::CheckOpenedView(this)` before the restored upstream
  `checkOpenedFilter` body, `Purple::HomeFilterId(&session())` at four
  home-selection sites, one `Purple::ActiveChanges()` merge term, and the
  `CheckAndJumpToNearChatsFilter` forwarding hook. B10a first makes Normal's
  home id zero; callers use `defaultId()` for home only while a preset is
  active.
- B7 leaves: `Purple::WatchScreenTime(this)` without its 3-line comment.
- B5 and D4: the settings offer at session start is removed; the Magic
  Purple Sync lookup replaced the Saved Messages search it ran.
- Includes: one facade include (rule 5).
- Account: `CheckOpenedView(this)` and `HomeFilterId(&session())` are *in
  hand*; `ActiveChanges()` needs none.

## Mute

**`Telegram/SourceFiles/data/notify/data_notify_settings.cpp`** and
**`Telegram/SourceFiles/data/notify/data_notify_settings.h`**: B11 leaves
`purpleRefreshMute()` and its declaration as the thin entry into private
`updateLocal()`. The original upstream peer `isMuted(peer, changesIn)` body
follows `Purple::PresetMutes(peer, changesIn, kMaxNotifyCheckDelay)`.
`MutedWithoutPreset` calls public `isMuted()` under an owner-scoped bypass;
it does not duplicate topic, community or default mute logic. Folder policy
and session-lifetime transition state live in `purple/purple_mute.cpp`.

**`Telegram/SourceFiles/menu/menu_mute.cpp`**: B11 calls `Purple::Silenced`
and `Purple::MutedWithoutPreset`. B8's menu composition and preset name
presentation remain unchanged. `menu/menu_mute.h` and `Descriptor::purplePreset`
are unchanged.

**`Telegram/SourceFiles/info/profile/info_profile_values.cpp`**: both topic
and peer notification controls call `Purple::MutedWithoutPreset` for the
actual owner.

**`Telegram/SourceFiles/settings/sections/settings_notifications_type.cpp`**:
the exception row calls `Purple::MutedWithoutPreset(peer)`.

**`Telegram/SourceFiles/history/history_widget.cpp`**: the notification button
label and toggle call `Purple::MutedWithoutPreset(_history)`. B7's composer
and screen-time code remain unchanged.

**`Telegram/SourceFiles/data/data_chat_filters.cpp`**: the existing
`ignorePresetMute` extension calls `Purple::MutedWithoutPreset(history->peer)`.

**`Telegram/SourceFiles/data/data_session.cpp`**: the preset refresh walk calls
`Purple::RefreshMute(peer)` and the existing chat-entry transition site calls
`Purple::RefreshFolderMute(history->peer)`. Both retain their ordering.

**`Telegram/SourceFiles/window/window_peer_menu.cpp`**: the existing preset
row and ordinary mute choice use `Purple::Silenced` and
`Purple::MutedWithoutPreset`. B8 composition is unchanged.

Each B11 upstream implementation adds the `purple/hooks/mute.h` facade
include. The peer, topic, history or thread carries its actual session;
notification defaults, folder membership and deferred refresh use that owner.
The settings, active preset, peek and overrides retain the existing shared
app-wide policy. This batch adds no independent per-account preset selection
or sync-token opt-in.
`Telegram/cmake/purple.cmake` registers only the new Purple mute implementation,
header and facade. See [work_mode.md](work_mode.md#mute-upstream-hooks).

## Temporary-row marks

**`Telegram/SourceFiles/dialogs/ui/dialogs_layout.cpp`**: owner B13.
- B13 moves the stripe and ring painters into `purple_row_mark.cpp`, leaving
  two calls. The style comes from `context.purpleMark`, not a global read in
  the painter.
- `RowMarkFor(not_null<Dialogs::Entry*>)` receives the actual row entry. A
  history row gets its temporary span from its own `History`; the style still
  follows the existing shared app-wide settings. No per-account preset
  selection is introduced.
- The `cacheAllowed` term in `dialogs_inner_widget.cpp` checks the carried
  deadline so a row with a timed mark is not frozen in the scroll cache.

**`Telegram/SourceFiles/dialogs/ui/dialogs_layout.h`**: owner B13.
- Leaves one Purple header include and one `Purple::RowMark purpleMark`
  member in `PaintContext`.

## Suggestions, stories and top peers

Owner: B12.

**Telegram/SourceFiles/dialogs/ui/dialogs_suggestions.cpp** leaves small hooks
around controller-owned lists.
- FillEntryMenu still calls Purple::AddListsSubmenu.
- RecentPeersContent filters the owning session's copied recent-peer list
  with Purple::WithoutHiddenSuggestions; RecentsController rebuilds rows
  from that same session on Purple::ActiveChanges(), bound to its controller
  lifetime.
- MyChannelsController::refresh passes its owning Main::Session to
  Purple::MyChannels. That helper owns the one list walk retained for live
  refresh, and its controller rebuild stays tied to that session and lifetime.
  Newly loaded lists use Purple::ChannelShownInSuggestions.
- Recommendations keeps the active-chat row subscription in fill(). Its load
  and fill entries pass &session() to Purple::ShowRecommendedChannels. The open
  controller hides by count while retaining rows, then restores the count or
  loads/fills only when it has no rows.
  Purple::RecommendedChannelsSelectable gates retained-row navigation,
  submission, drag/touch selection and direct row activation on positive
  count and current policy. Hiding clears selection without deleting rows.
- TopPeersContent asks Purple::SearchRowPeers for its people and marks the
  pinned ones. FillEntryMenu calls Purple::AddSearchPinAction. A pinned person
  has no "Remove from Recent", and the rows that switch frequent contacts off
  are left out when they already are. Removing everybody keeps the strip alive
  while Purple::SearchPinsOutliveFrequent.

**Telegram/SourceFiles/dialogs/ui/top_peers_strip.{h,cpp}** carries a pinned
flag per entry, so pinning somebody undoes an earlier removal in the same panel,
and titles the row **Pinned people** while frequent contacts are off.

**Telegram/SourceFiles/settings/sections/settings_privacy_security.cpp** calls
Purple::AddSearchPinSettings below **Suggest frequent contacts**.

**Telegram/SourceFiles/dialogs/ui/dialogs_stories_content.cpp** keeps the
Purple::StoryShown guards in State::next() now also cover the separate
own-story and pending-upload entries. The outer producer keeps upstream's
story, upload, configuration and viewed-state invalidations and adds
Purple::WithPresetChanges(...). Data::Stories itself stays unfiltered.

**Telegram/SourceFiles/data/components/top_peers.cpp** filters the copied
TopPeers::list() result once with Purple::WithoutHiddenSuggestions. Peer
ownership supplies each history used by that predicate.
dialogs_widget.cpp wraps the panel's TopPeersContent(&session()) factory in
Purple::RestartOnPresetChange(...), itself inside
Purple::RestartOnSearchRowChange(...). The gift and share-selector consumers
return to upstream and inherit the filtered source list.

## Chat menus

**`Telegram/SourceFiles/window/window_peer_menu.cpp`**: B8 extraction, after
B11.
- One `purple_chat_menus.h` include replaces the direct Purple helper includes.
  The mute row moves behind `AddPresetMuteRow`; the thread's notification
  settings, `MutedWithoutPreset`, submenu ordering and actual peer/session
  remain tied to the B11 caller. The three Purple-only Filler members become
  free functions called at their existing menu positions. The local-premium
  translation term moves behind the facade.
- `TogglePinnedInView` owns only Purple views. It receives the actual
  controller, entry, filter id and callback. Extra views and an owned main
  view keep the existing settings-list behavior; the mirroring main view
  re-enters the public four-argument `TogglePinnedThread` with `FilterId(0)`.
  Ordinary server-filter behavior remains upstream, including `if (!filterId)`.
- The pin-ownership query receives `&controller->session()`. The active preset
  and its pin order remain shared app-wide in this version of Work Mode; this
  call does not add an account selector or synchronization binding.
- `fillHistoryActions` (the chat's top-bar menu) calls
  `Purple::AddHistoryListsSubmenu` right after `addToggleMuteSubmenu(true)`. It
  is the chat list's `Work Mode` row without the rule above it, since the mute
  rows already end with one. No other row moves. Pinned by
  `purple/test_history_menu_lists.py`.

**`Telegram/SourceFiles/window/window_main_menu.cpp`**: B8 extraction.
- `MainMenu::setupMenu` delegates one reactive Playlists row to
  `Purple::AddPlaylistsMenuRow`; the Purple helper owns visibility and opening.
- One `purple_chat_menus.h` include replaces the direct preset-box include.
  The preset label and row position stay the same; opening it goes through
  `Purple::ShowPresetBox(controller)`. The existing generic-box include stays
  for unrelated menu boxes.

## Last Seen

B6 extracts the desktop surfaces into `purple_last_seen_ui`. The existing
`purple_last_seen` engine, privacy requests, journal and cooldown are unchanged.

**`Telegram/SourceFiles/history/view/history_view_top_bar_widget.cpp`** and
**`Telegram/SourceFiles/history/view/history_view_top_bar_widget.h`**: B6.
- One UI facade include, `LastSeenTail` state and its resets, and
  `OnLastSeenInputsChanged`. `TopBarOnlineText` chooses the same long or narrow
  note using the available status width. The online-color decision, support
  warning, group status, general layout and mouse-button gate stay upstream.
- `LastSeenTailRect` repeats the existing scaled top-bar geometry and RTL
  transform; elided, absent and fully narrow tails remain non-clickable.
  `HandleLastSeenTailClick` consumes only a user tail hit. Resizes refresh only
  while the tail is shown, as before.

**`Telegram/SourceFiles/info/profile/info_profile_status_label.cpp`** and
**`Telegram/SourceFiles/info/profile/info_profile_status_label.h`**: B6.
- `AttachProfileStatus` subscribes the user label to StateChanges and
  SettingsChanges under the StatusLabel lifetime and a label guard.
  `ProfileStatusBody` preserves full/plain text, online color and link index 3.
  `ApplyLastSeenLink` follows the upstream member/hidden link block, which keeps
  indices 1 and 2. The Last Seen setter, getter and callback member are removed.
- The label owns its guarded click handler. It resolves its actual window at
  click time, requires the original live session and loads that session's user
  by typed ID. It never borrows another account's active controller.

**`Telegram/SourceFiles/info/profile/info_profile_actions.cpp`**

- `ActionsFiller::addLeaveChannelAction` marks the native Leave button as destructive for window hints.

**`Telegram/SourceFiles/info/profile/info_profile_top_bar.cpp`**: B6 and D16.

- The profile action strip marks Leave as destructive. The side-panel and layer Close buttons share the reversible Close hint role.
- The `show_or_premium_box.h` include and upstream button text are restored,
  with one Purple UI include. `SetupShowLastSeen` handles the existing fork
  branch after the original eligibility and premium early returns. The latter
  retains `|| Purple::LocalPremium()`. Purple sets the live Peek text and owns
  the button subscriptions and guarded click; there is no fallback to the
  permanent Everyone privacy action. The clang-15 aggregate fix stays unchanged.
- The planned deferred first label refresh is unsafe for custom statuses:
  construction and `adjustColors` bind the custom producer after setup. A queued
  refresh would then overwrite its text. The allowed fallback keeps two
  synchronous `RefreshProfileStatus` owner hooks before those custom bindings.
  They retain no callback. Link construction and callback-copy plumbing are gone.
- Drift obligation: the Purple helper repeats the LastSeen privacy value/filter/
  refetch block (9 nonblank lines excluding the separating blank),
  `setOpacity(0.)` and `setFullRadius(true)`. Compare all 11 against upstream on
  every merge. The current moved block is retained without changing its
  Everyone condition, hidden-by-me refetch or button lifetime. The surrounding
  premium-transition/online/CanPeek predicates also remain the established fork
  behavior; this batch does not change the contradictory older premium comment.

**`Telegram/SourceFiles/boxes/peer_list_box.cpp`**: B6.
- One facade include, `RowOnlineText` and `RowOnlineChangeTimeout`. Row
  activation, online color, Saved Messages and non-user paths stay unchanged.
  The 60-second cap applies only when the note has a tail, preserving the
  existing row scheduling policy.

**`Telegram/SourceFiles/boxes/peers/prepare_short_info_box.cpp`**: B6b.
- The existing `LastSeenNoteFor(user, now, false, true).text` stays. Its timer
  uses `RowOnlineChangeTimeout`, and each emission reads the current clock so
  remembered ages and expiration advance, rather than capturing the opening
  time for the producer lifetime.

**`Telegram/SourceFiles/boxes/peers/edit_participant_box.cpp`** and
**`Telegram/SourceFiles/history/view/history_view_chat_preview.cpp`**: unchanged
by B6. Their existing per-site `LastSeenNoteFor(..., false, true).text` swaps
remain. There is no global interception in `Data::OnlineText`, which would
change unrelated callers and discard the distinct full/narrow arguments.

**`Telegram/SourceFiles/api/api_user_privacy.cpp`**: B17 moves
`Representable` to `purple/purple_user_privacy.cpp` and keeps one typed
`Purple::Representable` call in `reloadFresh`. The extended `save` completion
callback and `afterRequest` ordering stay unchanged. `reloadFresh` continues to
fetch, parse, update peers and call private `pushPrivacy`; it remains distinct
from `apply()`. For LastSeen, `apply()` runs `updatePrivacyLastSeens()`, which
cancels and resends `contacts.getStatuses`, while `reloadFresh` skips that side
effect as before. On v7.4.7, the fresh read uses `PrivacyRulesFromTL`
before applying Purple's representability check.

**`Telegram/SourceFiles/api/api_user_privacy.h`**: B17 leaves the header
unchanged; the extended `save` signature and `reloadFresh` stay upstream.

**`Telegram/SourceFiles/main/main_account.cpp`**: +2 -0, 2 hunks, near 0.
Owner: B15 (optional).
- `Purple::RecoverLastSeenPeek(_session.get())` in `createSession`, already
  one call. `sessionChanges()` could host it.

## Screen time and the composer

D13 keeps the call sites: screen time's composer actions are activity signals
for time, so they are recorded when the user acts, not when a message is sent.

**`Telegram/SourceFiles/history/history_widget.cpp`**: +62 -3, 12 hunks,
near 2. Owners: B11 (two mute lines), then B7.
- Today: two includes, direct cover construction, peer and geometry calls,
  `NoteScreenTimeAction` for voice, typing, send, attach, reply and edit, and
  a send activity hook before upstream's `if` / `else if` chain.
- Leaves: one `purple_screentime_history_widget.h` facade include and one
  facade call each for cover construction, peer and geometry, one null-safe
  `NoteScreenTimeAction` before the null-history / `else if (_editMsgId)`
  draft branch chain in `send()`, and one call per other activity.

**`Telegram/SourceFiles/history/history_widget.h`**: +11 -0, 2 hunks, near
1. Stays: the cover member and its forward declaration.

**`Telegram/SourceFiles/history/view/controls/history_view_compose_controls.cpp`**:
+43 -0, 5 hunks, near 3. Owner: B7, with B7b.
- Today: three subscriptions in `init()` (send, attach, voice) and calls for
  typing, edit and reply.
- Leaves: `Purple::RecordComposeActions([=] { return _history ?
  _history->peer.get() : nullptr; }, sendContentRequests(SendRequestType::Text)
  | rpl::to_empty, _attachRequests.events(),
  _voiceRecordBar->recordingStateChanges(), _wrap->lifetime())` from `init()`,
  and one call each for typing, edit and reply. The helper reads `_history`
  for each event and binds subscriptions to the passed lifetime, because the
  controls outlive the chat.
- B7b: the recorder observes the unfiltered internal stream before
  `sendRequests()` applies the stars check, avoiding a second `editStarsFrom`
  dialog while counting an insufficient-stars send request once.

`Telegram/SourceFiles/core/application.cpp` starts the recorder; see
"App-level hooks".

## Settings UI and instant replaces

**`Telegram/lib_ui/ui/abstract_button.cpp`** uses one click for a keyboard
release. The click dispatched by clearing the pressed state can replace
the button synchronously. The settings render fixture exercises hovered
and unhovered buttons, including callbacks that destroy the button.

**`Telegram/SourceFiles/settings/sections/settings_advanced.cpp`** no longer
includes or builds the Purple controls. `purple/purple_settings_section.cpp`
owns a stock Settings section, its title, navigation factory and search metadata.
The Desktop Customize entry lives in that section and opens the same Purple
layer as the modal command. The editor and its guarded writers live under
`Telegram/SourceFiles/purple/`.

**`Telegram/SourceFiles/settings/sections/settings_chat.cpp`**, owner B9:
- The dash search entry and checkbox move behind two Purple facade calls.
  Their label, id, keywords, checked state, checkbox highlight and disabled
  state tied to Replace emoji stay the same.
- The read and write live in `purple_instant_replaces.cpp`, using the existing
  generic preference key `purple-replace-dashes`.

**`Telegram/SourceFiles/settings/sections/settings_main.cpp`**:
- `BuildSectionButtons` calls `Purple::AddSettingsSection`, so both the actual
  main Settings page and its search index expose Purple as a top-level section.
- One version include, placed per rule 5 (near 1; it scored 2 in the alphabetical
  block), and `Purple::AddVersionFooter(builder)` after
  `BuildHelpSection(builder)` twice: in `Main::setupContent`, which draws the
  page (near 2), and in `kMeta`, which builds the search index (near 1). The
  page call was missing until 2026-10-03, so the row was searchable but never
  drawn (bug V1). See version.md.

**`Telegram/SourceFiles/core/core_settings.cpp` and `core_settings.h`**, owner
B9:
- `macWarnBeforeQuit` defaults false. The settings reader and logout reset call
  `Purple::ApplyQuitPreferenceDefault` to disable the inherited hold-to-quit
  flag once per installation, while preserving a later explicit opt-in.
- The dash preference key, accessor, setter and member leave `Core::Settings`.
  The changed `_replaceEmoji` and `_systemTextReplace` defaults remain false.
- `resetOnLastLogout` still clears `_prefs`; after that, the Purple getter sees
  the missing key and returns false. No live input field has to outlast the
  logout that clears the preference.

**`Telegram/SourceFiles/core/ui_integration.cpp` and `ui_integration.h`**, owner
B9:
- `UiIntegration::instantReplaceAllowed` delegates to Purple's dash policy.
  The generic `Ui::Integration` hook in the lib_ui fork defaults to allowing a
  replacement. `InputField` asks it only after a trie match, at event time, so
  every field honors the current dash setting without replacing its map or
  suppressing other replacements.

**The 12 instant-replace sites**, owner B9 under D14: the default-map calls in
11 sites return to upstream form and keep their existing per-field
`replaceEmoji` and system-text-replace toggles. `edit_tag_control.cpp` uses
`Purple::TextOnlyFollowToggles` to keep its text-only map and both toggles.
The lib_ui filter handles the dash choice for all of them and for fields added
later:
- `chat_helpers/message_field.cpp`: three sites;
- `boxes/peers/edit_peer_info_box.cpp`: two sites;
- `boxes/add_contact_box.cpp`: two sites;
- `boxes/peers/add_to_community_box.cpp`, `settings/sections/settings_information.cpp`,
  `support/support_helper.cpp`, `boxes/edit_todo_list_box.cpp` and
  `boxes/peers/edit_tag_control.cpp`: one site each.

**Verify**: as in the first plan. Under D14, use an existing replacement-enabled
field, such as an originally empty Saved Messages composer, for the live dash
OFF/ON comparison without restarting. Restore the draft and both preferences
afterward, without sending. Main Search has no replacement map and is a negative
control, so it cannot establish the positive toggle behavior.

## Premium and translation

**`Telegram/SourceFiles/data/components/sponsored_messages.cpp`**: B15 keeps
the local-premium subscription and the three early returns in `canHaveFor`
(twice) and `isTopBarFor`, with no Purple commentary.

**`Telegram/SourceFiles/main/main_domain.cpp`**: B15 keeps the `LocalPremium`
early return in `maxAccounts`; the upstream account-limit assertion rationale
stays.

**`Telegram/SourceFiles/api/api_peer_search.cpp`**: B15 keeps the
`LocalPremium`/`_type` skip condition and its `sponsoredReady` update together.
The short comment states that skipped requests must mark the sponsored half
ready. The skip and completion behavior are an upstream bug fix, a D7
candidate, and no D7 pull request is proposed.

**`Telegram/SourceFiles/boxes/language_box.cpp`** and
**`Telegram/SourceFiles/history/view/history_view_translate_tracker.cpp`**:
B15 uses the owning session's Premium value together with the shared Local
Premium setting. The tracker keeps its recognition timing and lifetime; its
threshold, offer, retention and withdrawal policy moves behind
`Purple::UpdateTranslationOffer(history, recognized, count, allLoaded)`.

**`Telegram/SourceFiles/apiwrap.cpp`** (premium part): B15 keeps the
`updatePrivacyLastSeens` term `&& !Purple::LocalPremium()` and removes its
explanation. The rest of apiwrap.cpp belongs to B16.

## Emoji memory

Upstream decodes the built-in emoji sheets in up to four sizes at startup and
keeps them for the whole run, about 230 MB on a 2x screen. These edits decode a
sheet only when something draws from it:

- `chat_helpers/stickers_emoji_image_loader.{h,cpp}`: `load(emoji)` decodes one
  sheet for a large emoji, and an unused sheet is dropped after
  `kReleaseUnusedDelay` (30 seconds).
- `core/application.cpp`: `prepareEmojiSourceImages()` gives the loader its own
  image set and always clears the shared one.
- lib_ui `ui/emoji_config.{h,cpp}`: the Touch Bar size is created on its first
  draw, its cache files are kept, and `UniversalImages::ensureLoaded(EmojiPtr)`
  loads a single sheet.
- lib_ui `ui/text/custom_emoji_instance.cpp`: rows for an animated custom emoji
  are allocated as its frames arrive.

### Memory while no window is in sight

`purple/purple_memory_release.cpp` looks once a minute, only while another
application is active, whether any window can be seen. A minimized, hidden or
fully covered window, one on another Space and one behind the lock screen all
count as unseen. The second such look in a row frees pictures that can be made
again. Messages, drafts and scroll positions are not touched.

- lib_ui `ui/emoji_config.{h,cpp}`: `ReleaseSheets()` frees the prepared emoji
  sheets. `Instance::draw` reads a sheet back from its cache file when an emoji
  on it is drawn, and builds the sheets again if that file is gone.
- `ui/chat/chat_theme.cpp`: `clearBackgroundState()` also drops the background
  prepared for the next gradient rotation.
- `window/window_session_controller.{h,cpp}`: `releaseChatBackgrounds()` calls
  it for the default theme and the recently used ones.

On an upstream conflict, keep upstream's drawing code and re-apply only when a
sheet is loaded and released.

## Animations at rest

Animated emoji, GIFs and spoilers play as long as their window is the active
one, also with nobody at the computer. An idle Mac spent about 10% of a core and
86 wakeups a second on one emoji in the banner above the chat list.

- `window/window_session_controller.cpp`: `isGifPausedAtLeastFor()` returns
  true while `Purple::AnimationsResting()` does, which is after five minutes
  without any input to the computer. Everything that already pauses in an
  inactive window then pauses the same way. `purple/purple_animation_rest.cpp`
  looks for new input twice a second while at rest, and repaints every visible
  widget once when it comes, which starts the animations again. Updating only
  the window is not enough: Qt then skips opaque children, like the chat list.
  Text cursors also stop blinking at rest, and the passcode screen holds its
  Touch ID glow: each blink keeps the display timer running for a few seconds,
  so the locked app alone woke 64 times a second.
- `dialogs/ui/dialogs_top_bar_suggestion_content.{h,cpp}`: the banner's
  shadow, background and outline are kept as one picture
  (`purple/purple_painted_once.h`). Each frame of its emoji used to draw them
  again, which was most of the cost.

On an upstream conflict, keep upstream's painting and wrap only the call to
`PaintSuggestionBubbleBackground()` in `draw()`.

## Text shaping cache

Every paint shapes its lines of text again, and a line cut with an ellipsis is
shaped two or more times in each. An animated emoji repaints its line for every
frame, so shaping took most of the time spent on chat list rows that have one.

lib_ui `ui/text/text_shape_cache.{h,cpp}` keeps the glyphs of up to 1024 runs
of at most 256 characters. The only changed line of Telegram's own code is in
`StackEngine::shapeGetBlock()` (`ui/text/text_stack_engine.cpp`), which calls
`ShapeItem()` instead of `QTextEngine::shape()`. A run is reused only with the
same characters, the same neighbours on both sides (letters join across the
edge of a link), script, direction, font and font engine. Only the main thread
uses it, and the Pango backend does not.

Measured on 30 December 2026 on a test account with the chat list in front and
the same number of frames: 47% fewer instructions for the whole app (257 against
137 million per second). `purple/test_text_shape_cache.sh` compares
cached runs with what Qt shapes, field by field; run it after a Qt update, as
the cache uses Qt's private text structures.

## Low data mode

[Low data mode](low_data.md) needs a small change at every limit and every
automatic load. Most are one call to `Purple::LowDataOr(low, usual)` in place
of an upstream constant, whose definition stays:

- `mtproto/session_private.{h,cpp}`: functions named after the timeout
  constants (`MinReceiveTimeout()` for `kMinReceiveTimeout`), and one
  connection attempt at a time in `connectToServer()`.
- `mtproto/connection_{tcp,http,resolving}.cpp`, `mtproto/config_loader.cpp`,
  `core/proxy_rotation_manager.cpp`: timeouts.
- `mtproto/mtp_instance.cpp`: `sendRequest()` keeps decorative requests back,
  `holdQueuedRequests()` takes back those still unsent or unanswered when
  the mode is turned on, `sendHeldRequests()` sends them when it is turned off.
- `storage/download_manager_mtproto.cpp`: one part at a time.
- `data/data_auto_download.cpp`: every `Should` and `ShouldAutoPlay` answers
  no. `data/data_cloud_file.cpp`, `data/data_document.cpp`,
  `data/data_photo.cpp`, `data/stickers/data_stickers_set.cpp`: previews only
  from the cache. `media/view/media_view_overlay_widget.cpp`: no preloading.
- `apiwrap.cpp`, `data/data_folder.cpp`, `history/history_widget.cpp`,
  `dialogs/dialogs_inner_widget.cpp`, `data/data_replies_list.cpp`,
  `data/data_saved_sublist.cpp`: page sizes and how early the next one loads.
- `api/api_updates.{h,cpp}`: `waitsUntilOpened()` for muted and archived
  channels.
- `window/window_main_menu.cpp`: the menu row. `core/application.cpp`:
  `Purple::StartLowDataMode()` beside `Purple::ApplyProxyFile()`.
- lib_ui `ui/text/text_plain_emoji.h`: custom emoji as the usual ones.
- `data/data_message_reactions.cpp`: `PlainReactionImage()` while the real image
  is not there. `boxes/peers/prepare_short_info_box.cpp`,
  `info/profile/info_profile_inner_widget.cpp`: no full profile pictures.
- The [DNS tunnel](low_data.md#a-dns-tunnel-as-the-last-resort):
  `Session::refreshOptions()` takes `Purple::TunnelProxy()`, and
  `SessionPrivate::connectToServer()` waits unless `Purple::TunnelServes()`.
  `window/window_connecting_widget.{h,cpp}`: the offer and the time left, as
  the text and the link of the strip.

## App-level hooks, passcode and notifications

**`Telegram/SourceFiles/core/application.cpp`**: `Purple::ApplyProxyFile()` runs
in `run()` just before `refreshGlobalProxy()`.
**`core/proxy_rotation_manager.cpp`**: with nobody logged in, the logged-out
accounts are watched and used for the probes. See [proxy_file.md](proxy_file.md).

**`Telegram/SourceFiles/core/application.cpp`**: B15 leaves one Purple include,
`Purple::StartAppServices()` at the former service-start site,
`Purple::FinishAppServices()` before window teardown to stop the time pulse,
`Purple::OnScreenLockChanged(locked)` after the screen-lock field update, and
passcode lock/unlock calls at their original points. The helper preserves the
schedule, focus-sync, screen-time and optional default-disabled UI-witness start
order, plus the existing lock and peek notifications. These services are
device-wide; no passcode-lock signal redesign is needed. IPC-3 adds
`Purple::OnMediaPlayerStarted()` immediately after `Media::Player::start()`:
the control service starts earlier, so its player-event subscriptions must wait
until the player exists. The callback binds only Purple-owned subscription glue.

**`Telegram/SourceFiles/window/main_window.cpp`**: B15 keeps the single
`Purple::ListenHotkeys(this)` hook for the peek key and removes its explanation.

**`Telegram/SourceFiles/storage/storage_domain.cpp`**: upstream include
order with one Purple include after the file's own header. Upstream v7.3.3
derives every passcode key in `PasscodeDerivation`, so the Persian-layout
fallback sits at its two derivation entry points: the top of `run()` (the
worker job behind unlock, startup and Settings checks) and the top of
`keyFor()` when nothing was derived yet (the synchronous
`verifyPasscode(bytes)` path PasscodeBox uses). Both call
`Purple::PreferPasscodeForWrap`, which swaps the typed bytes for their
counterpart only when the counterpart alone opens the stored wrap, so legacy
migration wraps the bytes that unlocked. D15 keeps the legacy retry around
`legacyStart`, which has no wrap to test; it sets the effective passcode that
upstream's `startWithSingleAccount` call then reads. No storage format or
failure behavior changes.

**`Telegram/SourceFiles/window/notifications_manager.cpp`**,
**`notifications_manager.h`** and
**`notifications_manager_default.cpp`**: B15 restores the upstream display
options structure. Both native and default rendering call
`Purple::WithPreviewAlways(peer)` with the actual owning peer, then apply the
same name/text visibility override. The helper reads peer identity and kind
through that peer while `ActiveSettings()` remains the shared app-wide policy;
it adds no per-account selector or new upstream hook.

**`Telegram/SourceFiles/core/file_utilities.cpp`**: the Downloads folder keeps
upstream's "Telegram Desktop" name, not `AppName`; B15 leaves one concise
comment after the guard.

## Sync

**`Telegram/SourceFiles/main/main_session_settings.cpp`** and
**`Telegram/SourceFiles/main/main_session_settings.h`**: owner B5.
- B5 restores upstream serialization/deserialization, including the reserved
  size, and removes the offer-id and offer-start members. Only the existing
  `_archiveInMainMenu` default remains a Purple difference in SessionSettings.
- `purple_session_settings` stores the offer id in the account's QByteArray
  pref `purple.sync.settings_offer_message_id`. It does not migrate the old
  serialized id. Its offer-start latch belongs to the original session lifetime;
  inactive/no-show answers release it, while completed searches keep it set.
- Old trailing bytes are ignored without changing preceding settings. One
  guarded queued rewrite per session start strips the old tail. Every account
  profile must run a B5 build once before a build with a new upstream field.
  Skipping that build can make an old Purple id look like an upstream count.

**`Telegram/SourceFiles/main/main_account.cpp`**: B5 leaves one include and
`Purple::StartSessionSettings(_session.get())` after `_session` is constructed,
self data restored and `_sessionValue` published. The Purple function queues the
write behind the original session guard and rechecks actual account ownership
and logout state before calling the existing save path. It does not
send, import, change focus or modify sync state.

**`Telegram/SourceFiles/storage/storage_account.cpp`**: existing prefs reset
stays. Upstream's QByteArray specialization uses the same preference format.
B5 adds one include and
`Purple::SessionSettingsWritten(_owner, userDataInstance, userData.size())`
after the existing encrypted-payload preparation. Purple records that actual
payload count during the forced write, then logs after the save path returns
and the descriptor has submitted the existing storage write:
`Purple: rewrote SessionSettings, N bytes` only for the forced write of that
session's actual settings object; N is the serialized payload used by storage,
not a second serialization or encrypted-file size. Other writes do not log this
line. Storage's existing write/error handling remains responsible for disk I/O.
The rewrite and offer state disappear when the session lifetime ends.

**`Telegram/SourceFiles/data/data_document_media.cpp`**: +3 -0, 2 hunks,
near 0. Final.
- One include and an `else if (Purple::IsSyncRecordFileName(...)) { return; }`
  in `automaticLoad`, so sync records are never auto-downloaded. The include
  sits in the alphabetical block; move it per rule 5 when the file is next
  touched.

**`Telegram/SourceFiles/history/view/history_view_context_menu.cpp`**: the
former import include and raw `AddDocumentActions` import call are removed.
Import now consumes the current invocation's qualified record in the list
builder after `FillContextMenu`; document saving and ordinary grouped menu
behavior remain upstream. See "Import content provenance and menu routes"
below for the replacement extension sites.

**`Telegram/SourceFiles/storage/file_upload.cpp`**: B16 review, retained
unchanged.
- `SyncConfigPost` now bypasses `Uploader` with a Purple-owned upload, but
  `purple_sync::UploadTo` still serves automatic offer/fingerprint sends and
  the manual "Send settings to Saved Messages" action through `sendFiles`.
- Those two legacy callers need the receipt passed through `finishFront` and
  `notifyFailed` so `NoteConfirmedSend` runs only after a server message id.
  They also need `!Purple::IsPurplePost(*file)` to avoid copying their bytes
  into the downloads folder. Keep both hooks.

**`Telegram/SourceFiles/storage/file_upload.h`**,
**`Telegram/SourceFiles/storage/localimageloader.cpp`**,
**`Telegram/SourceFiles/storage/localimageloader.h`**,
**`Telegram/SourceFiles/apiwrap.cpp`** and **`Telegram/SourceFiles/apiwrap.h`**:
B16 review, receipt path retained unchanged.
- `SendFileReceipt`, `FileLoadTo::receipt`, and its path through `sendFiles`,
  `sendUploadedDocument`, `sendMedia` and `sendMediaWithRandomId` still serve
  the two legacy `purple_sync::UploadTo` callers above. B16 does not remove or
  alter them.
- Account-bound config records use the Purple-owned `upload.saveFilePart` and
  `messages.sendMedia` path. Records are capped at 10 MB compressed, so it
  needs no big-file part method. `apiwrap.cpp` remains an intersection with
  B15's premium term and must be rebound after B15 lands.

## Compiler fixes (D16)

The clang-15 aggregate-init fixes stay as local patches until an OS update
brings Xcode 16. They are a real merge cost: 18 near-hunk edits in the year,
and new call sites on most pulls. Fix them first on every merge.

- `Telegram/SourceFiles/api/api_transcribes.cpp`: +3 -2, 2 hunks, near 7;
- `Telegram/SourceFiles/boxes/url_auth_box.cpp`: +1 -1, 1 hunk, near 4;
- `Telegram/SourceFiles/info/profile/info_profile_top_bar.cpp` line 349
  (counted with that file above).

## Hunks the first plan missed

All of them exist at HEAD, and each now has an owner:

- B4: `adjustedChatListTimeId`, `setFakeUnreadWhileOpened` and the
  `QtCore/QDateTime` include in history.cpp;
- B10u: `refreshWithCollapsedRows`, `setupShortcuts`, dialogs_widget's
  `escape()`, the `ActiveChanges()` merge in window_session_controller.cpp
  and `CheckAndJumpToNearChatsFilter`;
- B13: the `cacheAllowed` term in dialogs_inner_widget.cpp;
- B12: star_gift_box.cpp, `RecentPeersContent`'s `ShownInSuggestions` and
  `FillEntryMenu`'s `AddListsSubmenu`;
- B15: main_domain.cpp, apiwrap.cpp's `LocalPremium` term and the three
  sponsored early returns;
- B8: `addTranslate`'s local-premium term;
- B7: `WatchScreenTime(this)` without its explanatory comment;
- B5 and D4: the settings-offer hook in window_session_controller.cpp
  (removed with the Magic Purple Sync lookup);
- B9: the twelve instant-replace sites, including the text-only tag field;
- B16: file_upload.{h,cpp}.

Added since the plan, with no batch needed: settings_main.cpp (version
footer) and data_document_media.cpp (download guard) are already hooks. The
former history_view_context_menu.cpp import hook is removed in favor of the
qualified builder hooks described below. The
`purple_version.cmake` include moved from CMakeLists.txt into purple.cmake in
B1.

Not named by any batch, with a proposed owner: dialogs_entry.{h,cpp} (B4 for
the comments, B14 for the virtuals) and main_window.cpp (B15).

## Account-less Work Mode calls

45 lines in the recorded post-B11 measurement, by batch owner:

- B3: 13 in data/data_session.cpp (they move into a Purple TU);
- B4: 13 in history/history.cpp (they move), and 1 in
  history/history_unread_things.cpp (`UnreadThingEdge` takes the thread);
- B10d: at that snapshot, 9 in data/data_chat_filters.cpp (8 move,
  `RefuseFolderOrderSave(session)` replaces 1), and 1 in
  data/data_unread_value.cpp (moves to `QuietFolderUnread(session, filterId)`);
- B11: none in upstream notification settings after the mute extraction;
- B10u: 2 in ui/widgets/chat_filters_tabs_strip.cpp and 2 in
  window/window_filters_menu.cpp (`PinWholeStripIfRestricted(session)`);
- B13: 2 in dialogs/ui/dialogs_layout.cpp (the style comes from
  `context.purpleMark`);
- B8: 1 in window/window_peer_menu.cpp (`TogglePinnedInView` reads the
  controller's session);
- B12: 1 in dialogs/ui/dialogs_suggestions.cpp (the recommendations
  predicate takes the session).

The 11 upstream lines that must carry the account after the refactor are B4
1, B8 1, B10u 4, B10d 1, B12 2 and B13 2. All are lines their batches rewrite
anyway, so they add no hunks.

## Import content provenance and menu routes

Qualification, canonical session/message/document checks and action lifetime
are owned by `purple_sync`. Native files expose the existing final hit and
read-only state; no native hit-test, grouping or accessibility implementation
is copied or moved. The following entries describe the added extension
surface, not a new measurement of the older merge-base figures above.

**`Telegram/SourceFiles/history/history_inner_widget.cpp`**:
- One guarded Purple call in the key handler supplies the current focused
  item/view only for macOS Control+Return. Purple owns exact physical modifier
  matching, current receiver checks, keyboard context-event dispatch and the
  short-lived filter for repeats of that initiating shortcut.
- A guarded Purple provenance check suppresses the hovered click handler for
  every keyboard context event, independently of Import eligibility. Mouse
  dispatch and Import qualification remain unchanged.
- Purple computes keyboard selection from focused-item membership, restricts
  sponsored/reaction identities to that focused item and makes album-group
  behavior independent of pointer hit testing. Non-keyboard fallback callbacks
  keep the existing mouse decisions; Import qualification is unchanged.
- The inert witness adds a guarded paint scope, final ordinary-menu provenance call, and dirty notifications at existing focused-item mutations. The captured lookup is weak and resolves the current view without accessibility-map mutation.
- One Purple include, an optional output propagated/reset through both mouse
  update overloads, one capture before `setActive`, one keyboard preparation
  and one consumer after specialized/userpic exits. Capture rejects nonempty
  reaction/reply snapshot owner ids even when their links or current views
  are absent. A read-only observer
  exports visible item geometry and existing selection, touch, report,
  overlay, resize, reveal and removal readiness. Purple exclusions invalidate
  only the optional result; stock refresh and menus continue.
- The double-click restart hook is listed under "Media playback".

**`Telegram/SourceFiles/history/history_inner_widget.h`**:
- Forward declarations and private optional-output/read-only signatures.

**`Telegram/SourceFiles/history/view/history_view_list_widget.cpp`**:
- One guarded Purple call supplies the secondary receiver's current focused
  item/view for the same macOS shortcut. Existing keyboard menu construction
  and import qualification remain the consumer; Files is unchanged.
- The same Purple provenance check keeps secondary keyboard context events
  independent of hovered click handlers and Import eligibility.
- A Purple keyboard request hook binds the current focused item/view, uses
  deliberate whole-album point state, limits text/selected-set operations to
  focused membership and skips pointer selection hit testing. Mouse/touch use
  their original request branch. Reaction attachment reads the resulting
  request state instead of a stale mouse point.
- The inert witness adds the same weak paint scope, exact secondary asking-menu provenance and focused-item dirty hooks. It does not change menu construction or focus.
- One Purple include and the same optional capture/keyboard protocol. Its
  single consumer follows `FillContextMenu` and precedes the empty-menu check.
  Specialized dispatch and `ContextMenuRequest` share the local effective
  link. Capture rejects each nonempty invocation-local reaction/reply owner
  id independently of resolved views and links. The observer adds existing
  refresh/reveal/resize readiness to native
  selection, overlay, touch and removal state.
- The double-click restart hook is listed under "Media playback".

**`Telegram/SourceFiles/history/view/history_view_list_widget.h`**:
- Forward declarations and private optional-output/read-only signatures.

**`Telegram/SourceFiles/history/view/history_view_context_menu.cpp`**:
- The old include and direct item/document import call are removed; the
  qualified builder consumer above is the sole secondary import insertion.

**`Telegram/SourceFiles/info/media/info_media_list_widget.cpp`**:
- One Purple include, optional output/reset on both existing mouse overloads,
  one final row capture before `setActive` and one document-menu consumer.
  A read-only observer exposes the viewport below the top overlay, row
  geometry and existing selection/reorder/return/shift state. Purple checks
  the exact row/global id, self Media/File section and parent session; Files
  keyboard/other sources have no record. Stock save and Finder actions stay.

**`Telegram/SourceFiles/info/media/info_media_list_widget.h`**:
- Forward declarations and private optional-output/read-only signatures.

**`Telegram/SourceFiles/history/view/history_view_list_widget.cpp`**:
- The settings-import hit test excludes sender-photo hits using the native
  sender-photo message id.

**`Telegram/SourceFiles/history/view/history_view_cursor_state.h`**:
- Generic default-None content origin plus an independent producer message id,
  with paired set/clear accessors. Selection offsets and final grouped member
  ids preserve producer ownership. This is evidence about native content,
  rather than a settings-import policy.

**`Telegram/SourceFiles/history/view/history_view_message.cpp`**:
- The normal body draw borrows its existing empty HighlightInfoRequest slot through one Purple call. A neutral const bodyText accessor exposes the exact leaf for current-state comparison. Selection/ripple/reveal/highlight paths retain precedence.
- Plain/rich winning body glyphs mark the actual `textItem()` owner. Rich
  results also require the final native text cursor. Right-action, summarize
  and all three `onlyMessageText` media-suppression replacements clear origin
  and owner together. Native cursor/handler precedence stays unchanged.

**`Telegram/SourceFiles/iv/markdown/iv_markdown_article.h`**:
- One default-false `bodyGlyph` observation on the hit result.

**`Telegram/SourceFiles/iv/markdown/iv_markdown_article.cpp`**:
- Only `HitTextSegment` sets that observation, from `insideText` and the
  underlying `uponSymbol`; wrappers propagate it without synthesizing it.

**`Telegram/SourceFiles/ui/chat/pinned_bar.cpp`**:
- Registers the message bar body as a navigational hint when displayed content changes. The label uses the native bar click, and the right button remains a separate target.

**`Telegram/SourceFiles/history/view/media/history_view_document.cpp`**:
- Two paint hooks give keyboard hints the visible primary file control and corner download rectangles in standalone and grouped documents.
- The normal caption draw has the same empty-highlight hook and a neutral nullable const captionText accessor. Grouped owners remain outside the witness catalog. Nongroup caption reachability is not established.
- Winning open/save/open-with document-card handlers and actual caption
  glyphs mark `realParent` ownership. Caption links and offsets stay intact;
  cancellation, seeking and transcription controls remain unmarked.

**`Telegram/SourceFiles/history/view/media/history_view_gif.cpp`**:
- Winning open/save card handlers, including grouped results, mark
  `realParent`. Spoiler/seek controls stay unmarked; later right-action and
  transcription replacements clear origin and owner. Purple still requires
  positive File classification, so ordinary animation/video hits do not
  become settings-file imports.

**`Telegram/SourceFiles/history/view/media/history_view_theme_document.cpp`**:
- The actual constructed parent-data owner marks the open-document winner.
  No invented `realParent` parameter or cancellation producer is added.

**`Telegram/SourceFiles/history/view/media/history_view_media_grouped.cpp`**:
- Whole-media spoiler/right-action replacements clear provenance. Existing
  member-id rewriting and selection offsets remain unchanged, allowing
  Purple to reject an owner/member mismatch without a group fallback.

**`Telegram/SourceFiles/history/view/media/history_view_web_page.cpp`**:
- Nested attachment provenance is cleared immediately after its returned hit,
  before sponsored, hint or handler replacements. The same native WebPage
  type is used by log-original and fact-check previews.

**`Telegram/SourceFiles/overview/overview_layout.cpp`**:
- Document-handler filename/icon/thumbnail/corner regions mark the actual
  row owner. Date jump handlers and whitespace stay unmarked. These native
  observations do not turn a non-File attachment into an import target.

**`Telegram/SourceFiles/ui/effects/thanos_effect.h`** and
**`Telegram/SourceFiles/ui/effects/thanos_effect.cpp`**:
- Declaration and implementation of a read-only accessor for existing shown
  state, covering the interval between animation completion and queued hide.

**`Telegram/SourceFiles/ui/effects/thanos_effect_controller.h`** and
**`Telegram/SourceFiles/ui/effects/thanos_effect_controller.cpp`**:
- Declaration and implementation of the read-only `geometryBusy()` observer.
  It reads existing effect animation/shown state, collapse animation,
  internal/published collapse gaps and removals still pending a flush
  (`_pending`, which replaced the removal height in upstream v7.3.3). No
  capability probe, forced layout, pointer-existence gate or independent
  precapture/prepend/restore/saved-scroll gate is introduced. Native hide,
  collapse completion and geometry/paint consumption release those fields.

## Inert attachment witness extension

The extension above leaves lib_ui, core and Qt unchanged. The Message and
Document headers add only their respective neutral const leaf accessor
declarations. All transport, admission and native association decisions live
in Purple-owned files registered by purple.cmake. See [ui_witness.md](ui_witness.md)
for the closed grammar, strict wire and explicit remaining qualification gates.

## Unrestricted copying and Markdown export

`iv/iv_rich_message_html_export.cpp` uses `Purple::SetMessageClipboard()`
when ordinary message or selection copy has no native rich blocks.
`history/history_inner_widget.cpp` and
`history/view/history_view_context_menu.cpp` use the same call for grouped
media captions. It applies the configured HTML formatting to the existing MIME
data. See [Copying messages as HTML and Markdown](copy_markdown.md).

`history/view/history_view_context_menu.cpp` adds two Purple menu calls beside
existing Copy actions. `history/view/history_view_list_widget.cpp` delegates
copy/media/selection restrictions to Purple policy with early returns; forwarding
flags remain upstream-owned. See [copy_markdown.md](copy_markdown.md).

`media/view/media_view_overlay_widget.cpp` uses the same Purple copy policy for
media-view clipboard actions. No stored message or peer flag is changed.

## Unrestricted local saving

`history/history_inner_widget.cpp` adds early Purple policy checks for local media
saving and selection, keeps the frozen-session guard, and uses the existing copy
policy for copy/selected-copy checks that also gate batch downloads. Its TTL menu
condition calls the save policy without changing the media's TTL value.

`history/view/media/history_view_save_document_action.cpp` calls the same policy
at the secondary-list TTL save-menu gate and adds an early Purple action hook for
TTL documents in the common menu builder. After that exclusion, one
`AddPlaylistActions` call offers the account-bound playlist picker for qualifying
regular music messages. Purple owns the source token, item
lookup and expiry checks before the dialog and after its callback.

Upstream v7.3.3 routes item save checks through `HistoryItem::forbidsSaving()`,
so `history/history_item.cpp` returns early there under the save policy. That one
hook replaced the policy call in `menu/menu_item_download_files.cpp`, now equal to
upstream, and the early return in `HistoryInner::hasCopyMediaRestriction()`. It
also lifts the TTL and protected-content result for upstream's other
`forbidsSaving()` readers: the media viewer, screenshot protection, the photo
editor source and the external-viewer check. Forwarding flags stay intact.

`info/media/info_media_provider.cpp` adds an early policy return for shared-media
selection after its frozen-session check.

`data/data_story.cpp` adds early policy returns in both download eligibility
checks. Existing media-viewer consumers then expose Save and Show in Folder without
a locked save control. See [user_control.md](user_control.md).

`history/history_item.cpp` adds an early Purple media-factory return, a guarded
`setMedia` call for available TTL service payloads, and Purple cleanup calls after
contents consumption, consumed server editions and the existing self-destruct
deadline. Save-only metadata, invisible rendering, weak action ownership and
expiry checks live in Purple. Its service-text condition also consults Purple's
TTL-placeholder predicate so a full save payload does not suppress service text.
The existing Purple media-factory hook invalidates TTL document save tokens when
the source is replaced.

`api/api_updates.cpp` adds a Purple expiry call at contents-read dispatch, before
the upstream unread-media/mention filter that excludes save-only photo/video.

`history/view/history_view_context_menu.cpp` and
`history/history_inner_widget.cpp` each call Purple to add Save As for an available
save-only service payload. No normal viewer is substituted for a TTL placeholder.

`data/data_peer.cpp` and `iv/iv_rich_message_html_export.cpp` consult the save
policy only at their protected-content export gates. Special-chat, membership,
payload and server-side checks stay in place.

## Peek countdown styles

`Telegram/cmake/td_ui.cmake` has one include of `cmake/purple_styles.cmake`
before its existing style generation call. The Purple file appends only
`purple/purple_peek_controls.style`. Runtime countdown and exit logic stay in
Purple sources and reuse the existing window hotkey hook.

## Focused Peek exit and complete article copy

`history/history.h` extends the existing Purple visibility declarations with an
optional opened-grace argument. Regular callers keep the default; deliberate Peek
exit passes false through the mode, exempt-folder and reachability queries. All
implementation stays in `purple/purple_history.cpp`.

`history/view/history_view_list_widget.h` adds the read-only
`purpleSelectedIdsInOrder()` declaration. Its Purple-owned implementation uses
the same production list-order delegate as ordinary selected-text copy.
`history/view/history_view_context_menu.cpp` delegates the Markdown selection
entry to one Purple action that distinguishes whole messages from fragments.
Full-page resolution, lifetime validation and structural export stay in
`purple_copy_messages.cpp` and `purple_article_markdown.cpp`. The batch
listens for upstream peer-migration updates and revalidates the history's
migration state before every asynchronous continuation and clipboard write.

## Desktop archive v2

`main/main_account.cpp` starts archive capture with the live session and
revokes its deliveries during normal and forced logout. `core/application.cpp`
lets the existing quit event loop poll a bounded text drain. Profile and key
preparation, database work and deletion run on the worker.

`history/history.cpp` and `data/data_session.cpp` post baseline observations,
distinguishing arrivals from ordinary history loads for acquisition.
`api/api_updates.cpp` posts accepted edits, deletes and short acknowledgements.
`history/history_item.cpp` and `data/data_session.cpp` report actual media and
whole-message expiry before the original cache or message is cleared.
`data/data_streaming.cpp` uses stock readers without archive taps. The bounded, no-cache reader still
serves owned Playlist transfers.

`media/view/media_view_overlay_widget.cpp` and
`data/data_document_resolver.cpp` post timed-media observations after the
ordinary viewer or explicit playback action. The original receipt call sites
stay in place. `storage/file_download*.{h,cpp}` lets the existing MTProto
loader give a bounded part to an asynchronous output consumer. Stock callers
keep the default downloader output and cache behavior.

`history/view/history_view_context_menu.cpp` and `window/window_peer_menu.cpp`
delegate Archive actions to the owned boxes and menu code. The same message
context menu continues to expose live Markdown copy. `iv/iv_instance.cpp`
continues to report rich-page responses for that live copy path.

See [archive storage and configuration](archive_storage.md).

## Media playback (round PiP, restart, voice queue, round size)

The feature doc is [media_playback.md](media_playback.md). Every file below
takes one Purple include, `purple/hooks/media_playback.h`, right after its own
header, and `purple/test_media_hooks.py` pins each call. In the two message
list files the include sits beside their older direct Purple includes, since
no facade covers those yet.

**`Telegram/SourceFiles/history/history_inner_widget.cpp`**: +8 -0.
- `HistoryInner::mouseDoubleClickEvent`: one early return through
  `Purple::RestartOnDoubleClick` before `mouseActionStart` (double-click
  restarts the playing voice or round message). It passes the originating
  list as the queued restart lifetime guard, alongside its original window.

**`Telegram/SourceFiles/history/view/history_view_list_widget.cpp`**: +8 -0.
- `ListWidget::mouseDoubleClickEvent`: the same early return and originating
  list guard.

**`Telegram/SourceFiles/history/view/media/history_view_gif.cpp`**: +14 -0.
- The facade include, after the file's own header.
- `Gif::countThumbSize`: one early return through
  `Purple::VideoMessageThumbSize` (the round size).
- `Gif::bubbleWidthLimit`: one early return through
  `Purple::VideoMessageBubbleWidthLimit`, so a round wider than
  `st::msgMaxWidth` is not clipped.
- The older content-origin hunks of this file are listed under "Import
  content provenance and menu routes".

**`Telegram/SourceFiles/media/player/media_player_instance.cpp`**: +74 -0.
- The playback facade immediately follows the file's own header, before the
  timer, saved-playlist adapter and handoff hook includes.
- `Instance::play` and `stop` delegate Song intent admission before native work.
  Repeat One uses a one-shot internal authorization. Purple owns revocation of
  pending playlist reads/resolution and the cross-publication start generation.
- `Instance::play` delegates nested Song requests before touching pending state.
  Purple call guards in `play` and `stop`, and continuation guards in
  `playStreamed`, `clearStreamed`, `setCurrent` and `emitUpdate`, reject older
  writes after synchronous observers request a successor. The authority and
  deferred request slot live in `purple_playlist_player`; Voice keeps separate
  admission, stream and generation guards in `purple_voice_queue` and never
  revokes the Song playlist controller.
- Voice start admission captures settings and native history/topic/sublist scope;
  the pre-pause guard commits it only for the admitted document. The shared
  interruption check excludes songs already stopping or paused, and streaming
  error cleanup uses the current resume flag. Automatic item and playlist
  moves capture their original context, recheck after next-item
  notification and use a one-shot internal Voice token. Voice admission and
  callback guards invalidate stale outer playback updates after manual replay.
  Resume suppression checks the captured preference after clearing the native
  interrupted-music flag. Error cleanup rechecks the same continuation guard.
- `Instance::pauseSongForVoice` opens a scoped native interruption claim before
  the pause notification and checks Voice authority before a late flag write.
  Purple's Song admission clears that claim before newer native Song intent.
  `FinishPlaylistPlayback` retires Voice authority through the same existing
  singleton-finish hook before any callback can enter the destroyed player.
- `Instance::validateShuffleData` delegates owned Song suppression to
  `SkipAccountPlaylistShuffle`. The Purple hook clears the unused stock shuffle
  pager through a callback only after an actual owned Song or deliberate native
  handoff claim. Pending unowned Loading/Retry attempts, retired controllers,
  normal chat and Voice leave the pager alone.
- `Instance::moveInPlaylist`, `previousAvailable` and `nextAvailable` delegate
  Song navigation to the saved-playlist adapter before stock item/chat lookup.
  Optional handled results preserve an exhausted playlist boundary; Voice
  returns nullopt and retains the existing `ConfinedVoiceNext` hook.
- `finish` retires the adapter before deleting the stock player singleton,
  so late resolver completion cannot call a destroyed player.
- The existing `ConfinedVoiceNext` early return after `useIndex` remains
  unchanged for the private-chat voice queue.

**`Telegram/SourceFiles/media/player/media_player_float.cpp`**: floating-round
size, controls, restart and seek visibility hooks.
- The facade include, after the file's own header.
- `Float::Float`: one inserted line after the stock size,
  `size = Purple::FloatPlayerSize(parent, document, size);` (the float keeps
  the in-chat size), and `Purple::DecorateFloat(this, _doubleClickedCallback);`
  as its last statement (hover controls). The constructor passes its own
  double-click callback because the "open the message" button reuses it.
- `Float::mouseDoubleClickEvent`: one early return through
  `Purple::RestartFloatOnDoubleClick` (double-click restarts the round).
- `Float::paintEvent` and `FloatController::toggle`: `Purple::KeepFloatVisible`
  preserves an already-visible current round across the decoder's temporary
  lack of a ready frame during seeking. History hiding, stop, detach and
  first-frame admission retain their existing behavior.

**`Telegram/SourceFiles/media/player/media_player_listen_tracker.{h,cpp}`**:
the tracker owns `Purple::MusicListeningPrivacy`, initialized with the live
app-wide setting and its existing `finalize` callback. The update guard avoids
collecting private intervals; the report guard runs after the existing resets.
The send closure checks a revocable report ticket before both the initial send
and file-reference retries. Privacy transitions discard the current interval,
and destruction invalidates outstanding tickets.

## Media recording (dock, background, PiP, seek, crash safety)

The feature doc is [media_recording.md](media_recording.md); the design is
[media-recording-design.md](media-recording-design.md). So far F9 (seek
back and forward) and F10 (crash-safe recordings) are built. The hooked `.cpp` files take one Purple include,
`purple/hooks/media_recording.h`, right after their own header, and
`purple/test_media_hooks.py` pins each call and each shortcut line. The three
F10 files take `purple/hooks/media_recording_capture.h` instead, which
declares only plain and forward-declared types, so the round recorder in
`td_ui` pulls in no app headers.

**`Telegram/SourceFiles/media/player/media_player_widget.cpp`**: +4 -0. First
Purple edit in this file.
- The facade include immediately follows the file's own header, before the
  sleep-timer UI include.
- `Widget::Widget`: `Purple::DecoratePlayerSeek(rightControls(), ...)` just
  before `setType`, which creates the two seek buttons in the right-hand
  controls; the lambda hands Purple the bar's current track type.
- `Widget::updateControlsGeometry`: `right += Purple::PlacePlayerSeek(...)`
  after the volume toggle, placing the buttons and returning their width.
- `Widget::getTimeRight`: `result += Purple::PlayerSeekWidth(this);`, the
  same width, so the time label and the controls' width include them.

**`Telegram/SourceFiles/media/system_media_controls_manager.cpp`**: +4 -0.
First Purple edit in this file.
- The recording facade include follows the file's own header, then the
  privacy screen include.
- The `commandRequests` handler in the constructor: one early return through
  `Purple::HandleSystemMediaCommand`, only when no video delegate is set. It
  takes skip backward and forward for the active audio track and returns
  false, so upstream runs unchanged, for every other command. This does
  change upstream for audio skips: the step instead of upstream's 15 s, a
  paused track stays paused, and forward stops one second before the end.
  A track Purple declines (not current, unknown length) still gets
  upstream's skip.

**`Telegram/SourceFiles/core/shortcuts.h`**: +2 -0. First Purple edit in this
file.
- `Command::MediaSeekBackward` and `Command::MediaSeekForward`, after
  `MediaNext`. Commands are stored by name, never by number.

**`Telegram/SourceFiles/core/shortcuts.cpp`**: +9 -0. First Purple edit in
this file.
- The facade include, after the file's own header.
- `AutoRepeatCommands`: both seek commands, so holding a key repeats it.
- `MediaCommands`: both seek commands, so their keys are switched on only
  while the player is shown (`ToggleMediaShortcuts`) and never taken from
  text fields, the message list or the media viewer with nothing loaded.
- `CommandByName`: `media_seek_backward` and `media_seek_forward`, which makes
  them bindable in the custom shortcuts file.
- `Manager::fillDefaults`: `set(Purple::SeekShortcutKeys(-1 or 1), ...)`.
  Purple picks `alt+shift+left/right` on Windows and Linux and
  `ctrl+alt+left/right` (Command+Option) on macOS, where Option+Shift+Arrow
  is word selection; upstream binds none of these. The handler is Purple's
  own `Shortcuts::Requests()` subscription, so no handler hook is needed.

**`Telegram/SourceFiles/settings/sections/settings_shortcuts.cpp`**: +2 -0.
First Purple edit in this file.
- Two rows after "Next track" in the shortcuts list, labelled by
  `lng_purple_shortcuts_seek_*`, so the commands can be rebound in the UI.

The floating round's seek buttons ride the existing `Purple::DecorateFloat`
call listed under "Media playback" and add no line there.

**`Telegram/SourceFiles/media/audio/media_audio_capture.cpp`**: +2 -0. First
Purple edit in this file.
- The facade include, after the file's own header.
- `Instance::Inner::Private::WriteData`: `Purple::MirrorRecordingWrite(l,
  l->dataPos, buf, buf_size);` after the size check and before the copy, so
  Purple mirrors every block FFmpeg writes at its offset into an encrypted
  file (F10 voice).

**`Telegram/SourceFiles/ui/controls/round_video_recorder.cpp`**: +4 -0. First
Purple edit in this file (it is in `td_ui`, which already calls Purple from
`attach_prepare.cpp`).
- The facade include, after the file's own header.
- `RoundVideoRecorder::Private::initVideo`: `Purple::RoundMedia::ConfigureVideoEncoder`
  before opening H.264. It supplies a nominal frame rate while keeping microsecond
  capture timestamps, disables frame reordering for repair, and configures x264
  for live packet delivery.
- `RoundVideoRecorder::Private::initEncoding`: `Purple::OnRoundEncodingStarted(this,
  _format.get());` as its last line, after `avformat_write_header`; a failed
  header has already reset `_format`, so Purple gets null and does nothing.
- `RoundVideoRecorder::Private::writeFrame`: `Purple::OnRoundPacket(this, pkt);`
  just before `av_interleaved_write_frame`. Purple clones the packet for its
  own recovery copy; upstream's packet and sent bytes are unchanged.

**`Telegram/SourceFiles/history/view/controls/history_view_voice_record_bar.cpp`**:
+2 -0. First Purple edit in this file.
- The facade include, after the file's own header.
- `VoiceRecordBar::stopRecording`: `Purple::NoteRecordingStop(...)` as its
  first line, with the stop type's ordinal and `ttlBeforeHide`. Purple
  marks the open recordings on Listen and records Send or Cancel; the
  order of `StopType` is pinned by `purple/test_media_hooks.py`.

### Recording continuity (F6/F8)

`history/history_widget.cpp` and
`history/view/controls/history_view_compose_controls.cpp` bind their original
send context and focus callback to the Purple dock. Each `preventsClose` adds
one early adoption call before the stock discard prompt.

`history/view/controls/history_view_voice_record_bar.h` exposes native UI seams
for adopting a paused capture, hiding/restoring a round panel, toggling its pause,
finishing into preview and releasing completed UI state. Their implementations
stay beside the private `RecordLock`, `TTLButton` and `ListenWrap` types because
those types are defined only in that source. They invoke existing native pause,
listen and send paths; the dock's decisions, targets and transfer state remain in
Purple files. Completed payloads are reserved in Purple before deferred native
cleanup, and the old bar's compose and listen activity become false once that
ownership transfers. Its destructor cannot cancel the new owner.

The source routes compose activity, native hide cleanup, lock reset, new-record
preparation and completed payloads through `purple/hooks/recording.h`. The hidden
round retains native recording and lock state while its compose activity is
false. The destructor still cancels that native owner. Hidden key filters cannot
consume typed text. Both history and topic compose implementations use the same
compose activity hook. Their send contexts are frozen before capture starts and
remain frozen after native handback.

`mainwidget.cpp` attaches the activity dock, adds its height to the existing
bar stack, and places it in both column layouts.
`purple_recording_dock.cpp` stacks the Delete my messages strip below any
docked recording.

`ui/controls/round_video_recorder.cpp` adds one geometry guard and two painting
calls into `purple/hooks/round_recording.h`. Geometry alone cannot shrink the
preview because its painter uses the encoder-independent logical side. Purple
sets the painter window and supplies the logical shadow rectangle, preserving
the camera and encoder. This is the only reason for the two painting hooks.

## Upstream v7.3.3 merge

@Opus5.5/high [2026-10-31 Sat]

Merging v7.3.3 (5c674f1f6a) into dev 7916710aa8 resolved 33 conflicts. Upstream
files went from 154 files, +2,518 / -887 to 152 files, +2,405 / -1,184; the
larger deletion count is upstream's grown `external_control.cpp`, which the fork
keeps deleted.

New hooks:
- `storage/storage_domain.cpp`, `PasscodeDerivation::run()` and `keyFor()`: one
  guarded `Purple::PreferPasscodeForWrap` call each, +4 lines apiece. They replace
  the startModern and checkPasscode retries; the file went from +35 / -10 to
  +21 / -1.
- `history/history_item.cpp`, `forbidsSaving()`: one early return, +3 lines.

Moved hooks, with the same calls in the new upstream shape:
- `ui/widgets/chat_filters_tabs_strip.cpp` and `window/window_filters_menu.cpp`:
  `ShowViewTabMenu` and `FillViewMenu` are now an early return that pops the menu
  Purple filled, before upstream builds its own. The rest of both files follows
  upstream; they shrank from +84 / -66 and +70 / -51 to +33 / -16 and +29 / -12.
- `history/view/history_view_list_widget.cpp`: upstream moved the focus-in body
  into `announceAccessibilityFocusedChild()`, which now carries the
  `InvalidateUiWitness` call.
- `info/media/info_media_list_widget.cpp`: the import-settings file action now
  opens the document branch of upstream's rebuilt context menu.
- `apiwrap.cpp`, `api/api_updates.cpp`, `ui/chat/attach/attach_prepare.*`,
  `history/view/media/history_view_gif.cpp`, `main/main_account.cpp`,
  `payments/payments_non_panel_process.*`, `boxes/star_gift_box.cpp` and
  `boxes/url_auth_box.cpp`: same hooks on upstream's changed lines.
- `ui/effects/thanos_effect_controller.cpp`: `geometryBusy()` reads upstream's
  pending-removal list instead of the removed removal height.

Removed hooks: the policy call in `menu/menu_item_download_files.cpp` and the
Purple line in `history/view/history_view_top_peers_selector.cpp` (both files now
equal upstream), and the save-policy return in
`HistoryInner::hasCopyMediaRestriction()`.

Purple-only follow-ups to removed upstream APIs: `sessionControllerValue() |
rpl::skip(1)` for the dropped `sessionControllerChanges()`,
`MarkAsReadMenu::AddChatListAction` for `Window::MenuAddMarkAsReadChatListAction`,
the TimeId `destructAt` in `purple_user_control.cpp`, and `MediaPhoto::Args`.

The watch count of `TopPeers::list()` callers rose to 4 with upstream's new
`data/components/recent_money_recipients.cpp`, which reads the list Purple
already filters at its source.

The round bubble lock callback calls `ToggleRoundRecordingPause`, sharing the
strip adapter that temporarily restores native control ownership. The native
voice bar exposes `purplePauseChanges` from its pause variable so the strip
observes resume after both native recording and pause state have settled.

## Sync chat update pickup

`api/api_updates.cpp` calls `ObserveAutomaticSyncUpdate` at update dispatch and
`ObserveAutomaticSyncMessages` for global and channel difference message vectors.
The service filters the account's bound chat, coalesces bursts and suppresses
local issued message ids before requesting the existing automatic sync check.

## Media auto-reply

`api/api_updates.cpp` forwards actual new-message updates with difference-state facts and final outgoing message IDs to the Purple adapter. The adapter owns eligibility, account fencing, durable reservations and exact native replies.

## Desktop sleep timer

`media/player/media_player_instance.cpp` delegates end consumption before repeat
and playlist movement, gates the voice finish resume, and delegates pending
manual-song advance in play and playPause. Explicit play and seeking clear that
pending choice. Its narrow clearSleepTimerResumes extension clears both delayed
resume flags without changing playback.

`media/player/media_player_widget.cpp` delegates button creation, placement,
reserved width, visibility and dropdown coexistence to Purple. The timer button
is outside the fading controls and never covers the title.

`media/view/media_view_overlay_widget.*` and `media_view_pip.*` expose pause-only
methods and delegate streaming facts, clearing and teardown to Purple. Bound
identity is document/message plus player kind, with shared-stream identity for
viewer/PiP handoff. The overlay clears its call-resume flag; PiP has none. These
methods never call playbackPauseResume. The overlay updates the timer at the
streaming handoff and clears its seek state before either upstream restart path.

`core/application.cpp` starts the timer service after the player and finishes it
before window and media teardown. `core/shortcuts.*` register the unbound command;
`settings/sections/settings_shortcuts.cpp` adds its stock shortcuts-page row.

Repeated audio startSeeking calls retain the captured same-item drag intent
and refresh transient ids in Purple. BeginAudioSeek marks every start’s own
pause as temporary; native seams and all video seek corrections stay the same.

Sleep timer seek correction: Instance startSeeking, pause, play/playPause,
finishSeeking and cancelSeeking delegate exact-item seek intent to Purple. The
expiry resume-clearing extension marks only an in-flight matching seek. Viewer
and PiP progress/finish/toggle hooks delegate stream-bound intent; their pause
ports consume pausedBySeek before the already-paused guard. Native restart
algorithms remain unchanged, and explicit user intent supersedes expiry.

## Desktop playlist and timer composition

Song call frames cover ordinary native calls and asynchronous streaming updates
through their last synchronous publication. Purple owns the frame lease and
stream delivery token; upstream only obtains guards and checks them before
continuing native mutations. A retired Song stream cannot deliver a copied
update into its successor, including replacement by the same document.

The end seam checks the current frame, current item and fresh native end state
after the update notification, consumes the timer before Repeat One or movement,
and checks again after timer publication. Explicit admitted Play consumes timer
intent only after one-shot playlist admission and deferred delivery. Pending
manual timer advance delegates owned-playlist exhaustion to Purple and does not
fall through into replay. Voice remains outside Song frame/token authority.

Native seek and pause scopes retain the frame through seek completion and
resume-flag writes. The timer's same-item held-seek and viewer/PiP intent rules
are retained. These hooks are integrated and production-compiled; complete host
and native/GUI qualification remain pending.

The combined source-relative changes in upstream files are:

- `core/application.cpp`: +3 / -0.
- `core/shortcuts.cpp`: +1 / -0.
- `core/shortcuts.h`: +1 / -0.
- `history/view/media/history_view_save_document_action.cpp`: +2 / -0.
- `media/player/media_player_instance.cpp`: +190 / -7.
- `media/player/media_player_instance.h`: +1 / -0.
- `media/player/media_player_widget.cpp`: +19 / -2.
- `media/view/media_view_overlay_widget.cpp`: +42 / -2.
- `media/view/media_view_overlay_widget.h`: +3 / -0.
- `media/view/media_view_pip.cpp`: +29 / -2.
- `media/view/media_view_pip.h`: +2 / -0.
- `settings/sections/settings_shortcuts.cpp`: +1 / -0.
- `window/window_main_menu.cpp`: +2 / -0.

Sleep expiry revokes pending playlist admission in the Purple timer controller
before pause or publication, then holds a fresh Song frame. The native Play and
playPause seams delegate recovery of an expiry-interrupted, already-stopped owned
row after the end-item manual-advance hook. The normal paused resume remains in
stock code. Cancellation, queue retention and fresh recovery policy live in
Purple; no native Stop is introduced by expiry.

The first owned explicit resume after expiry waits behind active Song frames
using fresh cursor admission, then invokes stock resume. The playPause recovery
hook is restricted to its Play branch so a user's Pause remains a pause.

A user Pause cancels an admitted but undelivered expiry resume before checking
its native frame, and obtains a fresh pause frame if that queued resume revoked
the enclosing one. The timer's own pause consumes a one-shot Pause token first;
it does not cancel a manual resume requested after expiry. This distinguishes
actual pause intent without changing the existing Play/Stop tokens.

Expiry resume intent is admitted before the existing native frame check. Its
one-shot Resume token is consumed at deferred delivery entry, before any native
publication, so nested user commands cannot inherit it. Both native toggle
intent and Pause are classified before testing an older revoked frame.

Queue-mode extension: global settings, saved-snapshot order, shuffle permutation,
repeat wrapping and bounded unavailable traversal live in the Purple player.
The additional native hook is an early return in validateShuffleData because
its recursive SharedMediaMergedViewer pages belong to the song's chat, not the
saved playlist, and would otherwise run unused under global Shuffle. The
existing ordinary shared-media window is unchanged.

## Playlist player label and hover routing

- `media/player/media_player_panel.cpp`: `Panel::refreshList` asks
  `CurrentAccountPlaylistTarget` inside its peer-selection lambda. An owned
  playlist returns no peer, allowing the stock list-removal path to close it.
- `media/player/media_player_widget.cpp`: the label branch of
  `Widget::mouseReleaseEvent` delegates to `OpenAccountPlaylistFromPlayer`
  after checking the same pressed/hovered label. `updateOverLabelsState`
  includes `AccountPlaylistTrackClickable` in the existing cursor decision.
- Purple owns target/session/route checks and box opening. Voice, another
  account, pending unowned playback and a retired controller fall through.

### Playlist desktop download foundation

The download foundation adds no upstream hooks. Purple-owned worker and service
commands preserve client-local preferences and inventory. The proposed Desktop
adapter uses the public resolver, uniquely owned streaming loader/downloader,
dedicated reader, file location and account-local storage APIs. Shared document
loaders and shared readers are not used for transfer ownership. Playlist player and virtual-list interfaces are unchanged.

### Managed playlist cache readers

`media/streaming/media_streaming_reader.h` grants the Purple cache bridge access
to native cache slice flushing. `media_streaming_reader.cpp` delegates the
finalization decision to that bridge before the existing body. Only dedicated
managed playlist readers register with the bridge. Their final native slice
writes drain through an asynchronous database FIFO callback; their destructor
then skips the ordinary synchronous cache barrier. Cancelled managed readers
discard resident partial slices. Unregistered readers retain the original
finalization path. This seam prevents main-thread cache I/O waits at account
retirement without duplicating native cache serialization.

### Desktop Music index

`main/main_account.cpp` includes `purple/hooks/music_index.h` and calls
`StopMusicIndex` before ordinary and forced logout. This revokes the account
worker's pending database transactions. The existing playlist menu hook in
`window/window_main_menu.cpp` also adds the Music entry.

### Music layout and chat palette

- `mainwidget.cpp` uses Purple's Music-only sidebar preference when placing the
  chat area. It also suspends the third-column widget, shadow, and resize area
  while Music is open, and skips automatic third-column changes until Music
  closes. The regular layout keeps its saved sidebar preferences.
- `mainwidget.cpp` and `mainwidget.h` let Purple's Music section take over the
  song toolbar and its layout space when its own transport is active.
- `ui/widgets/continuous_sliders.cpp` and `.h` expose an opt-in reversed
  horizontal direction for painting and seeking. The Music progress slider
  selects it when the interface is right to left.
- `boxes/peer_list_box.cpp` compares raw queries for Purple's chat palette so
  punctuation, handles and international phone numbers reach its exact matcher.
  The palette opens at the compact picker height.

### Purple version in menu footer and About box

- `window/window_main_menu.cpp`: includes `purple/purple_version.h` and calls
  `Purple::SetupMainMenuVersion(_version, controller)` after upstream's version
  link setup to display the short Purple version next to the upstream version
  with click-to-copy for the full version line.
- `window/window_main_menu_helpers.cpp`: includes `purple/purple_version.h` and
  calls `Purple::VersionTooltip(...)` in `AddVersionLabel` so hovering the
  footer shows the full Purple version alongside build date and Qt version.
- `boxes/about_box.cpp`: includes `purple/purple_version.h` and calls
  `Purple::AddAboutVersion(layout, box)` below the upstream version button. See
  [version.md](version.md).

### Shareable diagnostics

- `logs.cpp`: initializes Purple diagnostics with the validated working
  directory and forwards Purple main-log messages to its independent rotating
  log.
- `data/data_chat_filters.cpp` and `history/view/history_view_translate_tracker.cpp`:
  tag their existing Purple messages with the Work Mode and Translation
  subsystems.

### Purple settings navigation

- `settings/settings_builder.{h,cpp}` supports registry searches rooted at a
  settings section, section search keywords, optional keyboard tab stops,
  and a right-hand label on native section rows.
- `settings/settings_search.{h,cpp}` accepts a root and landing page for
  scoped search. Purple uses the same pinned search field, result controls,
  and back-stack state as global Settings search.

### Bot thread edit refresh

- `boxes/peers/edit_forum_topic_box.cpp`: refreshes the edited bot thread by
  ID after a successful or already-applied edit. The topic model refreshes
  the chat-list entry and notifies the Purple topic picker.
- `history/view/history_view_top_bar_widget.cpp` repaints the open thread
  header when the active topic's title changes.
- `window/window_controller.cpp` refreshes the native window title when the
  displayed topic's title changes, including in its separate media window.

### Forum topic paging

- `data/data_forum.{h,cpp}` exposes whether the last page request failed.
  The next-unread command uses it because the stock list is marked loaded
  on both completion and failure. Reload clears the failure flag.

### Per-chat translation exclusion

- `history/view/history_view_translate_bar.cpp`: includes
  `purple/purple_translation_policy.h`, checks `Purple::ChatTranslationDisabled`
  on `Purple::ChatTranslationExcludedChanges`, and adds the exclude action to
  the bar menu via `Purple::AddTranslateBarExcludeAction`. The Purple action
  presents its Undo button through the account-scoped notice router.
- `history/view/history_view_translate_tracker.cpp`: gates `_trackingLanguage`
  on `!Purple::ChatTranslationExcludedValue(peer)`.
- `history/history.cpp`: guards `History::translateOfferFrom` with
  `Purple::ChatTranslationExcluded(peer)` via the existing `purple/hooks/history.h`
  facade.
- `window/window_peer_menu.cpp`: `Filler::addToggleMuteSubmenu` drops upstream's
  refusal of chats with topics, so they can be muted from the chat list.
- `window/window_peer_menu.cpp`: `Filler::fillProfileActions` adds upstream's
  own Archive / Unarchive, above Add to folder, for a chat in the chat list.
- `window/window.style`: `windowArchiveToast` has a smaller `minWidth`, so its
  text wraps beside the icon instead of losing the last word.
- `window/window_peer_menu.cpp`: delegates the chat menu toggle to
  `Purple::AddPeerTranslateMenuAction` at the start of `Filler::addTranslate`.
- `boxes/language_box.cpp`: adds the **Don't Translate Chats** row in
  `LanguageBox::setupTop` via `Purple::AddExcludedTranslationChatsRow`. See
  [translation.md](translation.md).
**`Telegram/SourceFiles/data/data_histories.cpp`**: when a provisional
topic's creation request fails, clear its queued send IDs and deliver the
error through the normal send failure callbacks. This covers the stock and
Purple entry points to the provisional composer.

### Download priority and stuck downloads

- `media/player/media_player_instance.cpp`: `Instance::playStreamed` calls
  `Purple::PrioritizePlayback` right after `lockPlayer`, so the playing song,
  voice message or round video streams ahead of every other download.
- `storage/download_manager_mtproto.h`: forward-declares
  `Purple::DownloadScheduler` and makes it a friend of the manager, of its
  `Queue` and of the task, so Purple can read the queues, the session balance
  and which tasks have parts in flight without copying them.
- `storage/download_manager_mtproto.cpp`: includes `purple/hooks/downloads.h`;
  `trySendNextPart` asks `Purple::NextDownloadTask` instead of
  `queue.nextTask`. Purple keeps the stock order, gives every fourth part to
  the longest-waiting ready task, and runs the stuck-download watchdog. See
  [media_playback.md](media_playback.md).

### Saved voice transcripts

All hooks go through `purple/hooks/transcripts.h`. See
[voice_transcripts.md](voice_transcripts.md).

- `api/api_transcribes.cpp`: `toggle` opens `Purple::SavedTranscript` before it
  transcribes; `apply`, the `load` answer and `localFinished` hand each entry to
  `Purple::KeepTranscript`, which ignores unfinished ones.
- `history/history_inner_widget.cpp`: `addReplyAction` ends with
  `Purple::AddCopyTranscriptAction`, so both the bubble menu and the
  play-button menu get it.
- `history/view/history_view_context_menu.cpp`: the same call before
  `Purple::AddMarkdownDocumentCopyAction`, when nothing is selected.

### Forwarding as copies

All hooks call `purple/purple_forward_copies.h`. See
[forward_copies.md](forward_copies.md).

- `apiwrap.cpp`: `forwardMessages` hands a draft with a restricted message to
  `Purple::SendForwardCopies` and reports success, before any request.
- `boxes/share_box.cpp`: `DefaultForwardCallback` does the same for each chosen
  chat, after the comment, and leaves out the stock "forwarded" toast.
- `api/api_forward_reply.cpp`: a restricted message cannot be forwarded as a
  reply, which needs a real forward.
- `Purple::AllowsForward` replaces `HistoryItem::allowsForward` where one
  message or album is offered: the menus and drags in
  `history/history_inner_widget.cpp`, `history/view/history_view_list_widget.cpp`,
  `history/view/history_view_context_menu.cpp`,
  `dialogs/dialogs_inner_widget.cpp` and `dialogs/dialogs_news_list.cpp`, the
  share button beside channel posts (`history/view/history_view_message.cpp`),
  and the media viewer (`media/view/media_view_overlay_widget.cpp`), which
  leaves out Share at time for restricted videos: a copy cannot carry the time.
- `Purple::SelectableForForward` replaces it where a selection is counted: the
  first two of those files, and the `info/media`, `info/global_media` and
  `info/downloads` providers. A poll in a selection does not disable Forward; it
  is skipped with a notice.
- `history/view/controls/history_view_forward_panel.cpp`: the panel's first line
  passes through `Purple::ForwardCopiesFrom`, and the rules for hiding the
  sender's name (Premium for formatted articles) look only at
  `Purple::ForwardedNormally`.
- `history/view/history_view_context_menu.cpp`: `AddSelectRestrictionAction`
  says that Purple sends a copy, for a message that can be copied.

### News left out

- `api/api_news_feed.cpp`: `NewsAvailable` asks `Purple::NewsOffered`
  (`purple/hooks/news.h`) first and answers no, whatever the server's
  `news_feed` setting says. The main menu entry, the News section and the channel
  buttons all follow `NewsAvailable`, so they behave as for an account without
  News. At a merge, check that new News entry points still ask it.
