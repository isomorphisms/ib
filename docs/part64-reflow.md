# Reading Hypergeometric Harmonics in IB

The public [Part 64 page](http://www.wlym.com/antidummies/part64.html) returned
50,903 bytes of HTML over HTTP. The response supplied no charset. The original
document head declares ISO-8859-1. On the same input the earlier reader at
`2723ff7` returned `unsupported-charset`.

## Changes

* When the HTTP charset is missing, accept one unambiguous supported legacy
  declaration in a complete head within the first 1,024 bytes. Keep the HTTP
  receipt unchanged. A supplied HTTP charset still takes precedence.
* Preserve explicit breaks, including adjacent breaks, through the source
  projection. Soft wraps remain display-only. Decode the named half fraction.
* If shaping makes a line wider than the viewport, replan the affected block
  from its original text with a smaller budget. Measure again after each of
  at most three retries. Refuse a run that still cannot fit.
* Move fresh static HTTP layout to the worker and check the viewport again
  before presentation. A new Read can supersede automatic restoration. Its
  checkpoint must succeed before the earlier work is retired. A delayed
  restore cannot overwrite an address being edited in Sources.

## Replay

The publisher's HTML is excluded. Capture the exact HTTP response body and
the corresponding HTTP/1.1 header block separately. The body must hash to
`f52e1079c06b1442f338ad1098e32a800063d777c511a156e0dbbc102f2e85a8`.
The original header block used lowercase field names, CRLF line endings,
`content-length: 50903` and `content-type: text/html`. No content or transfer
encoding was present. The replay fails closed on a changed capture.

Run `grease tests/part64.grease IB FRONTEND APPENDFAT QUALIFIED_ICK HEADERS BODY NEW_OUTPUT`
with absolute paths. Use the checked Idriç frontend, AppendFAT
`05a0cb7246c5a9f46abfbe92925812e7b607f454` and the qualified host ICK compiler.
The first process publishes the captured body through IB's real frame and
Arena ingress. A new process rejects stale source and navigation generations,
reopens the retained file descriptor and checks every byte.

`LegacyPageReplay` reads the resulting observations and one-byte ASCII carrier.
Both Greedy and Squared must preserve all 70 hard breaks and 24 pending figure
references, copy the full source and produce identical narrow coordinates after
32 → 72 → 32 columns. An independent HTML text extraction with the same pending
image labels produced 44,352 Unicode code points, UTF-8 SHA-256
`69a10d98dc155ca6efcecee049c62cf0cb6041ca9b44b421438008ca2b3aad2c`.

For the proportional check, the host supplied Roboto Regular at 36 pixels,
with advances and pair adjustments in 1/64 pixel units. Full shaped strings
were then independently measured at 560, 640, 744, 1,360 and 560 available
pixels. Greedy originally produced a 744.453125-pixel line at 744 pixels.
After the repair the widest line there measured 743.546875 pixels. Neither
mode overflowed in any of the ten projections. `HtmlAnchorSmoke` includes
a small font-independent regression for the same discrepancy.

## Android checks still needed

The above are host tests. Install over the previous test build without
uninstalling. In Sources, authorize Shizuku if prompted and read the explicit
HTTP URL above. Toggle reflow, rotate, copy text across a wrap and reopen the
saved page offline. Start a fresh Read while restoring a saved page and
confirm the new request wins. These checks require Android. The text reader
still represents the GIFs as pending images.
