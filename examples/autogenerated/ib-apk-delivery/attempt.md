# Historical reader APKs

The four Android 0.3.0 review builds predate the recovery and ordinary
navigation fixes. Their original signed bytes and receipts remain at
[the archived revision](https://github.com/isomorphisms/ib/tree/19431517fa8e33bef1a74b162b77d285558498b5/candidates).
Use the archive for comparisons only. Its old delivery workflow wrote to
a single historical branch and is excluded from current builds.

With full Git history, run `grease verify-history.grease ABSOLUTE_IB_PATH`
from this directory and compare the output byte for byte to `history.tsv`.
The check reads each APK as a Git blob, verifies its digest against the
corresponding receipt, checks the package and recorded signer fingerprint
and resolves the source commit. It also records the receipt digest.
This check does not install the package or repeat Android signature verification.

## F43 and later search builds

Run `grease verify-f43.grease ABSOLUTE_IB ABSOLUTE_BUILD_TOOLS` from this
directory with full Git history, `unzip`, `sha256sum`, and the directory
containing Android's `aapt2` and `apksigner`. The verifier reads three
distinct Git revisions.

- The [source](https://github.com/isomorphisms/ib/commit/f43af99856a8ad4161114863e681c118e38c2218) produced the candidate.
- The [publication](https://github.com/isomorphisms/ib/commit/2be942b984b0965115791b1ae06c81ba68859d13) contains its original signed bytes and receipt.
- The [archive](https://github.com/isomorphisms/ib/commit/19431517fa8e33bef1a74b162b77d285558498b5) contains the identical APK with a different set of runtime observations.

Both complete receipts have pinned hashes. Their candidate fields must match
the [record named by APK SHA-256](7b629cc3da6b1c18e72e4af46e33d675373447a0c02e3e36629965660e1bd7c9.tsv).
The verifier checks the signature and certificate, package and version,
three DEX files and nine native libraries against that record. It resolves
each [later search run](search-runs.tsv) to its own IB source revision and
requires rejection when paired with the unchanged F43 bytes.

Before attributing a tablet capture to F43, append two arguments, the absolute
path of the retrieved APK and the full source commit. A mismatch fails before
any success output. A match establishes package identity only. Actual tablet
replacement requires separate installation evidence. No command here installs
an APK or publishes a build.
