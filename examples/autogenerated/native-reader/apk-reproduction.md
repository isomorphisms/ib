# Reproducing the signed reader APK

[The client build](../native-shizuku/prepare-client.grease) repeats the checked
Activity, platform and ICU worker DEX. It also rebuilds the reader and ICU
transport libraries in separate directories for x86_64, armeabi-v7a and
arm64-v8a. The second package uses the second build of each of these inputs.
Both packages use the same qualified Grease runtime, toolchain, manifest,
resources and public test key.

OpenSSL embeds a build date in the transport library. For each ICU build,
the client sets `SOURCE_DATE_EPOCH` to the pinned OpenSSL commit time in
seconds. Only ICU's Make invocation and its children inherit this setting.
Each invocation builds OpenSSL from a fresh archive of that commit.

The build compares each pair of transport libraries before staging the
second worker and compares the complete signed APKs byte for byte. A mismatch
stops the build. The version 2 `reproduction.tsv` records the epoch and
which inputs were rebuilt. `reproduction.sha256` records both staged copies
of every transport alongside the managed code and APK digests. The duplicate
OpenSSL build trees are temporary. The original payload remains available
for the negative controls.

The earlier packaging test in [ai-ci run 41365426201](https://github.com/isomorphisms/ai-ci/actions/runs/41365426201)
found that identical inputs could produce different signed bytes. The
android-NDK packaging fix at `153e7fc8053ba4072954a5e77d4efa3609d829e4`
normalized ZIP timestamps and extra fields while preserving caller modes.
Version 1 of the application check reused both native ICU and Grease binaries,
so it could miss differences between separate ICU builds.

This check covers the build and packaging steps. Installation, ART execution
and physical-device update compatibility require separate evidence.
