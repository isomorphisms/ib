# Checked SEARCH integration attempt

This extends the maintained native reader, using IB.WebSearch.google_icu_url
and the same checked navigation, worker, Arena and Prepaint path. It does not
add a network client, an external browser fallback or a Java application.

## Interactive chart selection

The explicit extra `org.isomorphisms.ib.pick_chart` with string value `1`
opts an authenticated caller into an interactive IB surface. It opens the
same checked Google address in Android System WebView with JavaScript and DOM
storage enabled. There is no external browser launch. It uses the browser
profile directly, independently of the text reader's Shizuku transport.
Search can still require verification. The user navigates to a song and taps
**Use chart**. Back navigates the page stack and Cancel leaves without a result.

The renderer has no JavaScript interface to the application. File, content and
mixed-content access are disabled. A fixed script reads a selection, visible
preformatted blocks or page text on demand. It refuses Google search and
verification hosts and oversized selections. Navigation or destruction invalidates
a pending capture. The returned `org.isomorphisms.ib.chart_snapshot` is JSON
from evaluateJavascript and is treated as untrusted editor input. It is outside
the verified source history and requires explicit review and save. An interrupted
chooser may need to be reopened after Activity recreation.

## Type and identity boundary

The framework Activity entry receives ActivityReference and SavedStateReference;
the explicit onNewIntent entry receives ActivityReference and IntentReference.
A View-only SDK interface callback obtains its Activity through the actual View
context. These are SDK reference domains, distinct from ordinary Idriç data and
from managed command or pure-export entry contracts. The existing merged DEX
backend already supports these explicit entry contracts.

A fresh ACTION_SEARCH requires the framework getCallingPackage result to equal
org.isomorphisms.chordreader.dev and PackageManager.checkSignatures to match
the existing IB signer. Referrer extras and a Binder system-server UID are not
caller evidence. Both development packages currently use the reviewed public
test certificate de9b1d47c5a65e6d46a204b79dd9ee566b9d3c9832ba81ebc4213d3392e92ff9;
no signer or package changes are introduced. Physical installed signers remain
unknown. ChordReader must dispatch a fresh startActivityForResult request.

Null/empty, over-1024-UTF-16-unit and malformed-Unicode query values refuse
before Idriç Text decoding; a fresh UTF-8 CharsetEncoder validates scalar text.
The maintained encoder rejects controls and bounds the complete URL, makes
spaces +, and percent-encodes other non-unreserved UTF-8 octets once. Original
query text is never interpolated into a shell. Saved-state recreation does not
resubmit the initial handoff. New warm intents refuse because API 29/34 cannot
authenticate their new sender through the original getCallingPackage result.
A pending search refusal survives the automatic asynchronous last-good restore.

## Results and limits

Compilation and runtime checks of this exact change are pending. Consent and
verification redirects use observed final URL evidence to refuse; other Google
responses are explicitly partial static HTML, not accepted search results.
In-page challenges, actual Google results and clicked result navigation still
require independent observation. Task restoration after a crash without saved
state also requires qualification; process-local Intent consumption is not a
durable duplicate-delivery proof.

Prior head 0592dd8e passed independent installed navigation on API 29/34 in
ai-ci run 41292339244. Those results do not qualify this source change. The
integration ledger keeps physical acceptance BLOCKED and the campaign open.

## Independent query controls

The shared checked_query_address is also exposed as checked_search_query,
which returns only a URL or refusal text and grants no acquisition. The
reader-v5 profile invokes this actual Activity export with literal SDK/ART
inputs, including an unpaired UTF-16 surrogate and both size bounds. Two
compiled maintained-source variants remove the Unicode guard or raise the
size limit; each must fail the designated independent assertion. These query
controls are separate from actual caller authentication and ChordReader UI
handoff acceptance. New exact-head execution is pending.
