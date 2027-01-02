# tdesktop-cli

A small local command for Purple hotkeys and scripts. Requires a local Go 1.26 or
later toolchain and uses only the standard library.

```sh
go test ./...
go build -o tdesktop-cli .
./tdesktop-cli hello --json
./tdesktop-cli windows
./tdesktop-cli activate 0
./tdesktop-cli cycle
./tdesktop-cli media toggle
./tdesktop-cli media play --music
./tdesktop-cli media pause --voice
./tdesktop-cli media now --json
./tdesktop-cli media music-link --json
./tdesktop-cli media play-music-link TOKEN
./tdesktop-cli voice now
./tdesktop-cli lock
./tdesktop-cli emoji render 5339220291157500400 --px 256 --json
```

Enable Local automation in Purple Settings first. `--socket PATH` overrides
`PURPLE_CONTROL_SOCKET` and the platform default. `--json` returns the v1 envelope.
Emoji artwork IDs are canonical nonzero uint64 decimals; `--px` accepts 1 through
512 and defaults to 512. Render calls wait up to ten seconds and report the
published path, actual pixel bound and source kind. Enable Local emoji export
and the emoji capability group as well as Local automation.
Playback commands use the active media type unless `--voice` or `--music` selects
one. `media now` reports the active item; `voice now` requests voice explicitly.
A not-downloaded file has no path. Work Mode hidden items return only their
filename and available path. Lock refusal is configurable in Purple Settings: playback and music information
default to allowed while locked, voice information defaults to refused. Work Mode
withholding still applies. `lock` requires a configured local passcode.
No command enables automation or changes settings.

Music links use `purpleaudio:TOKEN` with a 32-character lowercase hexadecimal
token. They resolve within the Purple profile that made them. Getting a link
requires media information and following it requires playback. Both require
unlocking Purple.

See [the control socket guide](../../../docs/purple/control_socket.md) for paths,
capabilities, exit codes, limits and host tests. CMake does not build or install
this command.

`tdesktop-cli watch [media|lock|all] [--json]` watches protocol1.1 snapshots
without polling. It defaults to both topics, prints one line per event, and
runs until interrupted. Refused media lock events contain no metadata and keep watching;
master/group revocation or another terminal topic error exits with the existing
error code and closes both topics. An idle watch has no read timeout after its
subscription acknowledgement. See the control-socket documentation for bounds.


## Send through Purple

Enable **Send messages** in **Settings → Purple → Local automation**. It starts
off. Sending to Saved Messages is allowed while locked by default. To send
to specific other chats while locked, add them under **Sending exceptions
while locked**. Work Mode still applies.

```sh
tdesktop-cli send --print-ids me 'A **formatted** message'
tdesktop-cli send --silent -f report.pdf -f notes.txt saved 'Files'
tdesktop-cli send --parse-mode rich --account 0 me - < notes.md
```

Use `me` or `saved` for Saved Messages, or an exact `@username` or numeric peer
ID. For a negative ID, put `--` before the receiver. The active account is the
default. `hello --json` shows account indexes when sending is enabled. A
message of `-` takes UTF-8 on stdin. The message can be omitted for a file-only
send.

The default parse mode is `md`. `html` accepts HTML formatting, `none` sends
plain text and `rich` sends Markdown for Telegram to render as a rich message
on Premium accounts. For every mode, longer text splits into a reply chain.
`--max-parts` defaults to 3, after which the original text goes as a file.
Pass `--max-parts 0` to remove that cap. Rich text and text too long for a
caption go before the attachments.

Repeat `-f` or `--file` for multiple files. Use `--force-document` to send as
documents and `--no-album` to send separately. Use `--timeout` for the
confirmation wait (default `10m`), `--print-ids` for one confirmed message ID
per line, or `--json` for the full response.

[Socket protocol and lock settings](../../../docs/purple/control_socket.md)

## Read and change posts

Any public channel can be read once **Local automation** is on:

```sh
tdesktop-cli posts list @durov
tdesktop-cli posts photos --output ~/Downloads @durov 585
```

For your own chats:

Turn on **Read and change posts** in **Settings → Purple → Local automation**
and add chats under **Chats agents can use**.

```sh
tdesktop-cli posts chats
tdesktop-cli posts list --all -- -1001234567890 > todo.jsonl
tdesktop-cli posts list --search milk --limit 20 @todo
tdesktop-cli posts edit @todo 42 'Buy milk **today**'
tdesktop-cli posts delete @todo 42 43
```

Posts print as one JSON object per line. Edits and deletions first save a copy
of each post. See [the posts guide](../../../docs/purple/agent_posts.md).
