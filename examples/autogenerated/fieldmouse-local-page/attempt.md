# Run a local page through Fieldmouse and IB

The host command takes one explicitly selected local HTML file. The IB adapter
extracts a classic inline script and eligible element IDs. Fieldmouse returns
the final text writes as `Either Text (List (Text, Text))`. IB applies the
writes to a derived document and projects it through the same information
extractor as the native reader.

The HTML source is an input. The command outputs the rendered reading projection
only after the full page is accepted. A failed script or document admission
exits nonzero and produces no reading projection. The only file effect is
reading the command argument. Fieldmouse receives element IDs and script text.

The first profile covers synchronous text writes during page loading. The demo
includes a literal string that looks like HTML to check that a text write
cannot create a link. The existing static extraction path provides the control.

The local HTML can be a flow-content fragment or an explicit HTML document with
a body. A text target must have a unique simple ID, contain only text, and
precede the inline script in source order. The adapter accepts one classic
inline script, bounded input, and a structural HTML subset. Fieldmouse writes
affect the derived reading projection.

## Preformatted text

The reader now keeps one text block per physical line of a nonblank `<pre>`.
Spaces, tabs and blank rows between lines survive, and `<br>` starts a new
line. Each line consumes the existing item and width budgets. HTML references
are decoded once per text token, so an assignment containing `&lt;` stays
literal. The existing paragraph rules still collapse ordinary whitespace.

The chart regression in `verify.grease` checks both a static fallback and a
script that replaces the text of the same `<pre>`. It compares the bytes of
the original input after both runs. It also covers a paragraph boundary
before a preformatted block and text split across inline spans.

## Host acceptance

The host change was replayed on IB main at
`af25fcce43dd6be722565aa7bcdb76c5482321c6`. It uses the existing entity
decoder from native-reader work (`0ab08af45ebaac4f384bfd95d2f0aa0f3ca9cc15`)
at the HTML text boundary. `InformationSmoke` covers decoding exactly once
and preserving literal references in plain text. The paired Fieldmouse
source is `a6c365737465af71c6a9923898895ba8806e11a9`.

`build.grease` takes the absolute IB checkout, Fieldmouse checkout, Idriç
executable, and fresh build directory. Use the compiler's matching standard
library prefix and Chez runtime. `verify.grease` takes the absolute built
`ib-local-html` executable, `status.html` fixture, and fresh evidence directory.
The default host command reads the original static projection. Passing
`--fieldmouse` explicitly selects the Fieldmouse projection for that file.

The paired sources compiled and ran on a Linux host with Idriç
`2bce7677f513d711875e978bd6f5ad28b9e54d58`, Chez 10.4.1, and Grease
`5651cf97a1b5042f24f14112a7ade9a1518eb0bc`. The observer compared both
display projections, checked literal angle brackets and ampersands, and
compared the selected file bytes with the fixture. It verified the unrelated
paragraph and comment handling and required refusal for an external script, a
later element, and a missing target after a valid update.

`.github/workflows/fieldmouse-local-html.yml` builds the same host command
and checks the exact IB pull-request head and pinned Fieldmouse dependency.

## Execution boundary

Compile the command with the owning Idriç host compiler and with the Fieldmouse
and IB modules from the paired source revisions. Android document selection,
DEX/ART, signed packaging, and physical-device execution are separate checks.
