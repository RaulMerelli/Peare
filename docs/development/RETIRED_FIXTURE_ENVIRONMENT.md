# Retired fixture environment

The Sandboxie-based fixture-generation environment and the associated Veeam
and Acronis host-workaround experiments are closed as of December 21, 2026. They are not
part of the local gate or CI. Do not reinstall or resume them to complete a
format reader.

Use the retained fixtures and public ABI tests. Generate additional independent
samples with documented tools under valid licenses. Report unavailable samples
or environmental limitations instead of changing third-party access checks.
Ordinary Veeam and Acronis format readers and their ABI tests remain in scope.

Historical notes about how existing samples were created remain accurate and
must be retained. In particular, the DAA fixture provenance records an earlier
Sandboxie session; opening those fixtures does not require Sandboxie.

The gate uses the official Windows and Android build scripts, the native C++11
check, the Python suite, and Android package validation. It disables external
command-line oracles with `PEARE_EXTERNAL_ORACLES=0`. No gate, CI, or tracked
test entry point invokes Sandboxie or its service.

Before removing the disposable boxes, local sample files and oracle results
were copied out and their SHA-256 hashes checked. The retained evidence is
outside the source repository at:

```text
C:\Users\sysware\Documents\Peare-test-evidence\retired-sandboxie-20261221
```

Its manifest records the original box and relative path for every preserved
file. These files are local evidence, not automatically enabled CI fixtures or
new redistribution approvals. Do not commit them without the fixture-policy
review.

Closing this environment does not establish why a model response was blocked.
The local records expose `cyber_policy`, but not the classifier's decision
details. The old requests also appeared in successful continuations, so their
presence alone does not establish a deterministic trigger.
