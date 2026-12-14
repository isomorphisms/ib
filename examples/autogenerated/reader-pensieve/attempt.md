# Retained History through Pensieve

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
