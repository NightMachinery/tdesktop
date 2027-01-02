# Low data mode

Text only, for a connection of a few KB/s with long gaps, such as a tunnel
during an internet shutdown.

Turn it on in **Settings > Purple Telegram > Low data mode**, or without
anyone at the screen in `low_data.toml` in the configuration directory
(`~/.purple-telegram/`, or `$XDG_CONFIG_HOME/purple-telegram/`):

```toml
enabled_p = true
```

The app applies the file within a second of saving, also before the first
login. The switch writes the same file. No file means off; a file with a
mistake changes nothing and `log.txt` names the line. It belongs to one device:
settings sync and export never read it. While the mode is on, the main menu
shows it above **Night mode**, so it can be turned off there.

## What changes

- **Pictures and files:** nothing loads by itself. Photos, files, voice
  messages and videos load when clicked. Avatars (also the animated ones),
  thumbnails, stickers and custom emoji come only from what this device
  already has. Custom emoji in a text, and reactions, show as the usual emoji
  they stand for.
- **Requests that wait:** sticker sets, reactions, effects, stories, gifts,
  link previews while writing, view counters, translations of the interface,
  offers and similar. They are sent when the mode is turned off. The list is in
  `purple_low_data_requests.h`; the ones already queued when the mode starts
  wait as well. So the sticker panel and the stories of a
  profile stay empty meanwhile, and a data export that asks for frequent
  contacts does not finish.
- **Chat list:** 20 chats at a time, more when scrolling down. The archive
  loads when opened. Contacts are not loaded.
- **Chats:** 15 messages when a chat opens, then 20 at a time.
- **Muted and archived groups and channels** do not fetch what they missed
  until opened, so their unread count and last message can be old. New messages
  that Telegram pushes still arrive. Muted private chats stay up to date,
  because Telegram sends those in one stream with the others.
- **Connection:** one attempt at a time over TCP, 15 to 60 seconds to connect
  (1 to 8 usually), 30 to 180 seconds for an answer (4 to 64), a ping every
  50 to 70 seconds (the server closes a link that is silent for 90).
  One part of a file at a time. Automatic proxy switching waits at least 90
  seconds before it gives up on a proxy.
- The privacy screen does not ask for the weather.

Texts already on the screen keep their custom emoji until the chat is drawn
anew, for example after a restart.

## A DNS tunnel as the last resort

A narrow tunnel (over DNS, for example) can carry texts when nothing else
connects. Give it a SOCKS5 port on this computer and mark it with `low_data` in
[`proxy.toml`](proxy_file.md):

```toml
[[proxies]]
type = "socks5"
host = "127.0.0.1"
port = 1085
user = "purple"
password = "..."
low_data = "ask"
```

It never enters Telegram's proxy list, so automatic switching cannot pick it.
Saving the file is enough, without a restart.

- **The offer:** after a minute without a connection, the connection strip at
  the bottom left shows **Use DNS tunnel for 30 min**. Nothing touches the
  tunnel before that click, not even to test it, and the app does not remember
  the click after a restart.
- **While in use** the strip shows the minutes left and **Stop**. Low data mode
  is on, whatever its switch says, and afterwards the switch decides again.
- **The end:** after 30 minutes by the clock, with a new offer if there is still
  no connection, or earlier, when the usual connection answers. The app tries
  the chosen proxy every minute, then the others if automatic switching is on.
  Each time such an answer ends the tunnel, the next tries are half as frequent
  (every 16 minutes at most), until a connection holds for 10 minutes.

One connection at a time goes through it, to port 443 of an IPv4 address of
Telegram. It carries the main connection of the active account: texts, chats
and logging in. Photos and files, also when clicked, wait for a usual
connection.

What the other side should do:

- **Ask for a password.** Every program on the computer can see the port.
- **Limit the speed**, if the tunnel needs it. The app does not.
- **Answer `CONNECT` at once** and connect afterwards. Qt gives up on an
  unanswered one after 30 seconds, while the app waits 60 for the first bytes.

## Code

`purple_low_data.{h,cpp}` reads and writes the file and holds the switch,
`purple_low_data_file.{h,cpp}` parses it (gate `cases-low-data`), and
`purple_low_data_flag.h` is the flag any thread may ask. Requests wait in
`Instance::Private::sendRequest` of `mtp_instance.cpp`. Upstream files use
`Purple::LowDataOr(low, usual)` at each limit.

`purple_tunnel.{h,cpp}` decides when the tunnel is offered and in use and by
which session, and `purple_tunnel_flag.h` tells the network threads. The offer
is in `window/window_connecting_widget.cpp`.

To measure: run the app behind a SOCKS5 proxy that counts and limits bytes.
