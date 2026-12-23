# Persistent storage model

The canonical format should be boring, inspectable, append-friendly, and independent of a specific renderer or model.

## Identity and state classes

Do not use one URL string as the identity of everything around it.

- **Resource** — a browser-owned record carrying requested and resolved URLs and any asserted canonical URL.
- **Tab** — a durable navigation thread or browsing intention.
- **Event** — an append-only visit, search, duplicate-tab action, selection, correction, or other occurrence with a stable id.
- **Task/investigation** — a goal spanning roots, tabs, resources, candidates, actions, and unfinished work.
- **Explicit assertion** — a user-authored membership, removal, active-set choice, or other authoritative decision.
- **Model proposal** — an untrusted, versioned observation with source provenance.
- **Materialized view** — a rebuildable category directory, index, embedding generation, extracted view, ranking, or summary.

Representations and content hashes have identities separate from resources. One resource may change over time, and unrelated resources may contain equal bytes. Compatible representations may be shared while retaining distinct resource, tab, event, referrer, task, and user-action records.

## Directory sketch

```text
state/
  resources/
    <resource-id>/
      resource.txt
      representations/
  tabs/
    <tab-id>/
      tab.txt
      history.log
      view.txt
  events/
    browser.log
  tasks/
    <task-id>/
      task.txt
      roots
      resource-edges
      frontier
  assertions/
    organization.log
  proposals/
    <proposal-id>.txt
  decisions/
    inference.log
  snapshots/
    <content-hash>/...
  indexes/
    ...
```

This is a conceptual separation, not a frozen on-disk grammar. The first narrow
task implementation now writes protected long-view `task.txt`, `tab.txt`, and
`history.log` records. General task roots/frontiers, categories, proposals, and
assertions are not thereby claimed as implemented.

## Stable event identity

Every visit, search, opening, duplicate-tab action, correction, and explicit decision needs an identity stable across import, merge, restart, and sync. List position or a normalized input order is useful presentation metadata but is not a durable source reference.

An event records its kind and available context rather than flattening every repeated URL into an undifferentiated revisit. Reload, redirect, restored session, deliberate duplicate, background open, and imported duplicate may all remain distinct.

## Tab manifest and history

One small manifest per tab is preferable to one enormous renderer session file. A person should be able to inspect it with ordinary text tools.

Example:

```text
id 01T...
created 2026-08-22T14:00:00-04:00
last_visited 2026-08-22T14:20:00-04:00
state sleeping
current_event 01E...
priority normal
renderer auto
```

Fields that can be derived should generally stay out of the canonical manifest. History is append-oriented and references stable events; it exists independently of a renderer's private session database.

## Tasks and link graphs

A task persists the user's intention and unfinished frontier even when every associated renderer and response cache has disappeared. Roots and edges refer to stable tab, event, and resource identities. Several parent edges may point to one reusable resource without losing their individual context, order, or retention claims.

Fetched bodies, extracted views, rankings, and summaries are not the task itself. See `docs/personal-workbench.md` and `docs/prefetch-and-reading.md`.

For fragment-level reading graphs, multiply indexed link tables, materialized strands, and the ordinary-file Android path, see `docs/fragment-link-table.md`. The durable graph may remain simple while rebuildable source-, destination-, type-, and strand-oriented indexes duplicate relationships deliberately to make hot traversals sequential or RAM-addressable.

## Snapshots and representations

Large content belongs separately from small metadata. A resource or event can refer to zero or more stored representations:

- response body and headers;
- extracted structured information;
- readable text;
- WARC record;
- screenshot or thumbnail;
- renderer-specific recovery cache.

Immutable or content-addressed representations permit safe reuse. Reuse must respect authentication, cookies, request headers, `Vary`, and other security or representation boundaries. Requested URLs, redirects, fragments, and source edges remain evidence even when bytes are shared.

## Assertions, proposals, and decisions

User-authored organization and corrections are durable browser-owned metadata. They are not disposable merely because a filesystem category view can be rebuilt.

