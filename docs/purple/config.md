# Fork configuration

Purple Telegram keeps its own settings in plain TOML, outside Telegram's
encrypted `tdata`:

    $XDG_CONFIG_HOME/purple-telegram/settings.toml
    $XDG_CONFIG_HOME/purple-telegram/settings.toml.good
    $XDG_CONFIG_HOME/purple-telegram/state.toml

falling back to `~/.purple-telegram/` when `XDG_CONFIG_HOME` is unset.
`settings.toml` is created with commented defaults on first run.

Three more files appear in the same directory once screen time is switched on:
`screentime.log`, the append-only event log, `screentime_snoozes`, the day's
snooze count for a hard budget's cover, and `screentime_notices`, the soft
budget bulletins already shown today. None of them exists while
`[screen_time] enabled_p` is false, and none of them ever leaves the machine.

`proxy.toml`, when present, sets this machine's proxies at launch; see
[proxy_file.md](proxy_file.md). It is never synced either.

`low_data.toml`, when present, holds this machine's switch for the text-only
mode for very slow connections; see [low_data.md](low_data.md).

## Call snapshots

The app-wide `[call_snapshot]` table controls eligible streams, labels,
quality, file format, the output folder and clipboard behavior. See
[Call snapshot](call_snapshot.md#settings) for defaults and accepted values.

## Privacy cover

Configure world clocks in the app-wide `settings.toml` or through **Customize
settings → Notifications & Last Seen → Privacy screen**.

```toml
[privacy_screen]
world_clocks = [{ zone = "Asia/Tehran", label = "Tehran" }]
weather_town = "Oslo"
```

The world clock list is empty by default. Enter IANA time zone IDs. The
optional label appears on the cover. Purple displays one clock per current
UTC offset, with the system clock first. The clocks follow the system's
12- or 24-hour time format and show day offsets relative to the device date.

`weather_town` names the town or postal code for the cover's forecast on all
your devices. To change one device, put the same setting in its `local.toml`,
which sits in the same directory and never syncs:

```toml
[privacy_screen]
weather_town = "Bergen"
```

The local value wins, then the shared one, then the choice made in Settings.
Either file also accepts `"@here"` for the approximate current location and
`"@off"` for no weather. The Settings row shows the value in use and whether it
comes from this device or all devices. Android has no privacy cover, so it
keeps the setting but does not use it.

Purple looks the name up with Open-Meteo and uses the first match, so use a
postal code if the name is ambiguous. No location is requested while a town is set.
Leave it out, or empty, to use the choice in Settings.

The weather source and units are otherwise set on this device in **Privacy screen
weather**. With no saved choice, the source is approximate current location.
An explicit Off, including a saved blank city from the original weather
setting, or a previously configured town is preserved. Purple requests
system location when the cover is visible and needs a forecast. If the
system lookup has no fix, Purple uses [Free IP API](https://freeipapi.com/)
to estimate the location from the request's public IP address. On macOS,
this requires location permission and enabled Location Services. The IP
lookup can start when Core Location first reports that it has no fix,
while Core Location continues looking. A VPN or proxy can give the exit's
city. Purple keeps only a cell rounded to 0.1 degrees in memory,
refreshes it at most once every six hours after a successful lookup, and
replaces it when a system fix arrives. The forecast status marks an IP
estimate as approximate.
If Purple has no forecast, the cover shows a short reason beside the clocks
in the current-conditions slot. It distinguishes location access problems, town
lookup failures, connection and proxy errors, and forecast errors. Loading
appears after three seconds during the initial forecast wait. It appears
immediately when system location has no fix and an IP lookup is pending.
With weather Off, the cover shows no weather status.
**Settings → Purple → Privacy screen weather** shows the
location status and offers town or postal-code search. Full covers show a
timeline of up to 24 hours and a shared-scale range for each of the next three days.
Narrow or short covers use up to 12 hours. Short covers omit the daily band
and smallest covers keep the clocks, current conditions, and controls. The
forecast uses the forecast area's time zone and collapses the precipitation
lane when every sample reports zero. It credits Open-Meteo alongside the last
update time. Forecasts, town searches, and IP location lookups use an
enabled SOCKS5 or HTTP app proxy, with its configured credentials. In-flight
weather requests switch routes when the app proxy changes. System proxy mode follows Qt's system proxy
handling. Requests go direct with MTProto, Web, or a disabled app proxy.
macOS street address lookup uses Apple's system service outside the app proxy.
On macOS a location request has a 30-second timeout. A transient undetermined
authorization during an authorized lookup waits for a result or the timeout
without opening a permission dialog. While the cover is up, failed location
attempts retry after one, five, then fifteen minutes. Failed IP lookups use
the same retry intervals and leave the cover showing “Location unavailable”.
The app's `log.txt` records authorization, system and IP location outcomes,
forecast outcomes, network error codes, and proxy mode under `Purple Weather:`.
These entries omit IP addresses, coordinates, city names, response bodies,
and proxy details beyond mode.

## Why a separate file

Telegram's own settings are a single serialized blob inside `tdata`. Adding a
field to it means editing `Core::Settings::serialize()` and
`addFromSerialized()`, which is the one place in the codebase where a mistake
corrupts saved settings, and which upstream appends to regularly - a guaranteed
rebase conflict.

A separate file avoids all of that, survives a Telegram data-directory reset, and
can be fixed by hand if the app ever refuses to start. The tradeoff is that it
sits in plaintext rather than in the encrypted store. That is fine for feature
flags and deliberately not fine for anything secret; API credentials stay outside
the repository in `../tdesktop-libs/api_credentials.sh`, as
[docs/mac/build.md](../mac/build.md) describes.

## Two files, two owners

`settings.toml` is yours. The app reads it and makes only surgical writes to it:

- the Premium toggle in Settings, which rewrites the single value token of
  `[premium] enabled_p`,
- adding and removing list members, which edits one line of a `members` array.
  That is the `Work Mode` submenu on a chat's context menu - see
  [work_mode.md](work_mode.md).
- creating a list, from `New list...` at the foot of that same submenu, which
  appends an empty `[lists.x]` table after the last one already there,
- pinned orders, when a preset or one of its views owns one - dragging a pinned
  row rewrites that array.

The one write that is not surgical is an import from Saved Messages, which
replaces the whole file after asking - see below.

Neither re-serializes the document. Both locate what they need through toml++
source regions and edit the raw lines, so comments, blank lines, alignment and
key order all survive. `enabled   =    true   # keep ads away` comes back as
`enabled   =    false   # keep ads away`, spacing and comment intact.

`state.toml` is the app's. It holds the active preset and why it is active, the
focus-sync memory, the schedule's pause flag, the moment that pause runs out and
its last target, the per-account Peek timers, the last seens read by trading, and the cached
resolution with its named lists' definitions. It is rewritten
whenever any of that changes, carries no comments, and preserves nothing. That
is the entire reason it is a separate file: state churns constantly, and it must
never touch the mtime of the file you are editing by hand.

It is reloaded live too, which is not something a machine-owned file needs but
keeps it hand-editable now that the preset box is a second writer to the same
fields - see [work_mode.md](work_mode.md). The app's own writes come back
through the same watch, compare equal to what it just wrote, and do nothing.

Both are written through `QSaveFile`, which writes a temporary alongside the
target and renames over it, so a crash mid-write cannot leave a truncated config.

`settings.toml.good` is the app's last accepted copy of `settings.toml`. Each
successful parse of the real file replaces it atomically. If the real file is
missing or has a syntax error, the app parses this copy for its active settings
while retaining the real file's text and parse problem for any later surgical
write. The Work Mode box says when it is using the copy. It is not an import
backup: `settings.toml.import.bak` and `settings.toml.bak` hold the pre-import
file and `.good` must not be edited by hand.

A valid file that deletes the active preset replaces `.good` too. The running
preset then uses `resolved_cache` in `state.toml`, including the saved name,
title, members and kinds of its lists in `[[resolved_cache.list_defs]]`.
Live-file definitions always win; the snapshot supplies only missing names.
Membership-only settings edits refresh the snapshot even when the preset's
resolution is unchanged. Normal leaves it intact, and remains a way out when
the file defines no presets. Older names-only caches cannot recover lists that
have already disappeared. See
[work_mode.md](work_mode.md#when-the-active-preset-stops-resolving).

The snapshot grows with the referenced lists' memberships, so `state.toml` can
be much larger than it was before. Desktop reads the whole state with
`QFile::readAll()` on startup and reload; it has no small state-file cap.

## Time pulse

The synced, app-wide `[time_pulse]` table enables a visual reminder every five
minutes of active use by default. **Boldness** controls how prominently all
levels appear and defaults to `bold`. The table also controls the timing,
repeating cycle, elapsed-time label and each level's appearance. Open
**Settings → Purple → Time pulse** to change it. See [Time pulse](time_pulse.md)
for the full example and preview command.

```toml
[time_pulse]
boldness = "bold"
```

## Hint badges

The app-wide `[hints]` table controls transient keyboard badges in window hints,
message hints and their action menus. The next capture uses the new settings.

```toml
[hints]
badge_opacity_percent = 80
symbols_p = true
timeout_seconds = 180
```

Choose an integer from 60 to 100 for the fill opacity. Text and outlines stay
opaque. An invalid opacity retains the last valid value, or 80 on first load.
Set `symbols_p = false` for color and shape alone. Reversible Close has a
rounded red border. Destructive actions have clipped red corners.

`timeout_seconds` closes hints after that many seconds without a key press
(0 to 3600; `0` never closes them on its own). Each key press restarts the
count. A click, a scroll, `Esc`, `C-g` or leaving the window still cancels at
once. Window hints survive layout changes elsewhere in the window, such as a
progress line appearing or a new message in a busy chat: labels follow targets
that move and disappear with targets that go away, and the hints close only
when no target you could still type is left.

## The third file, which is nobody's

`readme.md` in the same directory is generated. It is written from `kReadme` in
`purple_readme.cpp` on every launch, only when what is on disk differs, and
anything hand-written into it is lost the next time the app starts - which it
says in its own first line.

It exists because the config directory taught nobody anything. `settings.toml`
carries comments, but the schema lived only here, in a repository the person
editing the file may not have checked out. A reference beside the file being
edited answers the question where it is asked.

It is a different document from this one on purpose. This file is about why the
config works the way it does; `readme.md` is about what you may type, in the
order the questions arrive: the keys, then the defaults, then what to do when it
is not doing what you meant. Design reasoning stays in
[work_mode.md](work_mode.md). Both have to be updated when a key changes, and
the parser is the arbiter of which one is right.

The only thing in it that is not a constant is the path to `log.txt`, which is
substituted from `cWorkingDir()` because it is the one line nobody can guess.

## Syncing between devices

`settings.toml` is per-install: two machines have two files, and nothing keeps
them in step by itself. Two actions move one to the other, with Saved Messages
as the transport:

On desktop, **Settings > Purple > Sync across devices** keeps the
file in step with your other devices through one account's Saved Messages, by
hand. **Check Saved Messages** reviews the sync records there and offers one
next step: **Publish settings**, **Join sync**, **Review update**, **Choose
settings**, **Publish changes** or **Finish sending**. An update or choice
shows what changes, with **Show lines** for the lines, before it writes;
anything sent follows a fresh check and a confirmation. Every file sync
replaces is kept in **History**, and **Undo last update** puts the last one
back. When more than one account is signed in, you must choose which account
to check. Nothing runs in the background. See [sync.md](sync.md) for details.

- **Settings > Purple > Send settings to Saved Messages** posts the
  current file to your own Saved Messages as a document called `settings.toml`,
  captioned with its schema version, the local time and the platform. It asks
  first, because the file names chats.
- **Right-click that message > Import Purple settings**, in Saved Messages,
  reads it back. It parses before it writes, so a file that is not valid TOML
  is reported and nothing is touched; otherwise it shows the date, the account
  whose Saved Messages hold the file (name and public username, never the
  phone number), the schema version and the number of parser warnings, and
  replaces the file on confirm. The watcher then reloads it like any other
  edit. It works in any window for the account that window shows, including
  a separate account window opened with Ctrl-click (Cmd-click on macOS) in the
  account switcher while another account is the active one. If the window
  that asked is closed or switches to another account before the question
  appears or is confirmed, nothing is imported and the app says so.

On desktop the menu action belongs to the file you point at in the current
window. Right-click its document card, including the open, save or open-with
area, or an actual glyph in its message body or document caption. Plain body
text and document captions keep their inline links; rich body text qualifies
only where its native result has the text cursor. Dates, headers, empty text
space, reactions, reply buttons, spoilers and other controls do not offer
import. A file inside a web preview, fact-check or log-original preview does
not qualify. The attachment must be a file in that account's own Saved
Messages, named `settings.toml` (case-insensitive), with a positive size no
larger than 4 MiB. A message still sending, an upload or a current download
omits the action.

The same action is available in Saved Messages' **Files** section on the
file's filename, icon, thumbnail or document download control. The date link
and whitespace do not qualify. Files supports mouse context menus only; a
keyboard menu there has no focused file authority and omits import.

All three menus omit import while actual text or messages are selected, a
drag or reorder is being prepared or is active, selection mode is animating,
or an editor overlay is active. They also wait for settled, visible layout
in the active receiving window. An empty finished text anchor or completed
touch bookkeeping alone does not hide the action. In history, a keyboard
menu imports only the actual visible accessibility-focused message's own
file. For a group this normally means the visible leader's attachment; it
never substitutes another member or the file under an old mouse hover. A
pointer menu can import the exact group member whose content was hit.

The first time an account's chat list appears after the app starts, while
that account is the active one, the app also looks for a newer `settings.toml`
in its Saved Messages and offers it once, naming the account and the date it
was sent. It never offers a file from another signed-in account. See
[sync.md](sync.md).

Saved Messages is the version history. Every send is a message with a date on
it, they stack up in one chat, and picking an older one is picking an older
config - so there is nothing here that keeps revisions, because the chat
already does.

The previous file is kept, byte for byte, as `settings.toml.import.bak` and
`settings.toml.bak` beside it, both written before the import replaces
anything; if either cannot be written, nothing is imported. There is exactly
one of each, overwritten on every import: they are there for the "that was
the wrong file" moment, and a numbered series would silt up a directory people
read by hand when Saved Messages is already holding every version worth going
back to. The import backup is the one with the same meaning on Android, where
an editor save refreshes `settings.toml.bak` but leaves it alone.

`state.toml` is not sent or replaced by an import. The active preset and the
running timers are what *this* machine is doing, not what your settings are.
The settings reload can refresh its cached resolution and list snapshot.

See [sync.md](sync.md) for why it is Saved Messages and not git or a server.

## Editing it while the app runs

`settings.toml` is watched and reloaded live. The watch is on the directory
rather than on the file, because editors that save by writing a temporary and
renaming it over the original leave a file watch pointing at an inode nobody
will ever write to again. Reloads are debounced by 250ms, since a single save
can produce several filesystem events and reloading halfway through one would
flash an error banner every time you hit save.

Deleting `settings.toml` is also a reload. If `settings.toml.good` is parseable,
the app keeps running from that last accepted copy until the real file returns.

## What happens when it is wrong

The file is hand-written, so nearly everything recoverable is a warning that
leaves usable settings behind rather than a hard failure:

- An entry naming a list with no `[lists.x]` table claims nothing, and says so.
  It looks identical to an entry that is working, which is exactly why it warns.
- A `"*name"` reference to a set that does not exist is dropped. So is one that
  refers back into itself, however many hops it takes.
- A name mentioned twice in the same directive keeps its first mention. That is
  forced for a `list_order`, where order *is* capture, and folders follow the
  same rule so there is one to remember rather than two. The duplicate is
  reported unless the earlier mention came from a spread - overriding one entry
  and then splicing in the defaults is the idiom spreads exist for.
- A preset named `normal` is refused; that name is the bypass.
- A preset that names no list at all is legal and hides everything, which is
  said out loud rather than left to be discovered.
- A schedule rule or focus-sync action naming a preset that does not exist is
  skipped. A *disabled* rule is left alone, so the example in the starter file
  does not complain on every start.
- Keys the old model used - `show`, `notify` and `locked` on a list, `inherit`
  and `overrides` on a preset, `show_p` and `groups_require_mention_p` on an
  entry, `filtered`, `include_in_main_view_p` and `pinned_only_p` on a folder,
  `enabled` anywhere, a top-level `list_order` -
  are reported by name, with what to write instead. Silence there would let a
  file that is doing nothing look like one that works, which is exactly what a
  folder still saying `include_in_main_view_p` would do: include nothing.
- Duplicate member ids are deduplicated on read, keeping the order you wrote.
- A list whose name starts with `*` is refused: nobody reading the file could
  tell it from a set reference.
- A `version` newer than the build understands is warned about and then read
  anyway; one that is not a whole number, or is below 1, is warned about and
  read as 1. A missing one is not warned about at all.
- A hotkey that a message field has already claimed for a formatting action is
  warned about, naming the action. Such a key works everywhere except with the
  composer focused, where Qt calls the sequence ambiguous and fires neither
  binding - silently. The reserved ones are `Ctrl+B`, `Ctrl+I`, `Ctrl+U`,
  `Ctrl+K`, and `Ctrl+Shift+` with `X`, `M`, `N`, `P`, `D` or `.`.

Only one thing is fatal, because it leaves nothing meaningful to run on: a TOML
syntax error. The app keeps the last settings that worked, logs the line and
column, and refuses to write to the file at all - you may be halfway through an
edit, and a blind write would leave you with a mess to untangle on top of
whatever you were already fixing.

Everything the app could not make sense of is available to the UI as a warning
list, for the banner described in the Work Mode spec.

## Notification previews

`[notifications].preview_always` lists chats whose desktop notifications show
the chat title, sender and message preview even when Telegram's own preview
setting or its passcode and screen-lock mirror would hide them. The default
covers all bots and channels:

```toml
[notifications]
preview_always = ["MAGIC_BOTS", "MAGIC_CHANNELS"]
```

Set `preview_always = []` to disable the exceptions. A present array replaces
the defaults. It can contain either magic name and entries such as
`"private:123"`, `"bot:456"`, `"group:789"` and `"channel:321"`. These are
positive bare peer IDs, matched together with their chat type, so an ID in one
type cannot match a chat of another type. `user` is accepted as an alias for
`private`. The file is reloaded live, so the next notification uses the new
list. Secret chats are not eligible for this desktop exception.
On Android, self-destructing-media captions remain hidden even for chats in
`preview_always`; their notifications use media placeholders.

This changes only the payload of notifications that already qualify for
delivery. Work Mode and ordinary chat mutes still decide whether one is sent.
Notification actions remain subject to the app's existing lock and preview
rules. The operating system may separately hide previews on its lock screen.

## Customize settings on Desktop

Open **Settings > Purple > Customize settings…**. With modal keys enabled,
use `SPC f e d` or `:customize-settings`. The Settings button also works
with modal keys off. The editor opens for the account in the active,
unlocked window. **Account** (or `A`) opens a signed-in account's own
window and prompts about staged changes before switching.

Filter by setting, TOML path, source, or scope. Select a row to see the
effective value, its default, where an edit will write, and the physically
stored values from the captured files. A value may be inherited or inactive
under the current account routing. The inspector distinguishes those cases.
Hover the destination chip to read its full path. Action buttons show the
keys used by Customize.

Open a row to edit it. Scalar forms and supported arrays and named tables
stage changes in memory. Collections offer the controls their format supports,
such as adding, duplicating, removing, and reordering items. The chat picker
searches eligible local chats for the account that owns the destination file.
Use a typed peer record when that account is signed out or the needed peer is
absent from the picker. Use **Undo** or `u` to reverse a staged edit.

When renaming or removing a named list, list set, folder set, or preset,
review its recognized references in the destination file and any other routed
file captured at opening. The preview includes stored member tables, even
when Follow mode ignores them. Removal with same-file references asks for a
replacement name. The editor repairs recognized references in the destination
file. Update references in other files separately.

Choose **Review** (`d`) to read the draft's **Effects** and **Lines**. Check
the destination path, the before and after lines, and any warnings. Effects
groups changes by TOML path and calls out renames and their updated references.
Fields or members removed during a rename appear under the new name.
**Apply changes** uses the guarded writer for that destination. Consequential changes
ask for confirmation. Peek changes use the existing countdown and Peek
confirmation. A successful local write gives feedback in Customize. If the
primary file was saved and its last-good copy could not be refreshed, the
editor reports both outcomes.

If a source changes on disk, the conflict view compares the opening file,
current file, and draft when that destination is still available. It starts
with differing settings. **Show raw files** opens the complete comparison. **Reload
and review** replays edits when their routes and reviewed dependencies agree.
If the edit overlaps a disk change or a checked reference changed, discard
the draft and edit again against the fresh source. For invalid TOML, use the
recovery view to find the offending location and see whether effective values
come from a last-good copy. Repair the file in a text editor and select
**Retry after repair**.

Passcode lock and the privacy screen hide an open draft and its form input.
Customize can restore that input in the same account window after it checks
the source again. If the opening has gone stale, the form stays hidden.

### Known limits

- Each Apply uses one guarded writer for one destination. Review changes for
  other destinations separately.
- Reference checks cover the destination and any admitted routed counterpart.
  Other accounts' files are not checked. The editor reports a missing,
  unreadable, or invalid counterpart and identifies use of a last-good copy.
- Some TOML layouts or setting operations have no safe splice. The editor
  reports those as unsupported. An incomplete trace means some effective reads
  could not be verified.
- Chat results come from local data. Signed-out sources and unresolved IDs use
  the typed record field on supported peer lists. The picker performs no
  network search.

See [Customize keys](keys.md#customize-settings) for navigation and editing
shortcuts.

## Typed Desktop editing backend

The Desktop editor backend captures an originating window and session, the
account and app-wide file routes, and their opening bytes. Preparation uses
the shared settings schema and pure splices to produce a physical diff,
effective values, and reader warnings. It can report incomplete provenance
alongside a valid review. Each Apply replays the reviewed operation through
one guarded writer and compares the resulting bytes before replacement.

Own and file-local fields, account rows, media replies, and list membership
use their existing account admission rules. Peek timing changes go through
the existing wait and confirmation gate, including resets. A failed recovery
copy refresh can follow a successful primary replacement, which the apply
result reports separately. The reload observer skips the exact transition
recorded at the writer boundary and continues reporting unrelated changes.

## Schema

`version` at the top of the file is the schema the file is written to. It is
there so a build that meets a file from a newer one can say so, rather than
quietly doing half of what the file asks:

- **Absent** is version 1, silently. Every file written before the key existed
  is a version 1 file, and there is nothing to report about that - a config
  that started warning the day it was read by a newer build would teach you to
  ignore the banner.
- **Higher than the build understands** warns, naming both numbers, and the
  file is read anyway. The keys this build knows are still where they were, and
  the ones it has never heard of were already being ignored.
- **Not a whole number, or below 1**, warns and is read as version 1.

The number moves only when a key changes *meaning*, since that is the only kind
of change an older build gets wrong rather than merely misses. Adding a key
does not move it. Bumping it every release would make it noise.

It says nothing about your messages. How recent they are, and what has and has
not been synced from the server, live in `tdata` and are none of this file's
business; this number describes the shape of `settings.toml` alone.

`[premium] enabled_p` controls the client-side Premium unlocks; see
[premium.md](premium.md) for what that covers and what it deliberately does not.

Every boolean key in this file ends in `_p`. That is a naming convention, not a
type distinction - it just means the answer is yes or no, and it makes a flag
recognisable as one without looking it up.

The Work Mode half is two ideas. A **list** says who is in it: `members` by peer
id, `kinds` by chat type (`private`, `groups`, `channels`, `bots`), or both. A
**preset** names the lists it wants in a `list_order`, each entry carrying
`show_mode` and `notify_p`. Order is priority and capture: the first entry whose
list holds a chat decides it, and nothing further down sees that chat. A chat no
entry claims is hidden and silenced.

`show_mode` is `"always"`, `"message"`, `"message_or_reaction"`, `"mention"` or
`"never"`, and the three in the middle depend on the chat's unread state, so a
chat comes and goes on its own. Leaving it out takes the default for what the
chat *is*: a channel or a bot is `"always"`, a group is `"mention"`, a private
chat is `"message"`. It replaces `show_p` and `groups_require_mention_p`, both of
which are now retired keys that warn with the replacement.

`folders` names the account's real folders, each with `enabled_p` (false makes
the preset ignore the entry outright - see below), `show_p` (its **tab** is in
the strip - the only one of the rest about the tab rather than the chats),
`notify_p` (false silences its chats), `badge_p` (false takes the folder out of
every count - no number on its tab, its chats out of the app badge), `show_mode`
(the mode its chats take, on the same terms as `notify_p`; leaving it out gives
each chat the default for what it is) and `include_in_main_view`,
which is `"none"` (the default), `"pinned"` or `"all"` - how much of the folder
joins the preset's own view whatever the lists decided. What it lets in comes in
even if the chat is archived, since under a preset the preset is what controls
visibility. A preset with no `folders` key shows no folder tabs; `"*ALL"` is
every folder you have.

`enabled_p = false` is the comment character you do not have to add and remove.
The entry keeps everything configured on it and does none of it: no tab, nothing
silenced, nothing fed into the view, nothing counted. It is not the same as
`show_p = false`, which only takes the tab off the strip while the folder goes
on silencing and feeding and counting.

It also beats `"*ALL"`. A folder switched off by hand stays off in a preset that
also asks for every folder - otherwise switching one off would quietly stop
working the day you added the spread.

`hide_archive_p` on a preset puts the archive away with everything else that
preset hides: no row for it in the chat list, and on Android no pull gesture at
the top of the list either - the state an account that has never archived
anything is in.

Leaving the key out means **yes**, which is the opposite default from
`hide_everywhere_p` and is meant to be. The archive is where you put what you
are not dealing with, so a preset that has already named what gets through has
no reason to leave a door open to the rest of it. Write `hide_archive_p = false`
to keep the archive where it was.

It is only ever asked while a preset is filtering, so Normal is untouched, and
it says nothing about what is *inside* the archive: an archived chat a list
names, or a folder pulls in, is in the view either way. On the desktop there is
no pull gesture and the Archive row already lives in the main menu rather than
at the top of the list, so nothing here consumes the key yet - it is parsed,
carried and resolved so that one file means one thing on both, and it is the
Android app that acts on it.

`hide_add_story_p` is the same shape for the **add a story** button - your own
row at the head of the stories strip. Leaving the key out means **yes**, for
the same reason: the button is a door to posting rather than a chat, and a
preset that has already named what gets through has no reason to leave one
standing on the strip. Write `hide_add_story_p = false` to keep it.

It is a key of its own rather than a consequence of `stories` and the lists,
which is how the row used to be decided. That tied a door to posting to whether
some list happened to name Saved Messages, and the two have nothing to do with
each other. So the button now answers to this key and to nothing else - not
`stories`, not a `list_order` entry, not a folder.

Like the archive flag it is only ever asked while a preset is filtering, so
Normal is untouched. A peek puts the button back, along with everything else
the preset was hiding. Both clients act on this one.

### Marking a row that is only there for the moment

`after_close_chat_style` in `[recent]` says how the chat list marks a row that
is in the view on a clock - one inside its close buffer, or one a **Show until**
is holding open. Both leave by themselves, and neither is otherwise
distinguishable from a chat the preset simply allows.

**Only a row that will actually go is marked.** The close buffer holds every
chat you open, including the ones the preset shows anyway - and those are not on
a clock, so they carry nothing. What is marked is the row the preset would hide
the moment the clock stopped: a chat gated on unread that you have just read, or
one nothing in the preset claims at all.

- `"none"` - the default. Nothing is drawn.
- `"stripe"` - a bar down the row's left edge.
- `"timer"` - a ring where the unread badge would sit, emptying as the time
  runs out.

The two reasons are told apart by colour. The close buffer takes the accent the
unread badge already uses; a **Show until** is green. They are not the same
claim - one is the app keeping a chat you just closed, over in a couple of
minutes, and the other is a decision you made and will want to recognise hours
later as the reason a chat is sitting somewhere it does not belong. On the row
you have selected both go white, like everything else on it.

```toml
[recent]
stay_visible_after_close = "2m"
after_close_chat_style   = "timer"
```

`timer` only takes the badge slot when nothing else wants it: a count or a pin
is a fact about the chat, and those win. It is also the only style that costs
anything - a row has to be redrawn once a second for a ring to move, so a
one-second tick runs while any row carries one and stops as soon as none does.

Neither style is cached. The chat list caches rendered rows by entry alone, so
a baked-in stripe or a frozen ring would outlive the thing it was reporting;
rows carrying a mark are drawn fresh instead. There are only ever a handful.

### Show until, Hide until, Notify until

Three entries in the `Work Mode` submenu, each offering 30 minutes, 2 hours, 8
hours or 24 hours. They are decisions about one chat that outrank the preset
until they run out:

- **Show until** puts the chat in the view past the preset's rules. It does not
  un-silence it - visible and quiet are different questions.
- **Hide until** takes it out of the view, and silences it while it is gone,
  because a notification from a chat you have deliberately hidden is
  incoherent.
- **Notify until** lets a preset-silenced chat interrupt you. It lifts **only**
  the preset's mute; a chat you muted yourself stays muted, which is the rule
  the whole mute path is built on.

A fourth entry, `Cancel '... until'`, appears only while one is running.

They are **scoped to the preset they were made under**. "Show this until six" is
a statement about the work you are doing now, and carrying it into every other
preset would be a larger promise than the menu offered. Switching away and back
keeps a live one; it simply does nothing while another preset is running.

They live in `state.toml`, not here - they are the app's, they expire by
themselves, and they must never touch the mtime of the file you are editing.
The deadline is a unix timestamp rather than a monotonic clock, because unlike
the `[recent]` buffer these are measured in hours and have to survive a
restart.

#### How far a Hide until reaches

A hide always takes the chat out of the preset's own view. What it does about
the folder tabs - where the chat is a member of a list the preset does not own -
is up to you:

```toml
[overrides]
hide_scope = "keep_in_folder_but_exclude_from_badge_count"
```

- `keep_in_folder_but_exclude_from_badge_count` - the default. The row stays on
  its folder tabs, but its unread stops counting towards them, so the folder
  does not sit there with a badge for a chat you have just put away. The row
  keeps its own count: what changed is what the tab adds up, not what the chat
  says about itself.
- `hide_everywhere` - out of the chat list altogether, the way
  `hide_everywhere_p` does it for a whole preset. No row on any tab, and no
  count anywhere, until it runs out.
- `keep_in_folder` - the row stays and keeps counting. This is what a hide did
  before the key existed, and it is still a coherent thing to want: out of my
  view, but still part of that folder's total.

The key is global rather than per-preset because the menu offers the same
decision whichever preset is running.

A **peek suspends all of it**, exactly as it suspends the hiding itself: while
you are peeking the row is back, and so is its contribution to every count. So
is a chat sitting in the `[recent]` close buffer, which is a chat you have open.

### Making a list from the chat menu

`New list...` at the foot of the `Work Mode` submenu appends an empty table:

```toml
[lists.reading]
title = "Reading"
members = [
]
```

and nothing else. **The list does nothing until a preset names it.** There is no
write that edits a `list_order` - those hold strings and inline tables, and
nothing in the app writes those - and guessing which preset wanted the new list
would be worse than saying so, which the toast does.

Tick chats into it from the same menu straight away; add
`{ list = "reading" }` to a preset's `list_order` by hand when you want it to
start deciding anything.

One limitation, kept on purpose: the whole `Work Mode` submenu is left out until
`settings.toml` defines at least one list, so an unconfigured fork's menus are
untouched. That means the *first* list has to be written by hand. Every one
after it can come from the menu.

### Pinned chats in the main view

`pinned` on a preset is a list of peer ids, and writing it changes who owns the
main view's order.

Without it - the default - the preset's main tab **mirrors** your account's
pinned chats, minus whatever the preset hides. Pinning there pins in the chat
list, travels to the server, and is capped at the account's five.

With it, the preset **owns** the order. A pin made inside the preset stays
inside it: it is written back to `settings.toml`, never reaches the server, and
so leaves your account's order and your other devices exactly as they were. That
is also what lifts the five-chat ceiling, since five is the server's limit on
the account order the mirror was mirroring, and a list kept in this file is
bounded by nothing.

```toml
[presets.work]
pinned = [ 1234567890, 987654321 ]
```

Dragging a pinned row inside the preset rewrites this array, the same way
dragging one in an extra view rewrites that view's `pinned`. Delete the key to
go back to mirroring.

### Stories

`stories` on a preset says what the stories strip does while it runs. Five
values, each hiding strictly more than the one before it:

- `"all"` - no filtering. The strip is exactly stock Telegram.
- `"all_unseen"` - everybody, but only while they have something you have not
  seen. A person drops off the strip once you have watched everything they
  posted.
- `"follow"` - the default. Hides whoever the preset excludes **outright** and
  keeps whoever it merely has nothing to show you from.
- `"follow_unseen"` - `follow`, and only while unseen.
- `"none"` - no strip at all.

The distinction inside `follow` is the whole idea. A person the preset excludes
outright - nobody's list claims them, or one claims them with
`show_mode = "never"` - loses their story, because the preset already refused
them. A person the preset admits and is only holding back for being quiet -
`"message"`, `"message_or_reaction"`, `"mention"` - keeps theirs, because a
story *is* new activity, which is exactly what those modes are asking to be
shown. Suppressing the one thing such a person does have would invert the
setting.

A `list_order` entry or a folder entry can override that for **its own** people,
with a narrower vocabulary:

- `"always"` - their stories show, seen or not, whatever the policy says.
- `"unseen"` - only while unseen.
- `"never"` - none of theirs.

There is no `"all"` here, and writing one warns: an entry is already a set of
people, so "everybody" would mean nothing. The three spellings are the ones
`show_mode` uses next door, which is the point - they sit in the same inline
table.

```toml
[presets.work]
stories = "follow_unseen"
list_order = [
  { list = "close_people", show_mode = "message_or_reaction", stories = "always" },
]
folders = [ { name = "Music", stories = "never" } ]
```

A folder beats a `list_order` entry, the same way a folder already beats one for
hiding, and both beat the preset's policy. A peek reveals stories along with the
chats they belong to.

None of this reaches your own "add a story" button. It used to: the row was
gated like anybody else's, so under `follow` it came and went with whether a
list happened to name Saved Messages. It has its own preset key now -
`hide_add_story_p`, above - which is the only thing that decides it.

### Saved Messages

Saved Messages is an ordinary chat to the lists. It has no exemption: a preset
that does not name it hides and silences it like anything else, because a preset
names what gets through and a chat that ignored that would be one you could not
reason about from the file.

To keep it, put it in a list. The easy way is the chat itself - right-click
Saved Messages, Work Mode, and pick the list, exactly as for any other chat. The
app writes your own user id into that list's `members`:

```toml
[lists.os]
title = "OS"
members = [
  1234567890, # Saved Messages
]
```

There is nothing special about the id; it is your account's user id, and the
trailing comment is regenerated like every other. If you would rather write it
by hand, Settings > My Profile shows it, or add it from the menu once and read
it back out of the file.

A bare `"*name"` string inside either array splices in `[list_sets.name]` or
`[folder_sets.name]`, the way Python spreads a list. That is what replaces
preset inheritance: reuse without a chain to walk when you are trying to read
what a preset actually does.

`[[presets.x.views]]` adds a tab of its own, with a `name`, an optional `pinned`
order and a `list_order` that selects membership only. The tabs are drawn after
the preset's main view and before any folder, each with its own unread badge and
its own pinned order. `pinned` is the tab's, not the account's: pinning a chat
there does not pin it in the chat list, and the app writes the array back the
same way it writes list membership. A view with no `pinned` sorts by date.

`[recent]` keeps a chat in the view for a while after you stop looking at it,
which is the one thing an unread-watching `show_mode` cannot express on its own:
reading a chat is exactly what takes it out. `stay_visible_after_close` is a
duration in the same spellings as `auto_off`, off unless written, and the clock
starts on close rather than on open. `applies_to` is `"already_in_view"` (the
default), `"any_open_chat"` or `"any_open_chat_except_in_folder"` - the last
skipping chats that are already reachable on an extra view or in a shown folder.
It is per-install rather than per-preset, and lives in memory only.

`[playback] private_chat_queue_p` keeps an automatic voice queue to the other
person. True unless you say otherwise. In a one-to-one chat, when you start
playing their voice or round message by hand, "play next" plays only their
voice and round messages and skips yours. It is read when a manual play
starts, so a change applies from the next one. Settings > Purple >
Media playback writes it. See [media_playback.md](media_playback.md).

`[playback] private_listening_p` defaults to true and suppresses music listening
reports to Telegram. It is app-wide. Settings > Purple > Media playback > Keep
music listening private writes it. Changing it discards the current reporting
interval and revokes pending retries; earlier private listening is not reported
when the switch is turned off. See [media_playback.md](media_playback.md).

`[playback] seek_step` is how far the seek back and forward controls jump:
`"5s"`, `"10s"` (the default), `"15s"` or `"30s"`. Any other value warns and
keeps 10 seconds. It drives the player bar's and the floating round's seek
buttons, the seek shortcuts and the system media controls' skip commands.
Settings > Purple > Media playback > Seek step writes it. See
[media_recording.md](media_recording.md).

`[playback] floating_round_size` controls the floating video message on
Desktop. The default `"chat"` uses the in-chat size. A value from `"120px"`
through `"480px"` sets the diameter in logical pixels. Settings > Purple >
Media playback > Floating video message size and Customize both edit this key.

`[playback] floating_round_size_mobile` controls the floating round on Android.
The default is `"chat"`. A value from `"20%"` through `"95%"` sets the diameter
as a percentage of the available short side. Both keys are app-wide and sync
with `settings.toml`. Each platform uses its own key and defaults independently.

`[recording] bin_keep` is how long the Recording bin keeps an item, counted
from when it entered the bin: `"12h"`, `"24h"`, `"48h"` (the default), `"7d"`
or `"off"` (never clear); any other duration of at least an hour is read too.
`[recording] keep_discarded_p` moves a discarded recording to the bin as a
"Discarded" item instead of deleting it; true unless you say otherwise.
`[recording] round_journal` is how often a video message's recovery copy
is cut into a fragment: `"1s"` (the default), `"2s"`, `"5s"` or `"off"`. Off
keeps a plain copy and its codec header, so a crash is repaired by scanning
rather than read back exactly. Any other value warns and keeps 1 s.
Settings > Purple > Media recording writes all three. The other
`[recording]` keys are read by purple-core but not used by Desktop yet. See
[media_recording.md](media_recording.md).

`[suggestions] hide_invisible_p` decides whether the strips of chats the app
offers you unasked leave out what the running preset hides. True unless you say
otherwise, and asked only while a preset is filtering.

It covers the people and recent rows in the search panel, the quick-share popup
a message's share button opens, the frequent contacts offered when you choose
who to send a gift to, and on Android the recent searches, the share sheet's
hints and the direct-share targets the OS itself keeps - including the
conversation shortcuts a launcher icon's long-press offers.

It never touches typed search, the forward picker, the share box or the
Ctrl+Tab switcher. Those are the places you went looking for a chat by name,
and keeping a chat out of a suggestion is a different claim from making it
unreachable: the second one is `hide_everywhere_p`, it is per preset, and it is
yours to ask for separately.

`[suggestions] recommended_channels_p` is the other key in that table, and it
is the only one there that defaults to **false**. It decides whether the
"similar channels" strip - the recommendations under the Channels tab of global
search, and the ones a channel offers when you open it - is shown at all.

It is off by default because it is the one suggestion that is not assembled out
of your own chats: the server picks it. Everything else `[suggestions]` covers
is a strip of people you already talk to, filtered; this is a strip of channels
you do not, proposed. A fork about deciding who reaches you should not be
switching that on for you.

Unlike `hide_invisible_p` it is asked under every preset, Normal included,
because it is a claim about the strip itself rather than about what a preset
lets through. Writing `recommended_channels_p = true` brings the strip back
everywhere, which is stock Telegram's behaviour.

The "My channels" list beside it is a strip like any other and follows
`hide_invisible_p`, not this key: those are your channels, and hiding one is
the same decision as hiding any other chat.

`[suggestions] pinned` is the people pinned at the head of the round row in the
search panel, in order, and `pinned_when_off_p` (true by default) keeps them
there while frequent contacts are switched off. See
[search_pins.md](search_pins.md). These two are per account, unlike the rest of
the table: `pinned` is never inherited from the app-wide file, and
`pinned_when_off_p` is unless the account sets its own.

Like `[peek]`, `[recent]` and `[overrides]` the table sits outside the presets,
because it is a decision about those strips rather than about what any one
preset lets through. The test `hide_invisible_p` applies is the preset's alone
- no close buffer and no "until", so a chat does not drift in and out of a
strip while a timer runs - and a chat the preset still keeps one click away, on
an extra view or in a folder whose tab is showing, was never hidden and stays.

The rest - `[focus_sync]` and `[peek]` - is documented by the starter file the
app writes on first run, which carries a commented example of each.

### Per-account Peek state

Each Desktop Peek is stored as an `[[account_peeks]]` entry in `state.toml`,
keyed by the stable environment and account id:

```toml
[[account_peeks]]
account = "0-123"
active = true
deadline_unix = 1800000000
ended_by = ""
```

A missing entry means no Peek for that account. A zero deadline means until
stopped. Desktop ignores the legacy shared Peek fields, whose owner cannot be
identified safely, and does not send these device-local timers through sync.

### How long a peek lasts

    [peek]
    hotkey        = "Ctrl+Shift+E"
    auto_off      = "2m"
    tap           = "5m"
    hotkey_length = "2m"
    tap_mobile    = "5m"

A peek reveals every chat and suspends every mute the preset added, including
list, folder and Hide until silencing. Your ordinary Telegram mute settings
still apply.

`auto_off` is the length a peek has when nothing more specific is said, and
`"off"` is a peek with no clock on it. `tap` is what tapping the control
starts - the checkbox and the chips in the Work Mode box, the Peek row in the
Android picker - and `hotkey_length` what the desktop key starts; each falls
back to `auto_off` when it is not written, so one key still governs both for
anybody who does not care about the difference. `"off"` is a real answer for
either. The length key is not called `hotkey` because that name is the key
sequence, and it was documented and in use before there was a second way to
start a peek. A spelling the parser cannot read warns and leaves the key
unset, so it falls back to wherever it would have fallen back had it not been
written at all - `auto_off` for these two - rather than to a number nobody
wrote. The warning says which, because the third key below does not fall back
to `auto_off` at all.

`tap_mobile` is the same decision for a phone, and it is the one key here that
does **not** fall back. A phone with no `tap_mobile` line taps for **five
minutes** - not for `tap`, not for `auto_off`. Android ignores `hotkey` and
`hotkey_length` too, since a phone has no key to bind.

That it does not fall back is the point of it. A phone has no `settings.toml`
of its own: it reads the one written at a keyboard and carried over, so any
fallback would hand every phone a length chosen for a shortcut fired
mid-sentence, and a tap on the list in your hand is a longer look than that.
Five minutes stands until the file says otherwise, and the desktop keys go on
meaning exactly what they always meant - the desktop never reads `tap_mobile`.
`"off"` is a real answer here as well, and a spelling the parser cannot read
warns, leaves the key unset and lands the phone on the five minutes rather than
on the desktop's number.

The lengths a control offers - 1, 2, 5, 10, 15, 30 and 60 minutes, then "until
I stop" one position past the last - are not configurable. They are the core's
row, so a phone's chips and a desktop's dial cannot come to offer different
minutes, and an extension by tapping or pressing again is capped at an hour
from the press: past that it is not a peek any more, it is the preset off, and
there is a plainer way to say that. A press that finds the peek already within
half a minute of that hour ends it instead of extending it, which is what
"already as long as a peek gets" has to mean - a peek started at the cap never
reads as exactly an hour again, since the deadline stands still while the clock
walks towards it. See [work_mode.md](work_mode.md), "Peek".

### What ends a peek besides its clock

    [peek]
    end_on_screen_lock_p     = true
    end_on_app_lock_p        = true
    end_on_app_lock_mobile_p = false

Three keys, three defaults, and the defaults are what a file that says nothing
gets. `end_on_screen_lock_p` is the OS session or screen lock and is the
**desktop's alone**: a phone locks all day by itself - a timeout, a pocket, a
glance away - so nothing on Android reads this key and there is deliberately no
mobile counterpart to turn that behaviour on. It still parses on a phone, like
every other key in a file one device writes and another reads; it simply has no
effect there.

`end_on_app_lock_p` is Telegram's own passcode lock on the desktop, on by
default for the same reason as the screen lock: a machine nobody is sitting at
should not be left showing what the preset hides.
`end_on_app_lock_mobile_p` is that lock on a phone, and it is the one key here
that defaults to **false** - a phone's passcode lock is usually on a short timer
of its own, so on by default would end a peek every few minutes for most people.
Somebody who locks the app by hand can turn it on.

None of this tries to tell a lock you performed from one a timer fired. That
would be a guess made at several call sites on two platforms, and wrong quietly;
a key says which way it goes out loud, and can be changed by the person it is
wrong for. The client reports that the screen or the app locked and the core
answers out of these keys, so the two apps cannot drift apart on a rule that is
written in one file. See [work_mode.md](work_mode.md), "A lock can end it".

### Why a last seen is coarse

    [last_seen]
    reasons_p      = true
    trade_p        = true
    trade_hold     = "10s"
    trade_remember = "24h"
    trade_cooldown = "5m"

`reasons_p` decides whether a status line says *why* it will not give an exact
"last seen". There are only two answers it will ever give - your own privacy
caused it, or nothing is added - and the reasoning behind that, including why
"a long time ago" is never explained, is in [work_mode.md](work_mode.md). It
governs every place a last seen is written, not only the chat header and the
profile: member lists, the pickers, the chat preview popup and the short info
box get the eyes mark where those two get the words.

What it does *not* govern is a read a Last Seen Peek came back with. That line
is shown with `reasons_p` off, because it is not the fork explaining a status - it is
the fork showing the answer to a question asked out loud, and a switch that
turns explanations off should not swallow it.

Nor does the status underneath govern it. A remembered read is shown for as
long as the memory is within `trade_remember`, **including** after their status
has gone to "a long time ago" - which is when it is worth the most, since it is
then the only moment anybody has. The one thing that takes its place is a real
exact time arriving from the server, and that takes it by being newer rather
than by being a different kind of answer.

Over "a long time ago" the line is not tappable, though. Such a status has no
reason at all - the server is not withholding a moment there, it is saying
there is no recent one - and a peek cannot reveal somebody who has gone
quiet or shut you out. So the read is shown and no peek action is shown with it.

`trade_p` defaults to true and enables Last Seen Peek: temporarily show this
person only your Last Seen, read theirs once, and put your privacy back.
Explicitly setting it to false removes the `Peek Last Seen` suffix and every
peek link, button, and menu action. A still-valid remembered exact read remains
visible, but inert. The sheet's **Skip confirmation for all future peeks on this
device** checkbox saves a separate local preference when Peek or Cancel closes
the sheet. It leaves `trade_p` unchanged, so eligible peeks remain available and
start directly after the cooldown. During a cooldown, the sheet still opens to
show the remaining wait. Settings > Purple > **Confirm before Last
Seen Peek** restores the confirmation. Confirmation is on by default, and this
preference is absent from `settings.toml` and its sync copies.

The chat menu and the profile's **More** menu show **Peek Last Seen** only when
the other person's coarse status carries `by_me`. The full last-seen line on a
person's profile is clickable under the same condition. With `trade_p` on, the
action remains available when `reasons_p` is off because that switch controls
the explanatory suffix, while `trade_p` controls Last Seen Peek itself.

`trade_hold` is how long to wait for their status after asking before restoring
your rules. Ten seconds by design: the whole exposure is that window, and a
peek that has not answered in ten seconds is not going to.

`trade_remember` is how long a read stays worth showing, and it is the *only*
thing that ages one out. Past it the record is dropped rather than shown as
older and older news - "as of 3 min ago" is useful and "as of 2 days ago" is
not.

`trade_cooldown` is the least time between two peeks with the same person.
Inside it the sheet still opens, counts the wait down and enables another peek
once it is spent, rather than refusing in a toast.

All three durations are written the way every other duration in this file is -
`"10s"`, `"5m"`, `"24h"` - and a spelling the parser cannot read warns and keeps
the default rather than guessing at a number. Like `[peek]`, `[recent]`,
`[overrides]` and `[suggestions]`, the table sits outside the presets: it is a
decision about how a status line reads, not about what any one preset lets
through.

The reads themselves are in `state.toml`, and they never leave the machine:

    [[last_seen_trades]]
    peer = 123456789
    read_at = 1757320000
    was_online = 1757319120

`peer` is the plain numeric id this file uses everywhere. `read_at` is when the
peek ran, in unix seconds, and is what both the age in the status line and the
cooldown are measured from. `was_online` is the moment that was read, or `0` for
a peek whose hold ran out with nothing arriving - still written down, because
the cooldown counts attempts rather than successes.

One record per person: a second peek with somebody replaces the first rather
than piling up, so the file is bounded by how many people you have peeked
and not by how often. Records older than `trade_remember` are dropped on the
next write.

### Screen time

    [screen_time]
    enabled_p      = false
    action_span    = "3s"
    active_gap     = "30s"
    idle_after     = "60s"
    retention_days = 90

    [[screen_time.budgets]]
    target         = "kind:channels"
    per_day        = "45m"
    mode           = "soft"
    snooze         = "5m"
    snoozes_per_day = 2

The desktop records and draws this; Android does neither yet. Switched on, the
desktop appends one line per event to `screentime.log` in this directory,
beside `settings.toml`, and everything Settings -> Purple -> Screen
time shows is derived from that file when you look at it. The log never leaves
the machine. See docs/purple/work_mode.md for the events, the active rule and
the cover.

`enabled_p` is false and stays false until you say otherwise. It is a log of
what you looked at and for how long, and nothing should start keeping one of
those because a version number moved.

The three durations are the thresholds a raw log is read back *through* rather
than recorded with: `action_span` is how long one send action counts as active
for, `active_gap` is how close two actions have to be for the whole gap between
them to count as active too, and `idle_after` is how long without any input
pauses a session. Applying them at read time is the whole reason the log stores
events instead of totals - changing one re-derives the history you already
have. `retention_days` is how much of the log to keep, with `0` keeping
everything.

`[[screen_time.budgets]]` is a day's allowance for one thing. `target` is a
single string - `"all"`, `"chat:<id>"`, `"kind:<kind>"` or `"preset:<name>"` -
because a budget counts exactly one thing, and four mutually exclusive keys
would let a file ask it to count two. The kinds are the chat kinds a list uses,
spelled the same, plus `"elsewhere"` for the time that was not in a chat at all
- the list, search, settings - so that the splits add up to foreground time
rather than to something smaller with no name.

`per_day` is the allowance, and `mode` is `"soft"` (a bulletin at the limit,
the default) or `"hard"` (the chat goes behind a cover naming the budget). A
hard cap never touches messages or notifications: it is a screen, not a mute.
`snooze` is how long one snooze lasts and `snoozes_per_day` how many are
offered; zero for either disables snoozing, so `snoozes_per_day = 0` makes a
hard cap absolute. The desktop keeps the day's snooze count in
`screentime_snoozes` in this directory, and the soft bulletins it has already
shown today in `screentime_notices` beside it, rather than in `state.toml`,
which is the core's schema and shared with Android.

The screen time box writes these. "Add a budget" under the list opens an editor
for the target, the allowance, the mode and - for a hard cap - the snooze; a
budget's own row opens the same editor on it, with Delete beside Save. A write
from the app is an edit to this file and reloads live like every other one, so
the two ways of writing a budget are the same way, and hand-editing still works
exactly as it did.

The app leaves `mode`, `snooze` and `snoozes_per_day` out when they are what
they would have meant anyway, and takes the line out again when a value goes
back to its default: a file where every budget spells out the defaults is
harder to read for no gain. An edit is addressed by the budget's position in
the array, counting the ones the parser threw away, and is refused unless the
budget still at that position says the target the box was opened on. So a box
left open while the file changed underneath cannot rewrite a budget nobody
looked at, and a broken budget in the middle of the file cannot shift the ones
after it. A budget the parser threw away is not on the list and so cannot be
edited from the app - fix its target in the file and it comes back.

A budget missing `target` or `per_day` is skipped with a warning naming its
position, and so is one whose target does not parse. The rest of the file is
read normally.

### Sending the file on every save

    [sync]
    send_after_save_p = false

`[sync] send_after_save_p` says whether a write the app itself makes to
`settings.toml` also posts the file to Saved Messages, where your other machines
find it. Off unless you ask for it, and it is meant to stay that way: sending is
a message in a real chat, so it should be something you turned on in words
rather than something an upgrade started doing on your behalf.

Only the app's own writes. Editing the file in a text editor does not post it -
that write arrives through the file watcher, and the fork does not treat a file
it did not write as a thing it was asked to send. A restore or Undo in Sync
across devices is not posted either: it stays on this machine until you publish
it there.

A run of writes is one document. The send waits five seconds after the last one,
so six checkbox taps in a row post what you settled on rather than six copies of
what you passed through.

Only into the first account. On desktop the post goes to the Saved Messages of
the first account in the account switcher's list, in the order the switcher
shows (drag to reorder), and only if a window showing that account is in front
when the five-second wait ends. The window in front is the app's last active
window, which stays the one in front while the app is in the background. It is
judged when the wait ends, not when the save was made, so the window the save
came from does not decide anything. With A first in the switcher and B a
second account:

- a save made in B's window posts to A's Saved Messages if A's window is in
  front when the wait ends;
- a save made in A's window is not posted if B's window is in front by then.

When the window in front at that moment shows another account, that save is
not posted, and the log says `settings.toml not sent after this save: the
account in front is not the first account`; the next save tries again. With a
test account's window in front, a save therefore never lands in the test
account's Saved Messages. **Send settings to
Saved Messages** is unaffected: it posts to the account whose Settings you
pressed it in, after asking.

Two keys in `state.toml` keep two machines from handing the same file back and
forth: `last_sent_fingerprint` and `last_imported_fingerprint`, each the length
and SHA-256 of a `settings.toml` written as `"<length>:<hex>"`. Nothing is sent
whose bytes match either one, and **an import never sends at all** - the bytes
came from the other machine, and returning them is exactly the loop this is here
to stop. Both are empty in an older `state.toml`, which is the same thing they
say on a fresh install, so the first send after an upgrade happens normally.

The whole of that rule is one pure function in the core, `ShouldAutoSend()`,
because the app around it - a network, a Saved Messages history, a file watcher
- is precisely the place a rule like this is hardest to prove anything about.
See [sync.md](sync.md).

### The schedule

Among the enabled rules covering a moment the **narrowest window wins**, not the
first one written. `08:00-17:00` for work with `12:00-14:00` for lunch cut out
of it gives lunch at one o'clock in either order, and two o'clock puts work
back. A window crossing midnight is measured the long way round, and two windows
of the same length keep the order they were merged in - ruleset specificity
first, then file position. Why it is nesting rather than position is in
[work_mode.md](work_mode.md).

`[schedule] outside` names the preset in force whenever no rule covers the
moment. It defaults to `"normal"`, which is what the schedule did before the key
existed, and it is a key at all because not every day has stock Telegram at its
edges - someone whose default is Home wants five o'clock to put Home back, not
Normal. A name no preset backs warns and falls back to `normal`, the same rule a
rule's own `preset` follows.

`schedule_paused_until` in `state.toml` is when a pause runs out, in unix
seconds, and `0` - which is what every older `state.toml` says, since the key
did not exist - means the pause lasts until it is lifted by hand. Unix seconds
rather than a countdown, for the same reason as the peek deadline: a pause is
measured in hours or days, so it has to mean the same thing after the app has
been closed and reopened.

### One file, many devices

`[[schedule.rulesets]]` blocks let one `settings.toml` describe several
machines. A ruleset names the devices it is for and whether it is off, on, or on
regardless; the enabled rulesets that apply to a device are merged into the one
schedule that device runs:

    [schedule]
    enabled_p = true
    outside   = "normal"

    [[schedule.rulesets]]
    name    = "phone"
    device  = "mobile"
    mode    = "enabled"
    outside = "home"

    [[schedule.rulesets.rules]]
    days   = ["mon", "tue", "wed", "thu", "fri"]
    from   = "09:00"
    to     = "17:00"
    preset = "work"

`name` is required, unique ignoring case, and the address every later edit goes
through. A ruleset with no name, or with one already taken, is skipped with a
warning.

`device` is `"any"` (the default), a class - `"desktop"` or `"mobile"` - a
platform - `"android"`, `"ios"`, `"macos"`, `"windows"`, `"linux"` - or a device
id outright. Anything else is read as a device id: the list of platforms is
closed, and the list of devices belongs to whoever is carrying them.

`mode` is `"enabled"` (the default), `"disabled"` or `"always"`. A disabled
ruleset is written down and switched off - a ruleset you are not using this
month is not a mistake in the file, so it is parsed and never warned about, just
never chosen. An `always` one is merged in on every device it applies to,
whatever else won, for the rules that are true everywhere.

`outside` on a ruleset overrides `[schedule] outside` for the devices that
ruleset runs on. Leaving it out is not the same as writing `"normal"`: it leaves
the question to `[schedule]`.

The flat `[[schedule.rules]]` array is not going anywhere. It is read as an
implicit ruleset called `rules` - device `any`, mode `enabled`, no `outside` of
its own - placed first, so a file written before rulesets existed resolves
through exactly the same path and means exactly what it always meant.

Which rulesets a device ends up running, and why the rule is specificity rather
than layering, is in [work_mode.md](work_mode.md).

`[devices]` gives ids names:

    [devices]
    "macos-3f9a2c1d" = "the laptop"
    "android-7b1e04c2" = "the phone"

Nothing depends on it - an id nobody named shows as itself - and it is in
`settings.toml` rather than on each machine so that the names travel with the
file that uses them.

### Addressing a rule, and a ruleset

A schedule rule has no name, and none is coming: it is addressed by its **raw
position**, the rule blocks counted from the top of the array it is in. A name
would be a second thing to keep in step with the file, and a screen editing a
rule already has to say which rule it read. That address is what an editor sends
back, together with the window and preset it read off the rule, so an edit lands
on the rule you were looking at or is refused - never on whatever is third now.

A rule the parser threw away keeps its position in that count. A broken rule in
the middle of the file does not shift the ones below it, and repairing it does
not shift them back, which is the only reason editing a file with one in it is
safe at all. The warnings name rules the same way but counting from one -
`schedule rule 3: ...` - since that is a line for a person to read rather than
an index for the app.

A **ruleset**, by contrast, is addressed by its name and never by its position,
and this is the one place the two differ deliberately. A ruleset's position
moves whenever one above it is added or taken away, so an index a screen read a
minute ago would edit the wrong ruleset; a rule's position within a ruleset
moves only when that ruleset's own rules do, which is the edit the screen is
making. An edit says which ruleset by name and which rule by position inside it,
and an empty name means the flat array.

`[peek] hotkey`, and `hotkey` on a preset, are read as **Qt portable text**:
modifiers spelled `Ctrl`, `Shift`, `Alt` and `Meta`, joined to the key and to
each other with `+`, and a key that is a letter, a digit or a name like `F5`,
`Space` or `Home` - `"Ctrl+Shift+W"`, `"Alt+1"`, `"Meta+Shift+F5"`. **On macOS
`Ctrl` means Command and `Meta` means the physical Control key**, which is Qt's
convention and the one tdesktop's own shortcuts file uses; the Work Mode box
prints each key back in the platform's own spelling.

A preset's `hotkey` turns it on, and turns it off again if it is already
running, so one key covers both directions. Two presets sharing a key is
refused with a warning, and so is a preset taking the peek key: two actions
holding the same sequence make it ambiguous and Qt then fires *neither*, so a
silent duplicate would break both rather than pick a winner. The comparison is a
crude case-and-space normalisation rather than a real `QKeySequence` one,
because this parser is compiled standalone against Qt Core and `QKeySequence` is
QtGui - it catches the same key written twice, not every spelling of it.

None of these are part of tdesktop's own shortcut table - see
[work_mode.md](work_mode.md).

## Implementation

    Telegram/ThirdParty/purple_core/purple/   the submodule, shared verbatim
        purple_settings.{h,cpp}   data model and parser
        purple_splice.{h,cpp}     the surgical writes
        purple_state.{h,cpp}      state.toml
        purple_screentime.{h,cpp} the screen-time log, nothing records it yet
    Telegram/SourceFiles/purple/
        purple_config.{h,cpp}     file IO, watcher, API
        purple_last_seen.{h,cpp}  the reasons and Last Seen Peek
        purple_readme.{h,cpp}     the generated readme

The Work Mode spec puts the parser and the splice engine inside `purple_config`.
They are split out here for one reason: both are free of every tdesktop
dependency, needing nothing but Qt Core, which lets `purple/test_config.sh`
compile them into a standalone harness and run a few hundred fixture edits in a
second - and is what let them move into a repository of their own, shared with
the Android app. Changes to them are made in purple-core and the submodule
pointer bumped here. Proving that a splice leaves a hand-written file alone
takes many more iterations than a full app build would ever make practical, and
tdesktop has no
unit-test framework in the app target - `cmake/tests.cmake` builds visual GUI
test apps behind `DESKTOP_APP_TEST_APPS`.

Run the tests with:

    purple/test_config.sh

They cover the config half of the spec's acceptance tests, including 100
add/remove cycles that must leave the file byte-identical, canonicalization of a
squashed array, CRLF files, and a display name containing a newline - which
would otherwise write a second line into the members array.

Every splice re-parses what it produced and compares the resulting members
against what was intended before handing it back. A bug there refuses the edit
rather than leaving you a file to repair by hand.

toml++ is vendored as a single header at
`Telegram/ThirdParty/purple_core/tomlplusplus/toml.hpp` (v3.4.0, MIT) rather
than taken from Homebrew, so the packaged build has one less keg that can shadow
or conflict with another - `docs/mac/build.md` covers what that cost us with Qt
and with FFmpeg.
It is compiled with `TOML_EXCEPTIONS 0`, so a malformed file returns an error to
check instead of throwing through a Qt event handler. It is on the include path
of only the four files that need it (`purple_config_diff.cpp`,
`purple_settings.cpp`, `purple_splice.cpp` and `purple_state.cpp`, listed in
`Telegram/cmake/purple.cmake`); putting a 486KB header-only parser in front of
every translation unit would change their compile commands for no reason.

## Global Peek activation controls

`[peek] exit_hidden_chats_p` defaults to true and closes an open conversation
only if it becomes hidden when Peek ends. `start_delay_seconds` is an optional
non-negative integer: absence means ten seconds on desktop and mobile; explicit zero wins on
both devices. Both keys are global. The app edits preserve unrelated TOML.
The delay setting itself changes only after a countdown of max(old,new), with
Abort retaining the previous value and no implicit Peek start.
`ready_timeout_seconds` is how long the ready step after that delay waits for a
confirmation: whole seconds, default 600 when absent, global and shared by every
device. Values 0 to 9 are raised to the minimum of 10 with a warning; anything
else invalid warns and keeps the default. The starter file documents it without
writing it. Lowering it in the app is instant; raising it waits. See
[Peek controls](peek_controls.md) for lifecycle and qualification details.

Desktop account ownership and the current routing boundary are described in
[Account routing](account_routing.md).

## Reviewed account-row and manual-export boundaries

Manual root export is an explicit owner-unknown single-file role. A confirmed
owner with an unavailable account path refuses export instead of substituting
another account's bytes. Confirmation rechecks role, originating session, routing
generation and the exact file snapshot; completion rechecks before bookkeeping.
Valid account-file manual Send and Share support schema 1 and 2. Reviewed legacy
imports accept both document names; modern schema-2 sync apply remains held.

Last Seen reasons and Last Seen Peek read the Settings window's account's effective
values and write only that account's own file. Send after every save is file-local:
turning it on in the global file does not opt another account in. These three rows
use purpose-specific destinations; legacy global writes and unrelated editors do
not gain permission from them. Missing, invalid or stale routing disables the row.
Queued actions retain the originating session, window, account and file snapshot.

With two or more loaded accounts, row captions distinguish the global default,
inherited values and explicit own values. A pinned non-global Last Seen row offers
Use the global account's value, removing exactly that own key through the shared
Reset operation. Reset is absent on global and file-local rows. Names update with
the signed-in accounts; a signed-out global account is identified honestly.
App-wide Premium, Work Mode and Screen time remain app-wide and describe the
global file on other account screens. Device confirmation preferences stay local.

Stock folder lookup uses the ChatFilters originating session when selecting the
Purple branch. The native nonpremium All-first mapping is unchanged. Synthetic
policy cases exercise the real shared stock decision; actual shortcut/index behavior
and GUI rows remain native-unmeasured until a separately admitted application run.

## Settings per account

Settings > Purple shows the current account's settings path and an
Open action. A window for another account also offers Open app-wide settings,
using the selected app-wide account rather than the original root-file owner.
This works without changing the global account or annotating the root file.

An absent non-root file is created only by explicit Open. The new file is:

```toml
# Purple Telegram settings for one account.
# This file holds only what differs for this account. Anything it leaves out
# comes from the account that supplies app-wide settings on each device.
# Work Mode, Local Premium and the other app-wide settings written here take
# effect only on devices where this account supplies the app-wide settings.
# See config.md, "Settings per account".
version = 2
```

Opening preserves existing file bytes and versions. Unreadable files, links,
non-files, changed account ownership or a concurrent creator refuse replacement.
Creating this file does not send settings. Missing files still cannot publish via
sync setup. An explicit first edit of one of the three supported own-file rows can
also create this file, with only the requested override after the header. Creation
is not a save and does not publish or send. Reset and ordinary reads never create
an absent file. Existing files keep their version, unrelated text and comments.
Chat-list ticks write only member arrays: Own and Stock edit this account’s file,
and Follow edits the app-wide file. The first edit of inherited members copies
only those members and their comments. An empty list keeps an explicit empty
array. Work Mode, preset, schedule, screen-time and Local Premium edits use the
selected app-wide account’s file, including while it is signed out. A once-per-
launch notice explains that these offline edits cannot sync, with Change to
choose another source. General per-account editors and the list-mode chooser
remain separate work. See [account routing](account_routing.md#routed-app-wide-writers-and-list-ticks)
for guarded creation, stale-dialog refusal and recovery-file behavior.


### Choose the account that supplies app-wide settings

In Settings > Purple, **App-wide settings from … · Change** selects
which account supplies Work Mode lists and presets, schedule settings and Local
Premium. The row appears with multiple signed-in accounts or a signed-out current
source. Test-server accounts are labeled separately. The original root-file owner
remains unchanged, including when another account supplies app-wide settings.

Preview shows the selected file's actual app-wide settings and identifies a valid
last-good fallback or the absence of app-wide settings. A missing account file is
not created by this action. A broken file without a valid same-account fallback
cannot be chosen silently. Confirm explicitly to save the device-local choice.
If the running preset does not exist or cannot resolve in the new settings, the
confirmation warns that Work Mode will enter Normal before the new settings take
effect. Editing local choices by hand keeps the existing reload/cache behavior.

Only the supported local global-account choice changes. Settings files, stores,
History and fingerprints are not moved or created, and nothing is sent. If an
account signs out or a captured file/context changes, preview again. State and
local choice persistence are not one crash-atomic transaction. The chooser baseline passed 69 affected production compiles and 1,580 genuine
Qt/file checks. A subsequent ordering repair has separate affected qualification
and focused review. Native picker/confirmation, Windows and a matching full
application remain separate; deferred account editor and version-two transport
are not enabled. A saved choice with incomplete activation is reported explicitly.

## Local account list choices

`local.toml` is device-only and never synced. Settings > Purple writes the
window's account mode through the shared lossless splice, retaining unrelated
local settings:

```toml
[account_work_mode]
"0-123" = "own"
"0-456" = "follow"
"1-789" = "stock"
```

The key is the environment and stable account id. An absent entry means Own.
Follow uses the selected app-wide account's list members here and leaves the
account's own file intact. Stock bypasses Work Mode here while allowing list
edits for other devices. Follow is ignored for the app-wide account itself.
Malformed entries warn and fall back to Own. See
[the list controls](account_routing.md#local-list-mode-and-reversible-forks)
for fork deletion, destination checks and file warnings.

## Reviewed legacy account transfers

Send, Share and imports now support schema 1 and 2 for the originating account's
own file. Imports use a shared impact review with Cancel focused and recheck the
captured account, source choice, bytes and identities before writing. Schema-2
exports use `account-settings.toml`; old clients refuse that format. Modern
schema-2 sync, History restore and Undo use captured account-aware impact reviews. See
[the transfer boundary](account_routing.md#reviewed-legacy-account-transfers)
for fallback, backup, launch-offer and queue rules. External editor save notices
use the same impact model after the edit lands.

## Modern automatic settings sync

The per-account automatic switch is local, default off, and stored in that
account's private `sync/auto.json`, not in the synced TOML. It is independent of
`[sync] send_after_save_p`. Only real settled saves supply publish provenance;
file creation, import, History restore and automatic replacement do not.
Checks use lifecycle events with a fifteen-minute gate and no polling timer.
See [automatic sync](sync.md#automatic-settings-sync-on-desktop) for safe apply,
immutable stages, retry/notice persistence and the current Saved Messages limit.

## Desktop Settings entry

Purple has its own section directly under Settings. It uses Telegram's stock
section navigation and settings controls. **Customize settings…** comes first,
followed by **Archive & storage**, **Work Mode & activity**, **Media**,
**Privacy & controls**, **Accounts, files & sync**, and **Diagnostics & logs**.

**Modal keyboard shortcuts** and **Option+X opens commands with modal keys
off** are device-local Desktop preferences. Both take effect immediately
across windows. The Option+X preference is also available in Customize and
uses the same setting as the native page. Customize's **Apply** writes the
reviewed TOML draft.
After dismissing the privacy screen, Customize restores focus to the previous
control when its settings source and account are still valid.
The archive row shows this account's measured size. A trailing `+` marks a
scan still in progress. The archive page includes the full storage summary,
cleanup reviews, and Telegram's separate media cache.

Search at the top of the Purple page covers Purple and its subpages. Global
Settings search covers them as well. Selecting a search result opens its page
and highlights its control. Destructive actions require a separate activation
and confirmation.

## Diagnostics

Under **Purple → Diagnostics & logs**, use **Export diagnostic log…** or
**Clear diagnostic log…**. In M-x, use
`:log-export` and `:log-clear`.

- Purple keeps timestamps, subsystem labels, reason codes, and diagnostic
  values in two rotating segments of up to 1 MiB each under its working
  directory. The files use owner-only permissions on POSIX.
- Export writes both segments, the Purple, Telegram Desktop, and Qt versions,
  and up to 32 recent notices from the opening account and the app. It masks
  recognized credentials and contact details, abbreviates home paths, and
  assigns short pseudonyms to numeric peer and message IDs.
- Clear asks for confirmation and truncates the two diagnostic segments.
