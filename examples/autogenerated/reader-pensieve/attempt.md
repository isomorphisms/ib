# Retained History through Pensieve

## Search after branching or pruning

The 128-slot cursor keeps its ordered Back and Forward path. A second view of
History searches a private, append-only sequence of presentations. The source
owner remains the same Arena. The visit ordinal, source identifier and
generation distinguish rows even when their addresses or titles coincide.

* `visit_fields : Text → Text → Text → Text` projects a bounded title,
  neutral origin and excerpt from an admitted ordinary document. There is
  no input from the protected browser, denied reads or speculative targets.
* `archived_label : Text → Either Text Text` projects a single checked
  occurrence through Pensieve. It makes no assertion about comprehension.
* `select_archived_source : Text → Text → Text → Either Text BrowserHistory`
  checks the displayed cursor revision, current revision and immutable
  occurrence. A selection already on the path moves its cursor. Reopening
  an abandoned visit branches from the current position.
* The JNI adapter appends checked records after presentation. Its worker
  scans the private log in reverse and returns bounded pages. The current
  Activity, job identity and row parent must still match before any action.
  A displayed label never supplies the source identity. The normal retained
  open rechecks the selected generation through the source owner.

## Navigation path

The reader acknowledges a source only after presenting it. Each checked
`IBH1` occurrence therefore supplies an observed exposure of its source
identity and generation. It provides no evidence of a save, a human
decision, a live session or a pending acquisition.

The adapter maps a `RetainedSource` to a Pensieve `SourceReference` and
projects a single source row through `project_home`. Each occurrence owns
its place in navigation, even when multiple occurrences have identical
source references. A single Home ranking of the entire history would merge
repeat visits and drop rows past the Home budget. History retains its own
128 occurrence bound. Only identity and generation are available in IBH1.

`select_projected_source : Text → Text → Int32 → Either Text BrowserHistory`
requires the displayed revision, the current revision and the clicked
position. Selection must preserve order, check the source open through
Pensieve and leave the history unchanged except for the cursor. Missing
occurrences, corrupt records and changed revisions refuse. The native
boundary must also reject a detached button or a previous Activity. Arena
still verifies the actual bytes after the selected reference is handed off.

The host test exercises the same pure adapter used by the direct DEX reader.
UI dispatch and byte readback require the separate installed Android check.

## Host checks

Copy `HistoryRows.idric` alongside the reader's `src/IB` directory in a clean
build tree. The pinned `idric-dex --cg chez HistoryRows.idric -o history`
and its executable passed repeated-source, revision, empty and 128-entry
checks. The ai-ci WorkbenchAcceptance host test passed and the revision
guard bypass failed at the stale projection assertion. Both observers
emitted direct DEX. The reader workbench object compiled with the pinned
ICK and NDK for arm64-v8a, armeabi-v7a and x86_64. All three libraries
linked with the reader's current-Activity guard and were packaged into
the signed reader. ART and physical C67 were not run here.
