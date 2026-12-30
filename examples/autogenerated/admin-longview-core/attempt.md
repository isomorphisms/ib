# Program attempt: `admin-longview-core`

## Integration with the reader

For #182, `safe_read_method : Text → Bool` distinguishes HTTP reads from
possible writes. The native interceptor must durably record each observed
possible write before returning control to the original renderer. A renderer
reopened with unresolved writes gets reads only. No automatic replacement
is permitted for such a renderer, including after Activity replacement.
The journal identifies each opaque operation by task and sequence. No URL,
form field, cookie, or response body crosses this boundary. A page commit
cannot settle a pending operation. The Android interceptor covers only
requests that WebView delivers to that callback.

## Purpose

Connect one real protected administrative task to the maintained checked
Idriç Android application. This is the semantic portion of
`SUN IB-ADMIN-LONGVIEW-E2E-01`, based on IB
`9f468f9b6dfba8f3895f4ab5cd7a316dc08c562e`.

## Intended behavior

The existing `IB.LongViewTask` remains the task owner and
`ib-long-view-task-v1` remains its ordinary durable representation.
`IB.LongViewNative` validates that representation, dispatches the existing
transitions and exposes bounded text/integer projections to the native
platform adapter. It does not add a browser, store, authentication provider,
renderer, or parallel task record.

## Type-system sketch

### Values and domains

- Existing durable task, tab, navigation, host and renderer identities.
- Validated HTTP(S) neutral origins with no path, query, fragment or user-info.
- Existing lifecycle, session, form, heap and reconstruction outcomes.
- Bounded, canonical ordinary-state records and positive generations.
- Renderer observations bound to every current identity and generation.

### Types and signatures

`start_record(task, tab, navigation, host, requested_address) → Text`
creates an existing protected task and serializes only its neutral origin.
`open_record(record, host) → Text` restores the checked task in the supplied
host. `attach_record(record, renderer) → Text` attaches a new renderer to that
task. `observe_record(record, kind, identities, generations) → Text` admits
only a current renderer-loss or page-commit observation.
`field(record, field_number) → Text` and
`counter(record, counter_number) → Int32` project the validated record.

Empty text and negative counter results represent refusal at the platform
boundary; they never authorize replacement of an existing valid record.
Internally, parsing and transition dispatch retain the existing semantic types.

### Actions and effects

The codec, transitions and projections are pure. The test program prints named
assertion results. Filesystem synchronization, Android callbacks and actual
renderer operations belong to the separate platform adapter.

### Laws, invariants, and errors

- Restore and renderer replacement preserve task/tab/navigation identities.
- New hosts advance host generation; same-host reopen advances only Activity
  generation. Replacement attachment advances renderer generation.
- Callback admission checks task/tab/navigation/host/renderer identity and all
  three generations, refusing stale or unrelated observations.
- A page commit does not prove an actionable control or authentication.
- This first slice supports no authorization-adapter payload, persisted form
  value, authenticated-session claim, or persisted JavaScript-heap claim.
- Origin-only restart never replays a state-changing form or one-time value.
- Missing, repeated, unknown, corrupt, noncanonical or oversized fields are
  refused. A refused record remains refused rather than being replaced by a
  fresh task under its old identity.

### Runtime and backend boundary

The native boundary is the existing checked Idriç/DEX framework export path.
Text and Int32 are transport representations, not a replacement task model.
Host/Chez checks provide semantic diagnostics; only pinned direct DEX and ART
execution can establish Android behavior. No Java/Gradle or generated-C
fallback is selected.

## Idriç attempt

Source: `AdminLongViewCoreChecks.idric`, exercising
`src/IB/LongViewNative.idric` and the retained task/lifecycle owners.

The neutral-address validator is recovered from IB
`f2b3ea861ef960bc79fe59406131abbff0c628d2`; lifecycle dispatch is recovered from
`41d4cae9c15e42d3b0b4ed4ed957ba86a7ac396a`.

Exact frontend: `740bbf2b1d9e811fd00c719c3473eede17ceea3b`.
Exact checked DEX backend: `1f9c30aeb7cc719075ed470b6135c4cc8ce194ca`.
Both were recovered from the native reader's pinned compiler artifacts.
The differently pinned local compiler was not used.

The reproducible host entry point is `verify.grease` with absolute repository,
frontend and fresh evidence directory arguments. `verify-dex.grease` takes
absolute repository, frontend, backend, pinned baksmali JAR and fresh evidence
directory arguments. Neither script downloads or substitutes a compiler.

The additional cases cover ordinary tab durability and method classification.
The checked wrong-host, stale-renderer and false-session mutations must each
fail their own assertion. No alternate compiler or implementation is used.

## Reopening an existing task

The reader build invokes `verify-restart.grease` with the repository, Idriç
frontend, ICK executable and a fresh evidence directory. It saves a checked
task at host generation 8 and Activity generation 10 through the production
native store. Each writer exits before a new process discovers the selected
task, tab and navigation. The checked transitions consume those reopened bytes.
Recreating the Activity keeps host 8 and advances the Activity to 11. Replacing
the host advances both counters to 9 and 12. A third read checks the current
renderer and rejects the previous renderer's commit. Two controls skip the
Activity checkpoint or reset the stored host generation to 1.

These host processes exercise disk persistence. The host identities supplied
to the checked lifecycle are synthetic. On API 29 and 34, `observe-restart.grease`
extracts the DEX files from the signed reader APK and compares them with the
compiler outputs. A separate ART observer feeds the three disk checkpoints to
the packaged Idriç entry points. Both transitions must reproduce the next
checkpoint byte for byte. The current renderer must succeed before and after
the host change, and the old callback must fail after the change.

The installed application test in `admin-longview-fixture` checks actual
process and Activity replacement separately. The ART observer cannot
establish Android process death.

## Idriç language work exposed

First blocking capability: none observed in the host compiler or checked DEX
generation of this consumer. Android runtime acceptance remains separate.

Smallest plausible language change: none proposed before an actual failure.

Acceptance test for that change: the unchanged codec and callback-refusal
consumer must compile and execute through the pinned backend.

## Evidence boundary

No live Google/YouTube, authenticated-session, Android installation, physical
C67 or performance claim follows from these semantic checks.
