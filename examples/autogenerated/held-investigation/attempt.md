# Held ICU response on a replacement Android Activity

The inputs are the previously installed signed reader, pinned ai-ci observer,
its killed-host and offline Arena captures, the official Shizuku starter and
a fresh evidence directory. The output is either a nonzero exit at the first
unobserved transition or a receipt with request counts, task and attempt
records, UI observations and independent Arena readback.

The relation between two durable observations preserves the task, result and
request URL. Activity replacement preserves the attempt. A single permitted
restart replaces the attempt. A cancelled read cannot own the next result.
An independent history comparison requires one additional visit, one new
receipt, no changes to earlier committed bytes and the exact fixture digest.
Offline reopening requires the same selected visit, bytes and visible text.

Grease drives the pinned ai-ci server, Android shell, APK and Arena checks.
IB's Idriç lifecycle policy makes the restart decision. The observer reads
persisted records and starts real Activities. It does not call the scheduler.
Only the verified x86_64 API 29 and 34 emulators use privileged adbd readback.
The authority provider and worker must run as shell UID 2000. No privileged
access is granted to the reader. Only public test fixtures may be captured.
Stopping the fixture makes the tested origin unreachable. This does not
claim the device lost access to all networks.

## Execution

The chart case exercises an ordinary ICU read on this same installation.
It uses the held endpoint twice within a host control to prove that the
same URL can serve two different chords. On Android it changes the fixture
after the first successful read. The server must still have exactly one GET
after a reflow. A cold offline open must show the original chord columns,
and the original receipt must still match the first body. This isolates
document retention from live Google and the external Tablature handoff.

The Android observer matches the new navigation number in the worker,
presentation callback and completed disk write before stopping the
process. It records individual durations and raw frame statistics.
Callback return time alone cannot establish when a frame reached the
screen. The host control rejects stale, mixed-navigation and failed
storage events. After the protected request test, a History search for
“river” must open the same generation offline. The full archive must
remain unchanged after selecting that visit and going Forward.

`verify-native.grease` runs `observe.grease --fixture-check` with the pinned
ai-ci checkout and qualified host ICK. This verifies the actual GET barrier,
two request and release counts, byte equality and the observer's refusal
of a changed task or reused attempt. The host check passed with the
`d059e45b56de1f9b17e71852c886111940701f27` ai-ci fixture. Grease also
parsed the required Android coordinator.

`observe-all.grease` runs the Android case after the existing independent
Activity observer. It continues that observer's killed GET without providing
another URL. It then replaces the Activity during a new GET, cancels a held
read before submitting the next, kills the Binder user service alone and
separately stops Shizuku. The response barrier opens only after each
interruption. The second GET in the worker-death case is the sole permitted
restart. Each successful case closes the origin, stops Shizuku, restarts the
reader and compares retained bytes and history before continuing.

The same installation then opens a protected loopback page. A synthetic
server applies a change and drops its response. The observer checks the
journal and effect count after killing the attributed WebView renderer,
reopening offline and explicitly resuming the origin. The count must stay
at one and the original Arena and investigation must remain unchanged.
The test uses an HTTP exception for 127.0.0.1 only. It cannot qualify
methods that WebView never presents for interception or side effects
disguised as reads.

The local SDK provides build tools but no adb or emulator. Android and C67
execution remain unverified. The Android observer must fail if emulator-only
privileged readback or the shell UID boundary is unavailable.
