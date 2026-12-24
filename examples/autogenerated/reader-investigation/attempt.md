# Continuing a delayed ICU read

A worker has a work identity and one immutable result identity. A fresh
private Binder instance identifies each execution attempt. An Activity
generation identifies only the presentation. The Binder adapter cannot
attest a remote process start time, so it must never invent a process tuple
or signal a PID. It reports loss only when its own ingress has been revoked.

The checked projection reconstructs a WorkerTask for a bounded observation
from durable identities, a checked navigation address, attempt count and
phase. Given authority and whether that exclusive attempt has finished,
recovery_for determines whether the reader may issue another read. A sealed
result is read back locally. A protected operation is outside this GET
admission path and requires manual verification after an uncertain outcome.

## Recovery and cancellation

The reader supports one unfinished observation. The private IBWORK1 record
in files/arena/investigation carries the task, result, address, source
generation, attempt count, attempt identity and phase. The separate
last-source record remains readable while the next request is waiting.
Authority loss revokes ingress. Restoring authority permits at most one
fresh attempt after the original GET. Waiting does not consume an attempt.
An abandoned Arena claim without a receipt requires manual attention.

Publication and cancellation share a lock. Cancellation recorded before
publication prevents a late completion from creating a receipt. If the
receipt already exists, its bytes stay immutable. The reader rechecks the
source through the Arena and the descriptor before it can appear in history.
An acknowledged occurrence survives a lost reply without a second visit.

## Reproduction

Run `grease verify.grease IB FRONTEND APPENDFAT QUALIFIED_ICK NEW_EVIDENCE`
in this directory with absolute paths and an unused output directory.
The canonical reader preflight invokes the same command. The host driver
uses the Idriç decisions exported to DEX, real file descriptors and Arena
appends. A barrier holds the response during replacement and cancellation.
The replacement request must reach the occupied worker before release.
The driver kills host processes before delivery and after the receipt,
checks the reopened bytes and counts eight receipts over all scenarios.
One scenario loses authority before the first GET. It must preserve the
waiting task across a refused second plan and issue exactly one GET on
recovery. The Sources form checks the same address before planning and
keeps it editable while authorization is missing. A host projection of
`ordinary.html` checks the title and sentence using synthetic evidence
and unit character widths. Android visibility is checked separately.
Three compiled controls remove the Activity comparison, worker wait and
publication lock in turn. Each must trip its designated assertion.

The host exercises synthetic worker and authority loss. The separate
held-investigation observer drives the installed APK through the pinned
Android lifecycle test and the protected HTTP fixture. Only that run can
establish Binder, Shizuku and WebView behavior on Android. C67 qualification
requires separate physical evidence.
