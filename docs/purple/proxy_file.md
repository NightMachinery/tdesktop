# Proxy file

`proxy.toml` in the configuration directory (`~/.purple-telegram/`, or
`$XDG_CONFIG_HOME/purple-telegram/`) sets Telegram's proxies without a click,
before the first login. It is separate from `settings.toml` because proxies
belong to one machine: settings sync and export never read it.

```toml
auto_switch_p = true
auto_switch_after_s = 10

[[proxies]]
type = "socks5"
host = "127.0.0.1"
port = 1080
```

- `enabled_p` (true): use the first proxy of the file. With false the proxies
  are only added to the list.
- `auto_switch_p`, `auto_switch_after_s` (5, 10, 15, 30 or 60): Telegram's own
  **Auto-switch proxies**. Left out, they stay as they are in the app.
- `[[proxies]]`: `type` (`socks5`, `http`, `mtproto`), `host`, `port`, then
  `user` and `password`, or `secret` for `mtproto`. One `socks5` proxy may
  have `low_data = "ask"`: the app then only
  [offers it as a last resort](low_data.md#a-dns-tunnel-as-the-last-resort), it
  is not added to the app's list, and the rest of this page does not apply to
  it.

The file may hold a password, so keep it readable by its owner only.

## When it is applied

Once per launch, after the app settings are read and before any connection
starts. A file equal to `proxy.toml.applied`, the copy written after the last
time, is skipped. For a changed file:

- Proxies missing from the app's list are added. None is removed.
- The connection changes only when it is not the person's own choice: a new
  install, or a proxy the previous file set. Another proxy picked in Settings,
  or the proxy switched off there, stays. Automatic switching follows the same
  rule.
- A proxy still in the file stays in use, so switching to the second one is
  not undone.
- A proxy with a mistake is skipped and the others are used. Broken TOML
  applies nothing. `log.txt` names the line, never a host or password.

Automatic switching also works on the login screen; upstream starts it after
the first login. It moves when the current proxy stops connecting, and does not
return to an earlier one by itself.

Android does not read this file.

The code is `purple/purple_proxy_file.{h,cpp}`; reading and the rules above are
in `purple_proxy_file_rules.{h,cpp}`, tested by the `cases-proxy-file` gate.
