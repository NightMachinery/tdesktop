# Forwarding from chats that restrict it

Telegram's server refuses to forward messages from a chat with **Restrict
saving content** on, and single messages can carry the same mark. No client can
change that. In those chats Purple's **Forward** sends **copies** instead: new
messages from you, with the same text and media.

## What you see

Forward works as everywhere else: from the message menu, a selection, the
media viewer's and profile's lists, or by dragging. The line above the message
field reads "Copies, from ..." instead of "From ...", and a notice says that
Purple sends copies.

- Each copy starts with the sender's name in bold. For a message that was
  itself forwarded, that is the original author. Your own messages get no name.
  A contact appears under the name you saved for them, and the people you send
  the copy to will read it.
- **Hide sender's name** in the forward options leaves the name out, and
  **Hide caption** leaves out captions, as for a normal forward.
- A selection can mix restricted and ordinary messages. The ordinary ones are
  forwarded normally, in their place.

## What a copy keeps

- Text with its formatting and link preview, photos, videos, GIFs, music,
  files, voice and round messages, stickers and contacts. Albums stay albums.
- A location becomes text with a map link.
- A formatted article keeps its formatting if you have Premium and it has no
  media in it. Otherwise it becomes plain formatted text.

A copy has no "Forwarded from" header, no original date, no quoted reply and no
reactions. Polls, checklists, games, invoices, paid media, stories and
self-destructing media cannot be copied. They are skipped, and the notice says
how many.

Stickers, round messages and contacts have no caption, so the name goes in a
message before them. The same happens when the name would push a text over
Telegram's length limit. A caption longer than your account may write follows as
a text message. Where every message costs Stars or slow mode is on, Purple sends
no extra messages: such a name is left out, and media with an oversized caption
is skipped.

## Limits

- Media is downloaded and uploaded again, so large files take a while. The
  next message waits for the upload before it, because parallel uploads would
  arrive in the order of their sizes.
- Quitting Purple before the last copy is on its way drops the ones not sent
  yet.
- A temporary file holds a download until its copy is sent. It is then deleted.

## Code

`purple/purple_forward_copy_plan.h` decides which messages belong together and
where the name and long captions go. It has no Telegram types, and
`purple/test_forward_copies.sh` tests it (gate `test_forward_copies`).
`purple/purple_forward_copies.cpp` downloads, reads and sends. The hooks are
listed in [upstream_hooks.md](upstream_hooks.md).
