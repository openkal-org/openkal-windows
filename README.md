# openkal-windows

An implementation of [openkal](https://github.com/openkal-org/openkal) for Windows. openkal was
drawn against systems that share an ancestry; an implementation on one that shares none of it is
what turns "this interface is not Unix's shape" from a claim into an observation.

```toml
[dependencies]
openkal = "^0.27.2"

[target.'cfg(windows)'.dependencies]
openkal-windows = "^0.24.5"
```

| | |
|---|---|
| Release | 0.24.5, for openkal 0.27.2 |
| Interfaces | fourteen of the fifteen (`openkal.space` is declined: no primitive here starts a context in a copy of the address space); `openkal.event` over an I/O completion port |
| Toolchains | `x86_64-windows-gnu` (GCC producing PE) and the MSVC ABI through LLVM |
| Dependencies | no C runtime and no vendor SDK, on either side: the system's functions are declared in `src/win32.h` and bound by `port/*.def` |

## What it is

- **What the environment settles.** Overlapped transfers for every socket and for the pipes
  `kal_process_pipe` makes, Winsock started once, `WSAPoll` for a bounded socket read, a bounded
  wait upon an object as the primitive it is here.
- **Where Windows differs,** each difference is a test of the specification: a truncated datagram
  reported as a failure, executable memory that needs `FlushInstructionCache`, no global namespace of files.
- **Completion, the environment's own.** `openkal.event` is a completion port: reads, writes and
  receives are overlapped transfers into the caller's buffer, an accept is `AcceptEx`, a program's
  end a wait associated with the port.
- **Two arrangements.** It borrows the program's runtime by default; the `standalone` feature makes
  it the whole environment.

## Build and test

```bash
mcpp build --target x86_64-windows-gnu
mcpp test                                    # on Windows
git clone https://github.com/openkal-org/openkal .spec
bash .spec/tools/run-conformance.sh openkal-windows . full,optional,event
```

## Documentation

- [Design notes](docs/design.md): what this environment settles, where it differs, no C runtime,
  the `standalone` feature, the interfaces on this system, the region a context stands on,
  verification, toolchains, and why it takes no vendor SDK.
- [Changes](docs/changes.md): what each release added, changed or fixed.
- The specification: [openkal](https://github.com/openkal-org/openkal).

## License

Apache-2.0.
