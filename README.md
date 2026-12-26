# openkal-windows

[openkal](https://github.com/openkal-org/openkal) on Windows. It uses no C runtime and no vendor SDK: the system's
functions are declared in `src/win32.h` and bound by `port/*.def`, so a C library can be built above it.

```toml
[dependencies]
openkal = "^0.27.5"

[target.'cfg(windows)'.dependencies]
openkal-windows = "^0.24.11"
```

Every interface of openkal but `openkal.space` is provided, on `x86_64` and `aarch64`, with the GNU and the MSVC ABI.
By default it borrows the program's runtime; with the feature `standalone` it is the whole environment of a program.

## What this system offers, and what it does not

| Asked for | Here |
|---|---|
| a unit that keeps its programs, listed, paused, limited and ended | a job object |
| a flush that outlasts the loss of power | on NTFS, ReFS and the FAT family |
| many operations in one wait | a completion port |
| confinement, names or a network of a program's own | not offered |
| a directory whose changes are kept apart | not offered |

What is not offered is not claimed, and a start that asks for it is refused.

## Build and test

```bash
mcpp build --target x86_64-windows-gnu
mcpp test                                    # on Windows
git clone https://github.com/openkal-org/openkal .spec
bash .spec/tools/run-conformance.sh openkal-windows . full,region,exec,map,conn,event,unit,apart
```

[Design notes](docs/design.md) say why it is built as it is, [changes](docs/changes.md) what each version changed.
Apache-2.0.
