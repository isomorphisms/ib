# Tablature search in IB

In Tablature, open **Songs → Import / Search** and type the song or artist in
the title field. **Browse in IB** requests a chart for review. **IB text
search** uses the ordinary navigation, worker, Arena and Prepaint path. Both
use the same caller checks and IB.WebSearch.google_icu_url. A successful text
search does not exercise the return to the editor.

## Interactive chart selection

The explicit extra `org.isomorphisms.ib.pick_chart` with string value `1`
opts an authenticated caller into an interactive IB surface. It opens the
same checked Google address in Android System WebView with JavaScript and DOM
storage enabled. There is no external browser launch. It uses the browser
profile directly, independently of the text reader's Shizuku transport.
Search can still require verification. The user navigates to a song and taps
**Use chart**. Back navigates the page stack and Cancel leaves without a result.

The renderer has no JavaScript interface to the application. File, content and
mixed-content access are disabled. A fixed script reads selected text first.
Otherwise it looks for visible preformatted blocks within the main content
or article, then offers multiline text for review. It rejects Google search
pages, oversized selections and pages made up solely of navigation links.
Automatic capture skips preformatted blocks inside forms or navigation.
It refuses a whole article containing forms or menus. Select the chart
explicitly on a mixed page. This does not determine whether the text is
a song. Navigation or destruction invalidates
a pending capture. The returned `org.isomorphisms.ib.chart_snapshot` is JSON
from evaluateJavascript and is treated as untrusted editor input. It is outside
the verified source history and requires explicit review and save. The picker
has its own Activity instance. It skips reader and protected page restoration.
Recreation with saved state cancels the picker without repeating the search.

## Checking the return path

1. Start from the matching Tablature application. Type a title with spaces
   and a non-ASCII character. Leave the chart body empty. Choose **Browse in IB**.
2. Check for **Back**, **Use chart** and **Cancel**. At the search page, tap
   **Use chart**. The picker should stay open. A provider challenge leaves
   the live result check incomplete.
3. Open a result. Select several lines and tap **Use chart**. Compare the
   editor's title, spaces and line breaks with the originals. Cancel and
   confirm that the songbook has not changed.
4. Repeat without a selection on a page with a preformatted chart. Save,
   close the app and reopen the song offline. Check the displayed chart.
5. Cancel a fresh picker. Check that the original query remains available.
   Separately try **IB text search** and confirm ordinary reader navigation.

The packaged DEX checks cover the two Activity calls, their bridge declarations,
the page callbacks and the returned value callback. They do not establish that
a provider returned a usable song or that the installed apps exchanged it.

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
