# Saved voice transcripts

Purple keeps the text of a voice or round message once it has been
transcribed. **Copy Transcript** in the message menu copies it at any time:
with the text closed under the message, and after a restart.

## What is saved

- **Voice messages you send from this Mac,** in any chat, Saved Messages
  included. (Telegram does not flag those as outgoing, so do not test for
  `out()`.) When the message gets its server id, one on-device transcription
  of the sent audio runs in the background. Locked, hold-to-record, trimmed,
  resumed and docked recordings all take this path. It runs only while
  **Transcribe while recording** is on and a speech model for the likely
  language is already downloaded. It never opens the text under the message.
- **Anything the transcribe button finishes,** on received and sent messages,
  on-device or cloud, voice or round.

The live text shown while recording is not reused. It is often behind when
Send is pressed, is dropped when a recording is docked or not locked, and may
have been edited into a text message.

Cloud text replaces on-device text for the same message, never the reverse.
The transcribe button opens a saved text without transcribing again. The one
exception is cloud mode with only an on-device text saved: the button then asks
the cloud, and the better text replaces the saved one.

## What is not saved

- View-once and other self-destructing media.
- Scheduled messages and quick replies. A scheduled voice message can still be
  transcribed with the button after it is sent.
- A sent voice message whose background pass did not finish before Purple quit.
  The button works for it.

## Where, and for how long

One file, `tdata/purple/transcripts/transcripts.prc`, in the encrypted format
and with the key of the recording bin (see
[media_recording.md](media_recording.md)). It is per device and is not synced.
A file that does not read cleanly is renamed to `.bad` and a new one starts.

A text is deleted when Purple learns that its message was deleted, its chat
history was cleared, its auto-delete time passed, or the account logged out.
Two deletions can go unnoticed for a message that is not loaded: one made on
another device while Purple was offline for long, and a delete-by-date range.
The text then stays in the encrypted file, with no message to open it from.

## Code

- `purple_transcript_book.{h,cpp}`: the entries and the file contents, on
  QtCore alone. Host case `transcript-book`.
- `purple_transcripts.{h,cpp}`: the file, the background pass, deletion and the
  menu item.
- `hooks/transcripts.h`: what upstream files call (see
  [upstream_hooks.md](upstream_hooks.md)).
