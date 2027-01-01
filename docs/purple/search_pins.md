# People pinned in search

Opening search shows a round row of frequent contacts. Purple lets you pin
people at its head.

- Right-click somebody in that row, or in the recent chats below it, and choose
  **Pin in Search** or **Unpin from Search**. A new pin goes after the others.
- **Settings > Privacy and Security > Frequent contacts > Pinned people** opens
  a picker with all your private chats, for somebody who is in neither list.
- **Keep pins when suggestions are off**, next to it, is on by default. With
  frequent contacts switched off the row then holds your pins alone, under the
  title **Pinned people**. Turn it off and the row goes away with them.

A running Work Mode preset hides pinned people on the same terms as everybody
else in the row (`[suggestions] hide_invisible_p`). The quick-share popup and
the gift picker keep Telegram's own order.

## Where it is kept

In the account's own `settings.toml`, so settings sync carries it to your other
devices:

```toml
[suggestions]
pinned = [
    1234567890,  # Name
]
pinned_when_off_p = true
```

To reorder the pins, move the lines. Each account has its own pins. Somebody
this device has not loaded yet is skipped in the row and kept in the file.
Groups and channels cannot be pinned here. Android reads the file but does not
show the pins yet.

The code is `purple/purple_search_pins.{h,cpp}`; the order rules are in
`purple_search_pins_rules.h`, tested by the `cases-search-pins` gate.
