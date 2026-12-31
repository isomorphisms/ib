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

## Ordinary Read from History

With Shizuku stopped, open History, open Sources, enter the fixture URL
and tap Read twice. Before the repair the reader could reserve its only
unfinished task before checking authority. The first tap could wait without
issuing a GET and the second could be refused. Both taps must now leave the
address editable, the previous task unchanged and the origin untouched.
Start Shizuku with IB authorized and tap Read once. The reader must replace
History and display the title “Depot” and the sentence “Tram 47 is here.”
The fixture uses an immediate response at
`http://10.0.2.2:18494/held-uncommitted` on the emulator.

`receive_reader_action` checks the typed URL and capability before
`ReaderBridge.navigate`. The native worker checks authority again before
the Binder service runs the ICU GET. The reader reopens the committed
bytes, prepares the document and selection layout and installs the text
in the reader view. A saved interrupted read still uses normal recovery.

The installed observer distinguishes no request at the origin, a response
without a verified source, rejected layout or presentation, and missing
visible text. It requires one GET, the original digest, one new visit and a
fresh frame for the same navigation. The timer runs from native submission
to frame commit. A separate UI dump must show the exact paragraph with
nonempty bounds and no covering panel. Polling time and Shizuku setup are
excluded. The two-second limit applies to this small local page only.

The host controls keep every successful line while adding a failed
acquisition, an early slow frame or a second timing for the same
navigation. Earlier checks could still report 250,000 microseconds for
that trace. The fresh read must progress from one acquisition through
one to three consecutive layout passes, one successful renderer callback
and one frame. The callback duration cannot exceed the time from request
to return. That time cannot exceed the time to frame commit. The main
Looper serializes renderer calls, so the unnumbered return must belong to
the matching begin before the timing record. A slow frame for another navigation has no bearing on this measurement.

The reflow button requests a new navigation for the chart already on
screen. Before dispatch, IB records the new navigation, the displayed
source generation and the Activity epoch. The observer compares those
last two fields with the pre-tap chart checkpoint and presentation.
After a restart, the navigation number can differ from the source
generation. For example, the Android 14 trace showed generation 2
on retained navigations 1 and 3, then a fresh chart on navigation 4.
Match the fresh presentation to its timing record by navigation, check
the checkpoint generation and require that chart to be the last
presentation before the tap. The reflow on navigation 5 must retain
that chart's surface and generation.
The worker must read the same source and the renderer must acknowledge
it on that surface. The observer then requires a successful return and a
committed frame for the requested navigation. Reflow reads the retained
document locally. A redirect or an independent navigation cannot replace it.

The cursor writer runs asynchronously during or after presentation.
One durable write is required, even when it finishes after the frame.
A trace that presents only a second navigation fails. Interleaving that
same second navigation with a complete reflow preserves the requested
frame time. These checks cover the collected log interval only.

Before editing Sources, check exactly one enabled input. Accept an empty
field or the Android hint. Only clear populated text. Verify the complete
new URL on the screen before tapping a control. Opening an offline download
must publish its cursor and append one complete visit while preserving
all prior visits. The observer polls the byte count separately because
the cursor can become visible first.

## Returning to an unsent form during a download

Fill in the protected form before starting the timetable request. This keeps
WebView startup outside the worker's 15-second socket receive timeout.
With the server holding the response, return to the same form and verify
the note, task record, renderer and Activity. Release the response and
repeat the checks. The server must have served the form once and received
no submissions. An idle Cancel, blank Search and invalid Read must leave
the note intact. The next Read must start on its first tap.

Android can report a visible WebView before its editor appears. UiAutomator
can also return success with a null root and no XML. Use a new file for
each observation. Reject missing or competing editors after the bounded
wait. Never retry a tap, text entry or submission to obtain a passing result.

After stopping both origins and Shizuku, restart IB and open the timetable
from History → Downloads. Check the original bytes and receipt, then hold
separate responses while choosing Back and a saved visit. Each transfer
must finish without displacing the chosen document or adding a visit.

Run the integrated reader workflow on API 29 and 34. Inspect
`investigation/ordinary.ui`, `ordinary.png`, `ordinary.log`, `ordinary.tsv`
and the origin log with the final receipt. The host fixture check exercises
the rejection conditions without Android. Physical A1 and C67 each need
their own installation, observed text and timings over a reachable origin.
