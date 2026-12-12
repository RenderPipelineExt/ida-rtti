# IdaRtti

An IDA Pro 9.5 plugin that recovers C++ classes from run-time type information, in the spirit of
ClassInformer, for both C++ ABIs:

- **MSVC** (MSVC, clang-cl): type descriptors, complete object locators, class hierarchy
  descriptors, base class arrays and base class descriptors.
- **Itanium** (GCC, Clang, MinGW): `__class_type_info`, `__si_class_type_info` and
  `__vmi_class_type_info` objects, their name strings, and vtable groups. Stripped, statically
  linked binaries work too: when the `__cxxabiv1` vtables have no names, their roles are inferred
  from the shape of the type info objects that use them.

It runs on Windows x64 and Linux x64 IDA, and handles any x64 database (PE or ELF) whatever the
host.

## What it does

Edit > Plugins > IDA RTTI asks which steps to run, then:

1. Scans every initialized data segment for RTTI of both ABIs.
2. Applies structure types (`RttiCompleteObjectLocator`, `RttiVmiClassTypeInfo`, ...; RVA
   fields display as offsets).
3. Names the RTTI objects and vtables with their mangled names, so IDA shows
   ``const zoo::Puppy::`vftable'{for `zoo::Pet'}`` or ``vtable for'zoo::Dog``. Names that came from
   symbols are kept; IDA's own deduplicated RTTI names (`??_7Foo@@6B@_0`) are replaced.
4. Comments every vtable with its class, subobject and direct bases (`[M]` multiple, `[V]`
   virtual inheritance).
5. Creates functions for vtable entries that point at undefined code.
6. Opens the **RTTI classes** list: one row per vtable (and per class without one), with its
   method count, ABI, subobject and hierarchy. Enter jumps to the row's address.

Each scan's class list is saved inside the database (a `$ ida-rtti` netnode), so it is written to
disk with the `.i64` and survives closing IDA. The **RTTI classes** toolbar button (also under
View > Open subviews) opens that saved list instantly, and only scans when the database has never
been scanned. Run Edit > Plugins > IDA RTTI to scan again.

Running the plugin with argument `1` (`load_and_run_plugin("ida-rtti", 1)`) does every step
without asking, which suits `idat -A -S...` batch runs.

## Building

Requirements: CMake 4.5+, Ninja, a C++23 compiler, the
[IDA SDK](https://github.com/HexRaysSA/ida-sdk) 9.5.

Point `IDA_SDK_DIR` (or the `IDASDK` environment variable) at the SDK checkout. Personal paths
belong in a git-ignored `CMakeUserPresets.json`, for example:

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "dev-linux",
      "inherits": "linux",
      "environment": { "IDASDK": "/path/to/ida-sdk" },
      "cacheVariables": { "CMAKE_INSTALL_PREFIX": "/path/to/ida-pro-9.5" }
    }
  ]
}
```

| Preset | Host | Output |
|---|---|---|
| `linux`, `linux-gcc`, `linux-clang` | Linux | `build/<preset>/IdaRtti/ida-rtti.so` |
| `windows-cross` | Linux | `build/windows-cross/IdaRtti/ida-rtti.dll` (clang-cl + lld-link) |
| `windows`, `windows-clang-cl` | Windows | `build/<preset>/IdaRtti/ida-rtti.dll` |

```sh
cmake --preset linux-clang
cmake --build --preset linux-clang
cmake --install build/linux-clang --prefix /path/to/ida-pro-9.5
```

Every configure also points `build/compile_commands.json` at that preset's compile database, which
is where clangd (see `.vscode/settings.json`) looks.

`cmake --install` copies the plugin into `<prefix>/plugins`. Copying it into
`$IDAUSR/plugins` (`~/.idapro/plugins`, `%APPDATA%\Hex-Rays\IDA Pro\plugins`) works as well.

### Cross-compiling for Windows from Linux

The `windows-cross` preset uses `cmake/Toolchains/Windows-ClangCl.cmake`, which needs `clang-cl`,
`lld-link`, `llvm-lib`, `llvm-rc`, `llvm-mt` and the MSVC CRT plus Windows SDK splatted by
[xwin](https://github.com/Jake-Shadle/xwin):

```sh
xwin --accept-license splat --output ~/.xwin
XWIN_DIR=~/.xwin IDASDK=/path/to/ida-sdk cmake --preset windows-cross
cmake --build --preset windows-cross
```

The plugin links the MSVC runtime as `/MD`, the same as IDA. MinGW is not supported for the
plugin itself: its C++ ABI does not match the MSVC-built `ida.dll`.

### Linux portability

The Linux build links libstdc++ and libgcc statically and exports only `PLUGIN`, so it needs
nothing beyond glibc and `libida.so`. It does require the glibc version it was built against or
newer; build in an older distribution (or container) to support older hosts.

See [STYLE.md](STYLE.md) for coding conventions.

## License

GPL-3.0. See [LICENSE](LICENSE).
