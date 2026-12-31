# Shell-first Cauldron and Pensieve

The independent 0.2 arXiv path starts with persistent information. Cauldron
retains original HTML/PDF/figures, source URLs and acquisition time; distillation
produces locally searchable text, title/link records and figure manifests in
Pensieve. Indexes remain rebuildable. A tab or renderer is outside this slice.

`bin/ib` provides `fetch`, `distill`, `add`, `search`, `reindex`, and `paths`.
`add` acquires, distills, then rebuilds the exact-text file-list index. Search
uses retained local text without reacquisition. Persistent data defaults to
`${XDG_DATA_HOME:-$HOME/.local/share}/ib`; `IB_HOME` selects a disposable or
alternate root and `IB_ICU` names the ICU acquisition executable.
Modern and one-component legacy arXiv IDs are validated before acquisition or
replacement. Resolved item parents must stay within the intended storage root,
including when a valid legacy ID crosses a symlink.

An explicit `add` keeps a usable paper when one format is unavailable. HTML
can be read and searched offline while the PDF is missing. If neither paper
format passes its checks, `add` fails and keeps any acquired abstract.
The HTML check looks for paper structure. The PDF check recognizes a PDF
version header. Extracting text from a PDF still requires `pdftotext`.

Cauldron records the abstract, HTML and PDF in `parts.tsv` (part, status,
URL). Each row in `figures.tsv` records its ordinal, original source,
resolved URL, relative path and status. Pensieve copies both manifests
and the paper's `revision`. Missing parts are reported on standard error.
Only an item with every part present gets a `complete` marker.

Repeat `add` to retry missing parts. IB checks older figure manifests even
when they have a `complete` marker. It retains the original storage key and
uses the requested version, the abstract's submission history or the paper's
versioned image paths to pin retries. If the revision is unknown, IB leaves
missing paper formats pending and explains why. A complete item needs no
network requests.

Executable `hooks/after-distill.d/` hooks receive Pensieve and Cauldron item
paths. The body-hyperplane experiment is a derived consumer: partitions remain
independent of labels, non-fit rows cannot train planes or enter provisional
unlabeled samples, and external text declares its representation contract.
The frozen proposal policy is unchanged. Its inherited Python tools remain
experimental migration debt, not IB runtime or Idriç acceptance.

The reading contracts remain in `reading-feedback.md`, `reading-assistance.md`,
and `reader-support-system.md`. This line does not retire the canonical Strand
model or Longview/Binder architecture. README.md retains current main verbatim;
the 0.2 overview lives here to keep independent design lines explicit.

The bounded retained-source extension is documented in
`retained-source-intake.md`: exact external bytes/provenance go into Cauldron,
then a supported decoder creates replaceable Pensieve views. The first adapter
uses the existing raw-URL history family; private sources stay out of ordinary
search. ChatGPT conversation decoding remains missing.
