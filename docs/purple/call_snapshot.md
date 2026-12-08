# Call snapshot

Press `s` in a call window to save a snapshot and copy the preferred image.
Press `y` to copy without saving a file. From a main window use `SPC c s`, `SPC c y`, or
search M-x for **Save call snapshot** or **Copy call snapshot**. M-x also
works with Modal keyboard shortcuts off if the stock-mode M-x shortcut is
enabled. From a main window you can capture while the call window is minimized.

Purple copies the decoded frames into one collage. It keeps each frame's
aspect ratio and rotation, leaves your own camera unmirrored, and limits
the image to 4096 pixels on its longest edge. Paused cameras and sources
without a decoded frame are skipped. Very large calls can include only the
senders the client has loaded.

By default the image includes your camera and the remote cameras. A group
screen share or live stream is included when there are no eligible cameras.
In a 1:1 call, the remote camera and the remote screen share use the same
incoming video track and are both eligible. If two calls have eligible video,
the group call takes precedence.

## Files and feedback

The default destination is **Pictures / Purple Telegram / Call Snapshots**.
When two captures are saved, their names share the key press time and
end in `instant.jpg` and `best.jpg`. A single capture uses a plain name
such as `Call 2026-12-07 at 14.03.22.jpg`. A collision adds a number
to the shared name. The save confirmation has a **Show in Folder** link.

The first capture from a call window flashes briefly. If you are sharing
your screen, Purple records the result only in notice history (`SPC h e`).
The privacy cover and passcode lock block capture. Purple keeps the capture
local and sends no notification to the other participants. Get their consent
where required.

## Settings

The Desktop app uses the following app-wide `settings.toml` defaults.

```toml
[call_snapshot]
self_p = true
screens_p = false
quality = "both"
labels_p = false
format = "jpeg"
folder = ""
copy_p = true
```

Set `screens_p` to include screen shares alongside cameras. Set `labels_p`
to add participant names. Turn `copy_p` off to make the save command leave
the clipboard alone. The formats are JPEG at quality 92 and PNG. Use a `~/` path to keep
a custom folder portable across computers that sync these settings. Invalid
values keep the previous valid values until the next successful edit.

With `"both"`, Purple grabs the frames available at the key press and
then checks whether a group call can deliver sharper frames. When the
second capture improves a tile's resolution or adds a newly decoded tile,
Purple saves both images and copies the sharper capture once. If no
second image improves the first, Purple saves one file and uses the
first capture for the clipboard. The waiting toast updates when
processing finishes. With `"best"`, Purple waits for the sharper
capture and saves one image. `"instant"` takes the frames already
available, with a short wait only if none are ready.

The quality request can wait up to 1.5 seconds before the fresh-frame wait. With room in the call's bandwidth
budget, Purple requests full quality for up to four remote sources or medium
quality for cameras in calls with up to 16 remote sources. An existing screen
share request stays in place during a medium-quality boost. Some senders
may deliver smaller frames, which the confirmation counts. Purple restores
its temporary requests after capturing and preserves changes made by the
call viewport during the wait. In 1:1 calls and live streams there is no
quality request, so Purple saves only one image.

[Key customization](keys.md) documents the `:call` map.

## Upstream hooks

`Calls::GroupCall::TrackQuality()` in `calls_group_call.h` and
`calls_group_call.cpp` exposes the current request so Purple can restore it
after a snapshot.
