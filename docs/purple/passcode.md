# Local passcode keyboard layout

Purple Telegram accepts an English local passcode typed while the Persian
keyboard layout is active. When checking an entered passcode, desktop first
tries the exact UTF-8 bytes entered. Only if that fails does it try the
Persian-to-English candidate from the shared `purple-core` mapper. Characters
outside that mapper stay unchanged. A failed pair of checks counts as one
passcode attempt for the lock screen and existing passcode controls.

This applies to an already running account and to startup decryption, including
the legacy single-account format. Upstream derives each key in
`Storage::PasscodeDerivation`; Purple's `PreferPasscodeForWrap` runs at its start
and keeps the counterpart only when it alone opens the stored wrap, so a KDF
passcode costs extra derivations only when its text has a counterpart. The host
gate `cases-storage-passcode` checks that decision. Legacy migration encrypts the new local key
with whichever candidate actually unlocked the old key. Setting or changing a
passcode still stores the exact new passcode entered; no stored passcode is
rewritten just because its keyboard-layout counterpart was accepted.

The mapper is `purple/purple_passcode.cpp` in the `purple-core` submodule. Its
test covers the complete 85-character map, mixed text, and characters that
must remain unchanged. The desktop application compiles that source directly.

On Android, the signed APK from source `5e428532` with core `e7bf8544` was
tested on a disposable emulator account. A text passcode set as `qwer` unlocked
with Persian keyboard input `ضصثق`, and the exact ASCII `qwer` unlocked too.
Passcode Lock was then turned off and the account remained logged in.

## Lock dashboard

The Passcode Lock action opens Purple’s privacy dashboard. The full clock
and weather remain visible above a small passcode strip. The passcode starts
focused. Press Return or click Unlock. Log out opens the existing
confirmation. Return from a cover without locking with Escape, `q`, F8 or
the Return button.

Press `l` or click **Lock with passcode** on an unlocked cover to lock the app.
Auto-lock while covered takes the same route. A successful unlock dismisses
the dashboard and restores focus if the original control still belongs to
the same available account and window. New system location permission
prompts wait until the app is unlocked. Existing weather settings still
apply while locked.

## Auto-lock during calls

A connected one-to-one call keeps Purple awake for passcode auto-lock.
Group calls, video chats and livestreams count once the server accepts the
join, including while media connects and while the microphone is muted.
Ringing, waiting to join, failed and ended calls use the ordinary timeout.
After the last active call ends, the full timeout starts again. The privacy
cover can still be opened manually, and the Passcode Lock action is
available during calls.

## Touch ID on macOS

Purple checks that the lock screen is visible and has keyboard focus before
requesting system authentication. Touch ID and Apple Watch use Apple's
authentication view inside the lock screen. Only one request can be pending
across Purple's windows. A pulse beside the passcode shows that the request is
armed. Green confirms success and red returns you to the passcode. Switching
away, pressing Escape or typing a passcode cancels that request.

Purple checks availability before creating the Apple view. When authentication
is available, the view is centered on the strip’s glyph and moves with it.
If Touch ID and Apple Watch are unavailable, the strip shows the local Purple
passcode field without the Apple authentication view.
The app menu and keyboard Quit remain available throughout authentication.
Keyboard Quit still follows the **Warn before quitting** setting.
See [upstream hooks](upstream_hooks.md#macos-passcode-unlock).
