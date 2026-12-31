# Media playback

Purple's changes to how voice and round (video) messages play on Desktop. The
design, with the reasoning and the Android side, is in
[media_design.md](media_design.md); this page describes what is built.

The code is in `Telegram/SourceFiles/purple/`:

- `purple_media_playback.{h,cpp}`: the app side of every feature below.
- `purple_media_restart.{h,cpp}`: the guarded history restart FIFO.
- `purple_media_rules.{h,cpp}`: the decisions behind the hooks, with no Qt and
  no app types, so the cases in `purple/tests/` run them on their own.
- `purple_voice_queue.{h,cpp}`: the voice queue tracking and walk, with the
  pure parts in `purple_voice_queue_rules.{h,cpp}`.
- `hooks/media_playback.h`: the facade that upstream files include.

## Double-click restarts from 0:00

A double-click on the voice or round message that is the current voice-type
track seeks it to 0:00 and plays it, even if it was paused.

- It works in the chat history (`HistoryInner`) and in the other message
  lists, such as replies, pinned and scheduled messages (`ListWidget`).
- It is declined, and upstream's double-click runs as before, for any button
  other than the left one, while messages are selected, for a handler that
  does not open a document, for a document that is not a voice or round
  message, for view-once media, and for a message that is not the current
  track.
- The message is the click handler's own when it has one. The seek areas
  (a round's whole circle, a voice message's waveform) are built without
  one, and upstream returns them only while the hovered message is the
  current track, so a handler with no message whose document is the current
  track's takes the current track's message.
- A track that is streaming is seeked to 0:00. One that is current but not
  streaming yet (its length is not known) is played again from its start,
  which restarts the stream; the position saved for it was already used up
  by the first click.
- The first click of the pair still does what a click does: a playing message
  pauses for under one double-click interval, then restarts. A stopped one
  starts, then starts again from 0:00. Waiting for a possible second
  click would delay every single click, so it is not done.
- History queues its restart on the same main queue as the first click's
  document action. The first click therefore finishes before restart even
  when native input arrives in a batch. The full voice identity is checked
  again at execution, and seekability is read then. Destruction of the
  player, originating list or original window cancels the restart. The float
  keeps its synchronous restart because its first click toggles directly.
- When the restart happens the double-click never reaches
  `mouseActionStart`, so the second release toggles nothing and the
  Reply or React quick action does not run.