Model outputs are stored separately as append-only proposals or observations. Acceptance, rejection, aggregation, supersession, and rollback are appended decisions. A materialized result cites the proposal or proposals and the validator/reducer version that produced it. A reducer may emit a decision; it never manufactures an assertion in the user's name.

The normative direction is:

```text
immutable source observations -> untrusted proposals -> validated decisions --+
canonical browser events -----------------------------------------------------+-> views
authoritative user assertions and corrections -------------------------------+
```

A malformed or malicious model output cannot change canonical history, source files, explicit assertions, or secret storage. See `docs/inference-and-learning.md`.

## Derived artifacts

An index or derived artifact should be reconstructible from canonical records and durable decisions whenever practical.

Examples include:

- recency, domain, and revisit signals;
- category filesystem projections and reverse membership;
- vector-index generations;
- extracted information views;
- page summaries and task-specific syntheses;
- renderer recovery material.

Versioned summaries retain immutable source hashes, source spans, generator identity, time, completeness, and staleness. A new summary appends or supersedes; it does not overwrite its source or silently replace the previous version.

For tens of thousands of known resources, the first index may remain intentionally simple. SQLite or a custom backend can be introduced without changing canonical identity.

## Credentials and secrets

Passwords, session cookies, authentication tokens, private form fields, and other secrets must not leak into ordinary plaintext manifests, model prompts, public fixtures, or Git history.

The core defines a separate secret/session boundary. Persistent browser records may reference protected state without embedding it. Local inference receives only explicitly selected corpus material; it does not gain secret storage merely by running on the same machine.

## Cache deletion

### Native Android search

IB records the requested ICU page in the private response Arena. Longview
uses that receipt to recover the read after a process restart. A failed
search can therefore retain its requested parent page. The subsequent
rendered DOM and speculative destinations use a separate, locked
`discovery-v1` directory. Only a destination selected by the Idriç
readability check and the matching DOM are promoted. The original ICU
frame is replayed locally through the same publisher, with no second HTTP
request. Unselected candidates have no durable receipt. Each search can
stage one DOM up to 2 MiB and at most eight 256 KiB candidates. Cleanup
runs on completion and at the next search after process death.

The initial 4 MiB reservation applies to the file. Each individual ICU
body still has a separate 4 MiB bound. An exclusive appendfat writer
checks available space on the backing volume, preserving an 8 MiB floor
and 64 KiB for metadata. The writer zero-fills additional file capacity
in 256 KiB increments. Existing offsets never move. After interruption,
the next writer observes the actual file length and the old or new
committed prefix in `.used`. A committed range without a receipt can
occupy space after a crash. IB never presents it as a completed read.
Out-of-space refusal before a claim leaves the request eligible for
explicit retry.

The canonical host checks run `tests/test_search_stage.c` with injected
low-space observations and process deaths during extension, before and
after append, after commit and after receipt publication. The counters
measure the search staging and storage layers. Actual Android permission,
network, UI timing and page classification have their own tests.

### Retention

Cache pathname, cold temperature and unavailable removable media never
authorize deletion. Response bytes acquired by prefetch are acquired
information until their source has been retained separately; they cannot be
silently reacquired as the recovery plan. `IB.Storage.clearance_decision`
preserves canonical data, acquired information, accepted decisions,
last-complete results and unknown retention. It permits only an explicitly
requested derived-projection clearance with complete observed offline-rebuild
evidence tied to retained inputs, decision and generator revisions and matching
output digests. The evidence consumer remains separate from the actual
filesystem operation; the new source policy does not implement an eviction
service or authorize deletion of real user data.

It must not remove tabs, stable history events, task roots and frontiers, explicit assertions and corrections, proposal decisions, accepted category definitions, material deliberately promoted to the reading corpus, or the accepted or last-complete summary record required to resume a retained task. Missing presentation artifacts may be rebuilt without rerunning a model in a way that loses human decisions.

## Sync

Sync operates on browser-owned identities, events, tasks, assertions, proposals, decisions, and selected snapshots rather than a renderer profile directory. Multiple frontends or machines may share the durable corpus while maintaining separate live renderers and caches.
