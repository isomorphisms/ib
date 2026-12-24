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
