# Decisions

- **Mbed TLS on Windows too, not WinHTTP**: libgit2's WinHTTP transport ignores `connect_timeout` and `stall_timeout`
  (a fixed 60 second connect timeout, no receive timeout), so a stalled remote would block the network worker and with
  it the extension's unload. Windows links Mbed TLS like Linux, which also keeps the shipped CA bundle and `ca_file`
  working there.
- **libgit2 built without dllexport on Windows**: libgit2 marks its functions `__declspec(dllexport)` even in a static
  library and has no switch against it, so `deps/build-deps.sh` builds it from a copy whose `common.h` drops that, and
  `git.ext.dll` exports only `GetSMExtAPI` like the Linux build. The build fails when that line of `common.h` moves, so
  a libgit2 update shows it.
