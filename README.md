# ib

An experimental personal browser and task-workbench substrate built around durable browsing state rather than renderer-owned tabs.

IB's immediate target is one person's real browsing corpus and workflows, not general-purpose web compatibility. It optimizes the task behind navigation: learning a documentation set, recovering a fact, finding and sharing an image, comparing delivered prices, or resuming an investigation after the live browser processes are gone.

The substrate supports multiple frontends over the same browser-owned state. A conventional page surface, a small phone frontend, a text-and-action workbench, and developer inspectors may coexist. Renderers, acquisition adapters, extractors, and models remain replaceable; none owns tabs, history, tasks, or accepted organization.

The browser core owns resource, tab, event, and task identity; sleeping and waking; snapshots; organization; indexes; inference acceptance; and renderer selection. Only roughly 3–10 renderer working sets should normally be resident even when the known corpus reaches 10,000 resources.

Low-memory behavior has a harder exception: an active authenticated transaction may be protected from ordinary sleeping or eviction. Opening another tab or app to retrieve information must not silently destroy the login/session or in-progress form state. See `docs/architecture.md` and #59.

The first integrated protected long-view path now gives that work a durable
task/tab/navigation identity across renderer and host-process loss.  It restores
only a neutral URL through the existing WebView profile and reports session,
heap, form, and reconstruction outcomes separately.  See
`docs/long-view-protected-tasks.md`.

## Design notes

- `docs/architecture.md` — ownership and replaceable-service boundaries
- `docs/source-byte-decoding.md` — source-bound HTML decoding without changing admission
- `docs/personal-workbench.md` — personal scope, task frontend, user stories, and latency targets
- `docs/prefetch-and-reading.md` — durable investigation frontiers, disposable fetches, and `~/reading`
- `docs/tab-categorization.md` — overlapping personal categories and adaptive refinement
- `docs/inference-and-learning.md` — local-model proposals, validation, ensembles, and correction events
- `docs/storage-model.md` — identity levels and canonical, proposed, and derived state
- `docs/long-view-protected-tasks.md` — durable authenticated task reconstruction
- `docs/developer-workbench.md` — fixture and memory-pressure harness
- `docs/android-quick-settings-bindings.md` — reusable Android tile declarations for IB/Pensieve; no tile purpose selected

## Implementation languages

IB is implemented in **Idriç**. Browser-owned state, policy, and invariants belong in `.idric` source under `src/`.

**Grease** is the shell and operating-system language for orchestration. HTTP fetching, temporary directories, file movement, invoking compilers or parsers, cache maintenance, and low-priority model batch passes belong in `.grease` programs rather than being reimplemented as Idriç application logic.

Python and Ithon are not IB implementation layers. A disposable comparison may exist outside the runtime, but the browser core, storage and index policy, inspector model, and phone-facing application logic must not depend on them.

Android or other native code is a narrow platform boundary for facilities Idriç and Grease cannot yet reach directly: NativeActivity, EGL, renderers, kernel-enforced filesystem operations, clipboard and share handoff, and similar FFI edges. Those adapters do not own browser state.

`android-prepaint/` is a deliberately small phone-visible harness for the Idriç
information prepaint. It uses native Android views rather than `WebView`, applies
a fixed dark presentation to extracted text, preserves fetched image colors, and
replaces partial projections with later complete revisions.

`android-material-reader/` now holds the application resources for a native
Material 3 reading qualification. Checked Idriç constructs the Activity and
framework views through the reusable direct-DEX backend; the screen reads a
pinned IB-owned document and offers an explicit source chooser. It remains a
source-snapshot qualification, with live retained-source/store wiring and
physical acceptance tracked separately. See its README and the native view
qualification receipts.

The current Idriç core covers ordered history values, rebuildable indexes,
storage classification and read policy, the renderer-independent inspector
model, and the first protected long-view task transitions. Scientific-media
work adds HTML-first arXiv harvesting, ordered image downloads, caption and
alternate-text naming, PDF fallback, and a low-priority second naming pass.
General task/frontier, category, and generic inference records documented above
remain design boundaries rather than claims of completed implementation.
