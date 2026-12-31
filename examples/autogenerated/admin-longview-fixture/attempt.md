# Deterministic protected-admin fixture

This is the simulated remote application for `IB-ADMIN-LONGVIEW-E2E-01`.
It exercises the actual native IB protected renderer. It is not an alternate
browser, a provider authorization adapter, or Google/YouTube acceptance.

## Types and effects

`AdminFixture.idric` defines the fixture's remote state: verification,
accepted usable-control actions, one-time-result deliveries, and ambiguous
remote operations. Requests are a closed set of fixture actions. Their
result is either refusal, a confirmed ordinary action, one synthetic result,
or an intentionally incomplete response. The pure transition function does
not claim to execute network IO or to model IB's task state.

Required operations are `step : Action -> State -> (State, Outcome)` and
`checks : Bool`. A fresh server starts unverified with all counts zero.
Read-only navigation never increments a remote-operation count. One-time
delivery happens at most once; every attempted mutation is counted so a
replayed request cannot disappear behind idempotence. A simulated ambiguous
operation increments its effect counter before truncating the response.

The desired Idriç semantic contract is separate from socket operations.
`server.c` is the narrow test-only POSIX socket/file/process adapter, built
through the explicitly supplied qualified ICK executable. It uses no Python,
Node, Java application source, or product network code. JavaScript in the
HTML and `ready.js` is the requested external web-application input; it is
not an IB implementation fallback.

## Endpoints and observations

`/` serves the admin page; `/ready.js` becomes available after a bounded
delay. Four irrelevant 256 KiB asset responses run independently, so they
cannot serialize the useful control behind their delays. The fixture
requires an actual action on `confirm-control`, confirmed by the independent
server's `usable_actions` counter. A ready-state string cannot satisfy it.

`/verify` provides a mock verification step; its explicit button sends a
POST to `/verification-complete`, setting a fixture-only HttpOnly cookie.
This is synthetic remote state, not evidence of real authentication.
`/action` returns a fresh synthetic one-time value exactly once.
`/ambiguous` commits one synthetic effect and closes an intentionally short
response; the application must report uncertainty and must not resubmit it
on renderer or host recovery. `/fake-interactive` has a claimed interactive
marker and an unusable control. `/partial` closes a short main response.

`/counts` returns only fixed names and decimal counters. No response body,
cookie, URL query, one-time value, or user data is logged by the server.
The independent observer must not save a screenshot while the one-time
value is present. After checking it without emitting its bytes, erase it
from the DOM before any screenshot or log collection.

The HTTP diagnostic controls are separate from those remote actions.
`/mainframe-503` returns an actual 503 HTML response with the fixed
`mainframe-http-error` marker. `/subresource-404` returns 200 HTML with the
`subresource-control` marker and requests `/missing-asset-404.css`, which returns
404. `/http-error-counts` exposes only `mainframe_503`, `subresource_page`, and
`subresource_404` counts of fully written responses. These routes leave the
original `/counts` schema and values unchanged, including `parent_served_bytes`; that original
byte counter excludes all new HTTP diagnostic responses. No verification,
usable action, one-time delivery, or ambiguous-operation count is changed.

## Invocation and evidence boundary

The integrated observer continues the held ICU lane on its verified emulator
before adbd relinquishes privileged readback. The optional server gate holds
each slow response while the ordinary protected page submits its change.
Host input is an empty evidence directory. Android adds the same candidate,
existing public fixture data, the verified emulator and the selected task.
Output requires a server-observed request and effect count of one, a
truncated reply, a task-bound journal event, visible IB uncertainty after
renderer and host death, and a read-only manual resume. The output is refused
if the renderer cannot be attributed to this Activity or the server receives
a second submission. This is synthetic verification only.

The installed recovery check then uses the protected Resume button on the
same task after successive force-stops. IB advances the saved host generation
on open. The observer only reads the private task files. At host 8 it starts
another Activity in the same process, then force-stops and reopens IB at host
9. Android must report a new foreground Activity token for each replacement.
Only the Activity change at host 8 may retain the PID and persisted host
identity. The task, tab, navigation, two journal events and single server
effect must survive. The fixture counts every page request separately.
The observer's `--controls` mode tests the evidence checks without Android.

With that change still unresolved, the installed observer opens a second
protected page on the same origin. It requires the 200 main page from
`/subresource-404`, a fresh tab, task, navigation and empty action journal,
and a separate review button identifying the original task. It disconnects
the fixture and restarts IB with the second task selected. Tapping Review
must restore the original warning offline without a WebView. After reconnect,
only an explicit Resume may reload the origin. The observer checks the tab
histories and unchanged reader visits against disk, and requires the server
to count one submission attempt and one effect throughout.

From any directory, supply absolute paths:

`grease verify-server.grease IB QUALIFIED_ICK NEW_EVIDENCE`

This compiles and exercises the actual HTTP fixture, including the denied
pre-verification action, single result delivery, ambiguous committed effect,
read-only reload, and empty state on a separate fresh process. A passing
host server test is fixture evidence only. The separate independent Android
observer must exercise the installed IB controls and WebView and bind its
receipt to source, APK, signer, version, SDK, ABI, and WebView identity.
For the lost reply, the host test opens the production browser journal before
dispatch, sends a synthetic POST with curl and checks independent cold
reopens. The journal must refuse the original endpoint and any different
write. The store driver checks a failed publication, a successful switch to
B, and rediscovery of A from disk in a new process with B selected. It
rejects mismatched bytes and a wrong tab before selecting A. It compares
both history files and requires one submission attempt and one effect after
return and reload. These host checks use opaque records. The checked codec
and the disconnected Android application have separate tests.

The independent observer is maintained in `isomorphisms/ai-ci/android-admin`.
It drives actual pointer events, injects the actual synthetic result into the
native numeric timing callback, checks stale callbacks, terminates the renderer,
recreates the Activity and observes host/update recovery. It records ordinary
identities and generations, not the result. Installed Android assertions,
the public-page ladder and physical C67 acceptance remain NOT_RUN until exact
target receipts exist. No real credentials or live-provider writes are used.

## Remaining language boundary

The fixture model requires only current Idriç algebraic data, records,
natural-number counting, pairs, and equality. The missing runtime facility
for an Idriç-only HTTP adapter would be qualified nonblocking socket and
bounded response IO; no such facility is assumed here. The declared native
test transport does not qualify an Idriç network implementation.
