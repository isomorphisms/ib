# Reuse advances for normal line breaks

Given a decoded block, a nonnegative width per code point and the chosen wrap
mode, the additive solver can retain the winning source cuts with cumulative
widths. A plan with a line wider than the viewport must still trigger the
existing emergency ASCII pass. A malformed break list must still fail.

The internal cost ordering is polymorphic in what the plan retains. A general
measurement callback retains lines. An additive provider retains measured
cuts. The latter needs the width through the previous cut, the visible width
through the selected cut, and the cost of a visible discretionary hyphen.
Only selected cuts need text. Source offsets identify code points, including
spaces and hidden controls absent from the displayed line.

The checked Idriç solver stays pure. Android supplies individual advances and
still measures each shaped whole line against the viewport. Host comparison
uses the general solver and the original emergency decision as independent
references. Test both the host Chez build and the direct DEX reader separately.

## Checked host replay

I compared IB `6c0f4cf142336b5fb360674945aeeedf78bbf726` with this change
using Idriç `2bce7677f513d711875e978bd6f5ad28b9e54d58` and Chez. For each
revision, copy `AdvanceReplay.idric` into a clean copy of `src`, compile that
entry with `--source-dir src -o AdvanceReplay` and run it with `greedy` and
`squared` separately. The input is synthetic, one paragraph of ASCII in
1,818 bytes of HTML. At 40 columns and one unit per code point, both revisions
produced 46 lines in both modes. The program checks source text and full
selection copy. Comparing stdout byte for byte per mode also checked the
displayed text and serialized selection coordinates.

In separate temporary copies of the compiler's `AdvanceReplay.ss` I counted
entries into the two generated procedures below, starting at zero before
main and printing totals to stderr after main. I ran those copies with Chez
`--program` and compared their stdout with each original executable.

| Generated procedure | Mode | Before | After |
| --- | --- | ---: | ---: |
| `AdvanceReplay-advance` | Greedy | 3,578 | 1,812 |
| `AdvanceReplay-advance` | Squared | 3,578 | 1,812 |
| `IBC-45ReflowC-45Source-line_from_suffix` | Greedy | 138 | 138 |
| `IBC-45ReflowC-45Source-line_from_suffix` | Squared | 2,960 | 138 |

The remaining 1,812 calls cover 1,811 source characters and one possible
hyphen. The line counts include checking the selection and copying it. These
counts measure host work only. They cannot establish latency on a phone.

`SourceReflowSmoke` passed 1,296 comparisons across nine sources, six modes,
eight widths and three advance providers, plus emergency wrapping and refusal
cases. Replacing `selected.through_width` with `selected.visible_width` in
`selected_fit` made the suite fail with status 1. `HtmlAnchorSmoke` and the
Idriç public vocabulary check also passed on the host source set.
