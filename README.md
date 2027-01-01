# openkal-windows

[openkal](https://github.com/openkal-org/openkal) on Windows. It uses no C runtime and no vendor SDK: the system's
functions are declared in `src/win32.h` and bound by `port/*.def`, so a C library can be built above it.

```toml
[dependencies]
openkal = "^0.27.9"

[target.'cfg(windows)'.dependencies]
openkal-windows = "^0.24.16"
```

Every interface of openkal but `openkal.space` is provided, on `x86_64` and `aarch64`, with the GNU and the MSVC ABI.
By default it borrows the program's runtime; with the feature `standalone` it is the whole environment of a program.

## What this system offers, and what it does not

| Asked for | Here |
|---|---|
| a unit that keeps its programs, listed, paused, limited and ended | a job object |
| a flush that outlasts the loss of power | on NTFS, ReFS and the FAT family |
| many operations in one wait | a completion port |
| a name that leads nowhere through a link | from Windows 10 1607; a stream's listener is not made at one |
| who may use a file goes to the one that replaces it | its owner and access list, on a volume that records them |
| a directory's names watched | yes; a file written in place is not told |
| a file that is held told from one that may not be used | `kal_err_again`, `kal_err_permission` |
| confinement to the granted directories, off every other program | an AppContainer, on a desktop of its own; refused while a volume without access lists is mounted |
| a network of a program's own | the container's, with confinement: its own loopback and nothing else |
| no network at all, the loopback included | a less privileged container, with confinement |
| grants found at names of the program's own | not offered |
| a directory whose changes are kept apart, and which names were changed | not offered |

What is not offered is not claimed, and a start that asks for it is refused. What a confined program cannot do
here, and what a person is to be told of it, is in the [design notes](docs/design.md#a-program-held-in-a-container).

## Build and test

```bash
mcpp build --target x86_64-windows-gnu
mcpp test                                    # on Windows
git clone https://github.com/openkal-org/openkal .spec
bash .spec/tools/run-conformance.sh openkal-windows . full,region,exec,map,conn,event,unit,apart,whole
```

[Design notes](docs/design.md) say why it is built as it is, [changes](docs/changes.md) what each version changed.
Apache-2.0.
