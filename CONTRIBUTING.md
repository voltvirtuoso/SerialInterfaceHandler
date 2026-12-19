# Contributing

## Before sending a change

```sh
sh test/host/run.sh              # 7 flag configurations x 2 chips, flag-mismatch guard, C++11..C++2b
sh test/host/check_examples.sh   # all examples under 5 configurations
```

Release checklist additionally runs the sanitizer builds listed in `.github/workflows/ci.yml`
(AddressSanitizer + UBSan on both test programs, ThreadSanitizer on `test_shell`).

## Rules of the code base

- **Every optional feature sits behind its `SIH_ENABLE_*` flag**, in the header, the sources and the examples. Add a test for the flag-off build.
- **Never block `process()`** except inside the documented modal menu / explicit connect commands.
- **Credential layout is a file format.** `NetworkCredential` is persisted as-is (`static_assert` guards its size); changing it needs a migration path like the ESP8266 v1 -> v2 one.
- No dynamic behaviour in the flash hot path: attempt counters stay in RAM.
- Keep C++11 compatibility (the ESP32 2.x core).
- Host tests use mocked cores (`test/host`); anything that depends on real radio/flash behaviour must also be covered by the CI compile jobs and verified on hardware before a release.
