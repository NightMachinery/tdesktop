# Delete my messages

Open a basic group, supergroup, or forum and choose **Delete my messages…** in
the chat header menu. The menu checks whether the group has messages from your
account. Modal keys also offer `, D`, `SPC b D`, and `M-x Delete my messages`.
In a forum the range applies across the entire group.

- The range starts at **All time**. Move with the arrow keys or `j` and `k`
  and pick with Enter. Use the displayed letter to pick a range directly.
  Custom uses two local dates in YYYY-MM-DD format, inclusive at both ends.
- The preview shows your message count, the group, and the deletion method.
  Group admins with deletion rights can also remove their own reactions.
  Telegram's All time search can miss recent posts after a deletion. Check
  Last 24 hours if a recent post is missing. The final recount checks what
  Telegram returns at completion. Run a new preview for later matches.
- Confirm with capital `D` or focus the red Delete button with Tab and press
  Enter. Escape or `q` goes back. Deletion for everyone is irreversible.
- The activity dock shows progress below any player and docked recording.
  Its group link reopens the conversation. Work Mode conceals the group name and
  avatar when the preset hides that group. Cancel from the strip, with `c`
  while the strip is focused, or with `M-x Cancel deletion`.
- Cancellation takes effect after the current request. Each account can have
  one active and one queued deletion. The result stays in the dock briefly.

Supergroup admins deleting all time use Telegram's participant-history method.
Other ranges page whole-group search results from the signed-in account and
delete ordinary matching messages in batches of up to 100. Preview, deletion,
and final count verify each result's sender, group, date and message type.
Counting through search pages excludes service messages and reconciles
Telegram's returned results with the local date range. Telegram flood waits
pause the job. Message-specific errors are isolated and the job continues with
the remaining IDs.
