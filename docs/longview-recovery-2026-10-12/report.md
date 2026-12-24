# Historical C67 investigation, October 2026

The Java Activity at `d05807236c2a8891195d057405a0bd4050313a2b`
saved an origin for restart. Two pages on the same server therefore
produced the same destination. Opening that origin could never prove
that the user returned to the page they had been reading. The Activity
had no path to recover its old scroll position, DOM or arbitrary form
fields. Shizuku was outside that version's recovery path.

The label `page-not-confirmed` persisted after a visible commit. Only
the user's session confirmation changed it. The replacement-renderer
availability label was unconditional. Neither label establishes that
authentication survived. The observations do not identify the cause of
the previous process exit.

For each [controlled trial](reproduction.md), keep the intended page,
the actual destination, a visible page-specific sentence, session state
and a working interaction as separate observations. The [trial table](trials.tsv)
contains 20 unexecuted cases per phone. It is historical. Collect new
evidence against the exact installed version on each device.

The current native reader's retained HTTP sources and protected live
pages have different recovery rules. Do not apply this old diagnosis to
the current reader or store private destinations in ordinary records.
