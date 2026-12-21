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

## Host acceptance

The IB base was `9f468f9b6dfba8f3895f4ab5cd7a316dc08c562e`. The paired
Fieldmouse source was `f09b5ce401b7002c431c17f32107aac75e9a8264` on base
`1b18318de1a69991d080df4ea9625a21da9b1cd7`.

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

## Execution boundary

Compile the command with the owning Idriç host compiler and with the Fieldmouse
and IB modules from the paired source revisions. Android document selection,
DEX/ART, signed packaging, and physical-device execution are separate checks.
