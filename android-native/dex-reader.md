# Checking DEX output in IB

IB builds [dex-reader-ndk](https://github.com/isomorphisms/dex-reader-ndk) with the qualified host ICK and runs its independent tests before reading any IB output. The source revision is in `dex-reader.rev`. Verify all seven source hashes in `dex-reader.sha256` when updating the pin. The build needs OpenSSL and zlib development files. To run offline, set `IB_DEX_READER_SOURCE` to an absolute source directory with the same files. The digest checks run in both modes.

For standalone Long View, Google, Material reader and native reader scripts, pass the absolute ICK path in the former disassembler argument. The tablet and Google workflows prepare one reader per compiler build. The two Shizuku scripts take that prepared directory. The bootstrap, signer, separate Smali assembler for the ART observers and runtime checks are independent.

Each consumer saves the reader’s complete TSV output only after it exits successfully and its IB checks pass. The `structure` profile requests structural validation alone. Other profiles select rows from `dex-contracts.tsv`. Each row requires an exact record kind and owner. A star in either of the last two columns accepts one whole field. A leading `!` forbids a record. Flags use hexadecimal notation. An `invoke-super` requirement accepts either encoding, including the range form.

To reproduce an assertion, select the same profile in `dex-contracts.awk` and feed it the expectations followed by the saved records. The tablet build exercises the matcher against a changed superclass and a missing completion row. Runtime behavior is checked separately on ART.
