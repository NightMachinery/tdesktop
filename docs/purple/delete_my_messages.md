# Delete my messages

Open a basic group, supergroup, or forum and choose **Delete my messages…** in
the chat header menu. The menu checks whether the group has messages from your
account. Modal keys also offer `, D`, `SPC b D`, and `M-x Delete my messages`.
Open it in a forum topic to limit the search to that topic, or from the
forum's All view to search the whole group.

- Choose **When**, **Content**, **Origin**, and **Replies**. A message has
  to match each selected facet. Two choices in one facet are alternatives.
  Caption choices narrow media. An explicit Text only choice can be combined
  with media and captions. Pinned messages are protected by default.
  The rule sheet and deletion confirmation list the active filters and pin
  protection. With every filter clear and pin protection off, they show
  **All my messages**.
- Move with `j` and `k` or the arrow keys, then press Enter to choose a row.
  Each displayed letter opens or changes its row directly. Custom dates are
  inclusive local dates in YYYY-MM-DD format. The last rules stay on this device.
- Press `v` for **Preview matches**. It lists up to 100 newest matches and
  counts the full result in the background. Open a row to jump to its message.
  **Back to preview** or reopening the command restores the preview. Changing
  a rule starts a new count. An album can show matching items while preserving
  siblings that fail a facet.
- Press capital `D` for **Review deletion**. The confirmation shows the exact
  search count and method. An admin running an unfiltered whole-group deletion
  can also remove their own reactions.
- Confirm with capital `D` or focus the red Delete button with Tab and press
  Enter. Escape or `q` goes back. Deletion for everyone is irreversible.
- The activity dock shows progress below any player and docked recording.
  Its group link reopens the conversation. Work Mode conceals the group name and
  avatar when the preset hides that group. Cancel from the strip, with `c`
  while the strip is focused, or with `M-x Cancel deletion`.
- Cancellation takes effect after the current request. Each account can have
  one active and one queued deletion. The result stays in the dock briefly.

Supergroup admins use Telegram's participant-history method for All time
with every facet set to Any and pin protection switched off at group scope.
Other searches delete only matching messages in batches of up to 100.
Preview, deletion and final count share the sender, date, topic and facet
checks. If Telegram rejects a single media kind in the search request, Purple
checks that kind locally. Batches keep posts newer than the preview's newest
match. Telegram search may omit recent posts in All time after a deletion. Try Last 24 hours
if a recent post is missing. The final recount checks what Telegram returns
at completion. Run a new preview for later matches. Flood waits pause the
job, and item-specific errors are isolated while other batches continue.