- The floating round restarts the same way on a double-click (see "Floating
  round controls"); its old double-click action, opening the message, moved
  to a hover button.

## Private-chat voice queue

When a voice or round message ends, upstream plays the next one in the chat
(unless the experimental `disable-autoplay-next` option is on). With
`[playback] private_chat_queue_p` on, the default, a queue you start in a
one-to-one chat on the other person's message plays only their messages and
skips yours. Settings > Purple > Media playback > Keep the voice
queue to the other person switches it; the value lives in `settings.toml`
([config.md](config.md)), so it follows the file to other devices.

- The rule is purple-core's `AnchorForManualPlay` and `QueueKeeps`
  (`purple/purple_playback.h` in the submodule), so Android applies the same
  one. "Theirs" means incoming: a message they forwarded to you counts as
  theirs, one you forwarded as yours.
- One-to-one means a user chat other than Saved Messages, Replies and
  Verification Codes. Bots count. A manual play on your own message, in Saved
  Messages, in a group or in a channel changes nothing.
- A manual start, including replay of the same message, captures the settings
  before callbacks run. The native player commits that snapshot after document
  admission and before pausing interrupted music. Automatic advancement keeps
  the snapshot. Its one-use token is installed after the next-item notification,
  immediately before internal playback, so a listener's manual play stays manual.
- Settings > Purple > Media playback also offers the stock single-choice
  "After a voice message" box: Resume music, Unheard messages then music, or All
  following messages then music. The independent resume switch leaves the same
  interrupted music track and position paused when off. These shared settings
  use `after_voice` and `resume_music_after_voice_p` in `[playback]`.
- As on Android, the continuation chooser applies when music was interrupted.
  Voice playback captures a resume only for a song that was playing when
  interrupted. A pending stop, paused song, or empty player cannot start music
  when voice playback ends. The streaming error path also checks the live
  interruption flag after its callbacks finish.
  Without interrupted music, the ordinary following-message queue remains in
  effect, including the private-chat ownership rule. Unheard skips outgoing
  messages and ends at a heard incoming message. Changes apply on the next
  manual start rather than halfway through an automatic queue.
- Queue scope follows the native normalized history, forum topic and monoforum
  sublist, with a weak session identity. A nested new play or stop invalidates
  the old native continuation; pause or resume during a next-item notification
  cancels that pending automatic transition without breaking call/seek resumes.
- A scoped native music-pause claim publishes the existing resume flag before
  pause notifications. A successor voice start therefore keeps the interrupted
  music policy; newer Song intent clears that claim, and the old Voice frame
  cannot re-arm a consumed flag. No extra track or position bookmark is stored.
- Player finish retires Voice streams and generations before the singleton is
  destroyed, and declines callback-issued Voice starts while it is finished.
- Sleep-timer completion still runs before repeat or next-item selection and
  never resumes music through the voice-end path.
- The walk starts at the message upstream would play and skips your messages
  until one of theirs. It stops at the edge of the loaded playlist window
  (about 32 messages either side), so more than about 31 of your own voice
  messages in a row end the queue. When none is left the queue ends as it
  does today.
- Only automatic advances of the voice-type player in the anchored chat are
  confined. Songs, manual next and previous, and other chats follow upstream.

## Video message size

Settings > Purple > Media playback > Video message size chooses how
large a round message is drawn in chats: 100, 150, 200 or 250% of upstream's
240px, or Actual size. The default is 200% (480px).

- Actual size shows each round's own pixels one to one on this screen: its
  source side divided by the device pixel ratio. The choice is labelled with
  the percentage that gives for a 400px Desktop recording, so it reads
  "Actual size (83%)" on a 2x screen and "(167%)" on a 1x one. A round whose
  size is unknown is treated as 400px.
- The choice is device-local, in the generic preference store under
  `purple-video-message-scale` (a percent, or `actual`). A missing or
  unknown value reads as 200%. It is not in `settings.toml`, because a size
  belongs to one screen.
- Unlike upstream, a round is scaled up as well as down. In a chat column
  narrower than the size the round takes the width there is, as photos do.
- 100%, rounds hosted in an instant view and other media keep upstream's
  sizing exactly.
- Above the 430px message width the bubble limit is raised to the round's
  width with its reply or forward header, so 200% is not clipped. When the
  round carries an ephemeral plate Purple leaves upstream's limit, which is
  already computed from the larger round.
- Changing the size re-measures every round message in loaded chat
  histories at once, in every list that shows it (`requestItemResize`).
  Rounds only loaded in another list (replies, pinned, scheduled) take the
  new size when that list is next opened. Moving the window to a screen
  with another pixel ratio changes Actual size from the next layout.
- Larger sizes look softer: a 400px recording drawn at 480px on a 2x screen
  is a 2.4x upscale. The row's caption says so.

Known limit: `Gif::countOptimalSize` measures with `st::msgMaxWidth` as a
fixed bound, so Purple reads exactly that width as "no limit". A chat whose
room for the round is exactly 430px wide therefore shows the full size for
that one width and may overflow it by the difference.

## Floating video message size

When a playing round scrolls out of view, it continues in the floating player.
Settings > Purple > Media playback > Floating video message size offers
**Same as in chat** and a **Custom size** from 120 to 480 logical pixels in
steps of 10. The preview updates as you move the slider. Save writes
`[playback] floating_round_size` to the synced settings file.

- **Same as in chat** uses the video message size from the chat. The floating
  widget is capped at half the window's shorter side, with a floor at the
  stock widget size.
- **Custom size** sets the video diameter. The shadow margins sit outside it.
  If the round and its shadow exceed the window's shorter side, the diameter
  shrinks to fit.
- The size is chosen when the float is created. The next float uses the
  current size setting and window dimensions.
- Docking and closing by dragging use the widget's full size.
- An explicitly stored old “Keep the size when it floats” setting migrates
  to `"chat"` when on or `"128px"` when off. An existing Desktop size is
  kept. The old local preference is cleared once the migration succeeds.

## Private music listening

Settings > Purple > Media playback > Keep music listening private is on by
default. It suppresses Telegram's music listening reports for chat and playlist
playback. The switch is app-wide and stored as `[playback] private_listening_p`.

Changing the switch discards the current reporting interval. Turning privacy
off starts fresh from the next playback update, so earlier private listening
is never included. A queued file-reference retry is revoked by either privacy
transition or tracker destruction. With privacy off, the usual minimum listening
duration and retry behavior apply.

The toggle reuses the stock Settings button, switch, and divider text. Host
coverage is `cases-music-listening`: the real privacy policy and exact tracker
methods run with inert clock, timer and Telegram request ports. It exercises
playing and paused transitions, duration boundaries and delayed retries. The
ports and extracted tracker definitions share a fixture namespace, so the Debug
precompiled header's real message and schema types remain distinct. The gate
also syntax-checks the production tracker, settings and playback units; it does
not send reports or exercise a live decoder.

## Floating round controls

The floating round is still dragged as before, and dragging it mostly off
the window still closes it. Hovering over it shows a row of three buttons
across the middle of the circle, where it is widest, so the row fits the
stock 128px circle too:

- Open the message: what a double-click on the float did upstream. It goes
  through the same callback, so the chat opens the same way.
- Play or pause, with the glyph following the player.
- Close: stops the voice-type player, as dragging it off does.

A second row under them seeks back and forward by the seek step; see
[media_recording.md](media_recording.md).
Step seeking keeps the floating video in place and displays its previous
frame while the same message's decoder prepares the new position. A temporary
missing frame does not trigger the slide-out and slide-in animation. Stop,
close, switching messages, and hiding the float behind its chat still work
normally; a float that has not appeared yet still waits for its first frame.

Clicks land only on the buttons; a press anywhere else still drags, and a
single click still pauses or resumes. A double-click on the float now
restarts the round from 0:00, like a double-click on a round in a chat,
including one that is not streaming yet. The buttons hide while the float is
dragged and come back when the drag ends with the pointer still over it.

Following the queue: when the next voice or round message starts on its own,
upstream already leaves the chat where it is if you scrolled away.
`HistoryWidget::scrollToCurrentVoiceMessage` and
`ListWidget::scrollToCurrentVoiceMessage` scroll only when the message that
just finished is still on screen and you have not scrolled in the last
second, and the floating round shows the new message whenever it is off
screen. So Purple changes nothing there.

## Download priority and stuck downloads

The file you are playing (a song, a voice message or a round video) downloads
ahead of everything else in its account: media viewer and picture-in-picture
streams, Purple playlist caching, pinned music, cover art and autoload. When
playback moves to another file, the previous one drops back to its normal
priority. Playlist cache readers run at the background priority, so anything
you open yourself goes first.

The stock download queue serves only its top priority while parts are in
flight, and within one priority the newest request first. That could keep
older requests waiting for as long as newer ones arrive. Purple keeps that
order for three parts in four and gives every fourth part to the ready
request that has waited longest (at least two seconds), so older downloads
still finish.

At most three song cover requests are in flight per data center. Telegram
answers too many of them with a wait of up to an hour, and a waiting request
keeps its place in the download connection, which starts with only four. While
three covers wait, everything else is served as if the covers were not queued,
and the watchdog below does not take them for a stuck connection.

A watchdog checks each download data center every ten seconds. When the
network is up and a data center has parts in flight or ready requests but
has sent nothing for 30 seconds, it writes one `Purple Downloads:` line to
`log.txt` (parts in flight per session, queued requests by priority, ready
count, stream and file counts and the longest wait; never file names or chat
titles), restarts that data center's download connections so in-flight parts
are sent again, and resumes sending. No app restart is needed.

## Upstream hooks

Every hook is listed in [upstream_hooks.md](upstream_hooks.md), section
"Media playback". `purple/test_media_hooks.py` (gate `test_media_hooks`)
fails when a merge drops one of them.

- `history/history_inner_widget.cpp`, `HistoryInner::mouseDoubleClickEvent`,
  and `history/view/history_view_list_widget.cpp`,
  `ListWidget::mouseDoubleClickEvent`: one early return through
  `Purple::RestartOnDoubleClick`, after the read-metrics call and before
  `mouseActionStart`.
- `history/view/media/history_view_gif.cpp`, `Gif::countThumbSize` and
  `Gif::bubbleWidthLimit`: one early return each, through
  `Purple::VideoMessageThumbSize` and `Purple::VideoMessageBubbleWidthLimit`.
- `media/player/media_player_instance.cpp`, `Instance::playStreamed`: one
  call to `Purple::PrioritizePlayback` after `lockPlayer`. The download queue
  hooks are listed in upstream_hooks.md under "Download priority and stuck
  downloads".
- `media/player/media_player_instance.cpp`, `Instance::moveInPlaylist`: one
  guarded early return through `Purple::ConfinedVoiceNext`, right after
  `useIndex` is computed. It plays the chosen message through upstream's own
  `jumpByItem`, so the chat still follows it the way upstream does. The
  tracking needs no upstream line: it starts from the existing
  `Purple::OnMediaPlayerStarted` call in `core/application.cpp`.
- `media/player/media_player_float.cpp`, `Float::Float`: one line after the
  stock size, `size = Purple::FloatPlayerSize(parent, document, size);`.
  The shadow, frame and progress arc all follow `size` already.
- The same file: `Purple::DecorateFloat(this, _doubleClickedCallback)` at the
  end of `Float::Float` (hover controls), and one early return through
  `Purple::RestartFloatOnDoubleClick` at the top of
  `Float::mouseDoubleClickEvent`.

## Tests

The restart and size fixtures link QtCore. The Debug precompiled header uses
its version-tag symbol even when the tested rules themselves use no Qt types.

- `purple/tests/media_restart_cases.cpp` (gate `cases-media-restart`): the
  restart decision for every reason to decline, seek against replay, and the
  handler-context resolution.
- `purple/tests/media_restart_fifo_cases.cpp` (gate
  `cases-media-restart-fifo`): the retained FIFO helper with real
  `ActivateClickHandler` and CRL dispatch, both initial playback states and
  queued or settled first clicks, waveform and single-click controls,
  changed identity, player/list/window destruction and late seekability.
  Audio state and the history widget are modeled; no decoder or native
  mouse-event delivery is exercised.
- `purple/tests/media_size_cases.cpp` (gate `cases-media-size`): the stored
  preference, the sides for every choice including Actual size, the column
  clamp, the bubble limit and the float size with its window cap.
- `purple/tests/voice_queue_cases.cpp` (gate `cases-voice-queue`): the walk
  over a fake playlist (skips yours, stops at the edge, declines when not
  confined), the manual or automatic classification with its expiry, and
  which chats count as one-to-one, with the real purple-core rule.
- `purple/test_media_hooks.py` (gate `test_media_hooks`): the hook pins.
- Needs a GUI check after a build: double-click a playing and a paused voice
  message and round, in a chat and in a replies thread; each size, Actual
  size on a 1x and a 2x screen, a narrow window, a round with a reply, and
  the float with the toggle on and off in a large and a small window, and
  the float's hover buttons, drag and double-click, and a private chat where
  their message, then yours, then theirs play in turn.

Player seek button lookup asks Qt for a named QWidget and checks its concrete
button type with C++ RTTI. AbstractButton has no Q_OBJECT of its own, so Qt's
typed findChild cannot safely use it as the queried metadata type.


## Desktop sleep timer

The Desktop timer is included in signed builds and passes the host sleep
timer checks. Playback expiry, seeking and manual resume still need checks
in the live player and video viewer.

One device-local, app-instance timer pauses Song, Voice/round, ordinary viewer
video and PiP through pause-only paths. Calls, recordings, live streams and
stories are excluded. Presets are 15 minutes, 30 minutes and one hour; custom
values range from one minute to twelve hours. The generic device preferences
remember the last choice and custom value, never the active timer.

The stock player bar owns a moon/countdown IconButton and media-player dropdown;
its width is reserved outside the fading secondary controls so an active timer
stays visible in a narrow bar. The viewer offers menu rows; PiP obeys the timer
without an indicator. The unbound `media_sleep_timer` shortcut toggles the last
choice and refuses to start with no loaded media or no eligible end item.

Timed mode uses an adjusted crl deadline and base::Timer. A queued system-sleep
check runs after stock clock adjustment. End mode binds the current player and
item, follows manual changes on that player and preserves same-stream viewer/PiP
handoff. Losing the owner cancels it. Its end hook precedes repeat and autoplay,
clears pending resumes and pauses other players. A finished song keeps one
pending manual advance through the normal queue; voice ends through stock UI.

Expiry never toggles playback, rewinds or restarts it. All delayed call/voice
resume flags are cleared before any pause. Active buffering stays user-paused.
The timer turns off before pausing, including reentrant end updates. Manual play
afterward has no timer. Android has its own device-local timer. A PiP indicator
and longer fades remain future work on Desktop; no auto-restart, shake, episode counting or socket interface
is included.

Repeated audio slider starts refresh the same pending item without recapturing
its temporary paused state. Each start rearms only its upcoming native pause
as temporary; expiry and explicit Play/Pause intent survive later movements.

Seek pause intent belongs to the exact pending audio seek or video stream.
Expiry consumes held-seek resume intent even if already paused. Release restarts
at the selected position with pause retained; explicit Play supersedes it.
Finishing, cancellation, item changes and teardown retire that intent. Explicit
viewer/PiP Play and Pause synchronize restart intent for later keyboard, numeric
and chapter seeks. Temporary seek pauses do not count as user Pause.

### Sleep expiry cancels pending playlist starts

The timer controller revokes pre-expiry playlist and queued native start
admissions before any expiry pause or publication. It then holds a fresh Song
frame through expiry so the pause can run after the old frame was revoked.
The native stream, position and end-item pending advance are retained by the
pause-only path. Already-owned saved order survives cancellation; fresh manual
Next/Retry/Play can act after expiry without reviving old store or resolver work.
An already-stopped outgoing handoff row uses explicit fresh owned recovery, while
ordinary paused-stream resume keeps the existing native resume operation. This
is a private source candidate with no native or GUI qualification.

The first owned resume command after expiry is admitted against a fresh cursor
and waits for active Song frames to unwind before invoking the existing native
resume. This lets explicit Play from an expiry notification survive the remaining
expiry pauses. A playPause action that requests Pause keeps the stock pause path.
No stopped-row resolution is used for an ordinary paused-stream resume.


The existing voice-queue host case retains the private-chat checks and adds
captured continuation settings plus literal current Voice bridge/native method
coverage with typed document, state and callback ports. Its negative control
removes only the current navigation guard after the switch notification.
Complete player units are syntax-checked separately. These port checks do not
replace real audio-stream, account-lifetime or Settings visual verification.
