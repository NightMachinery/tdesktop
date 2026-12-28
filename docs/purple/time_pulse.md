# Time pulse

Purple pulses around the edges of the active window after every five minutes
of use. A pulse lasts 20 seconds. Bold is the default, with a wider glow, a clear edge and a hold
at full strength. The first, third and fifth reminders breathe once in teal.
The second and fourth breathe twice in amber. At 30 minutes the edge breathes
three times in pink, then the cycle repeats. The breaths share the whole
pulse, so they are slow swells: one of 20 seconds, two of 10, or three of
about 7. The optional label
shows the total active time in the session. With animations disabled in
Power Saving or Reduce Motion enabled on macOS, each reminder is a single
tint that appears, stays for the whole pulse and fades, at the chosen
boldness. A pulse ends early when the window loses focus or gets covered.

## Active use

An input keeps the clock running until the idle threshold. The clock pauses
when Purple is hidden, minimized, unfocused, covered by the privacy screen or
locked. It resumes after short breaks and starts a new session after five
minutes away. Without focus its timer stops entirely; the clock works out the
length of the break when focus returns. A reminder that comes due while the window is unavailable is
skipped. All windows share one clock, and only the currently focused Purple
account window can show a reminder. The clock starts fresh when the app opens,
when you enable Time pulse, or when you change a timing setting. The clock
uses the same last-input timestamp as Screen Time and runs independently
of screen-time logging. It writes no activity history.

## Customize

Open **Settings → Purple → Time pulse** or use the **Time pulse** group in
Customize. **Boldness** applies to all three levels. Subtle narrows and dims
the glow, Normal uses the original effect, and Intense adds a faint tint
over the window. Each frame redraws only the edges and the label; Intense
redraws the whole window, because of the tint. **Duration** sets the length
of every pulse. One longer than the interval is cut to it.

Use **M-x → Preview time pulse** to see the three levels in
sequence at the current boldness and duration, a minute in all by default.
Run it again to stop. The session clock continues during the preview.

The app-wide settings can sync between Desktop and Android.

```toml
[time_pulse]
enabled_p = true
boldness = "bold"
interval = "5m"
duration = "20s"
cycle = ["gentle", "stronger", "gentle", "stronger", "gentle", "very_strong"]
idle_after = "120s"
reset_after = "5m"
label_p = true

[time_pulse.levels.gentle]
color = "#38B6A5"
strength = 0.32
breaths = 1

[time_pulse.levels.stronger]
color = "#F5AC49"
strength = 0.50
breaths = 2

[time_pulse.levels.very_strong]
color = "#EE67B3"
strength = 0.72
breaths = 3
```

Use positive times, a non-empty cycle of the three level names, a
`#RRGGBB` color, a strength from 0 to 1, and 1 to 5 breaths per level. An
appearance edit takes effect on the next reminder. Set `enabled_p = false`
to turn off scheduled reminders.
