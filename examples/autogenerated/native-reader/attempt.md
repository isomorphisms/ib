# Native reader application boundary

## Downloads completed behind another surface

`download_phase : Text → Int32 → Int32 → Text` distinguishes a checked
ordinary receipt that may be offered offline from one still waiting for
verification or browser work. A hidden completion has no presentation
authority. Persist task, source, generation, digest and final URL before
releasing its slot. Use the existing History worker for a separate Downloads
list and the verified destination path for the user's explicit open.
Only the resulting presentation can create a visit.

## Showing Shizuku availability

`reader_permission_changed : ActivityReference → Int32 → IO ()` updates
only an existing permission or search retry message. The current Activity
receives a display hint on the main Looper. Status checks and explicit
permission requests run off that Looper and share at most one pending
refresh. A prompt belongs to the connection selected by the user's tap.
Waiting work may use the hint to schedule a retry. Every dispatch still
requires a fresh permission, UID and epoch check.

## Returning to a checked page

An HTTP layout may be reused only after the original receipt and bytes
pass the normal readback and the measurements, width and reflow choice
still match. A retained plan is a private Bundle of strings and integers.
The adapter owns its lifetime. Idriç decides which occurrence may use it.

* `reader_revisit_layout` takes a private copy, the source identity,
  generation, planned journal and navigation kind. It checks the selected
  source, updates history and controls and looks up the latest passage.
* `restored_passage` takes source, display, coordinates and two offsets.
  It rechecks the coordinate wire when the link departure has changed.
  An invalid projection must never move the reader to an invented offset.
* A miss, trim, different width or font, or an older job never allows
  skipping the existing history, source or final Activity checks. A
  configuration or memory callback releases the two temporary entries.
  Neither a View nor an Activity belongs in those entries.

The managed Activity and the platform callback class use the existing
direct DEX path. Native code manages bounded references and measurement
lifetimes. Timing records contain counts and durations only.

## Limits and replay

Keep at most two static projections per process. Skip retention above
32 KiB of HTTP body, 128 style spans or 98,304 UTF-16 units across the
large plan strings. A warm return still reopens the receipt, hashes the
body, checks the selected history generation and compares both the viewport
width and Android Paint. A changed link departure uses the selection
coordinates again. No rendered browser DOM or refusal is eligible.

For each fresh calculation, reuse widths for identical single ASCII
characters measured with that private Paint. Continue measuring shaped
lines as complete strings. The existing worker timing record now gives
`layout_reused`, `paint_calls`, `advance_hits` and `paint_us`. Compare
these alongside the frame observation for the same navigation.

The acquisition worker can stay registered for ten idle seconds. A new
read still supplies an independent ingress and rechecks the current server,
UID, permission and epoch. Expiry, memory pressure, permission loss, death
or a failed transaction retires the worker. Never replay an uncertain send.

Run `tests/reader-responsiveness.grease` with the absolute checkout, the
qualified x86_64 ICK stage, NDK r27c and a fresh output path. The host
controls exercise reference ownership, stale insertions, status callbacks
and the real worker timer with simulated framework and Binder peers.
For Android, open two small static pages, repeat Back and Forward offline,
then change width or reflow mode and repeat. Require the same source and
passage, zero Paint calls for a warm projection, and new measurement after
a change. Check worker registration separately over two online reads.

Purpose: move the phone-facing text/action path from Java to checked Idriç
and directly emitted DEX. This is an application consumer of the Activity
adapter in android-NDK, not another browser/task/store implementation.

Types: ActivityReference, IntentReference, ViewReference, TextViewReference
and CharacterSequenceReference are distinct external platform domains. Raw
nullable Intent text is normalized through Android TextUtils before it enters
the visible text projection. Supplied source text is copied verbatim to a
native TextView; Android performs line wrapping. Reading a user-pasted text
uses the native CharacterSequence -> Text conversion. No HTML parser,
source store, durable task or navigation journal is introduced in this view.

Actions: Android create -> checked create_reader; Android XML onClick ->
checked receive_reader_action. Source panel disclosure is ephemeral viewport
state. Durable browsing state remains IB.LongViewTask/Pensieve/Cauldron.
The receiver and clicked view must survive the adapter unchanged.

Package identity: org.isomorphisms.ib.prepaint, label IB Prepaint, existing
public test signer. A build must preserve signer and use versionCode >= 2;
physical replacement installation remains separate acceptance. This source
does not replace or erase installed org.isomorphisms.ib.webview state.

Target: checked Idriç -> ANF -> direct DEX -> Android native framework views.
Application XML supplies the view construction; no Java/Kotlin/Gradle/d8,
AndroidX, Compose or JNI application path is selected.

Scope boundary: this first reader consumes already-extracted text and explicit
user input. Full retained-source projection, images, asynchronous acquisition,
Longview/Binder worker and durable navigation integration must still use their
existing owners. A text reader is not acceptance of those unfinished paths.

Status: source/backend/APK verification pending. Physical C67 NOT_RUN.
