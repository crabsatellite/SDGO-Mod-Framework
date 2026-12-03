# FRP build and verification

[FRP distribution guide](frp-distribution.zh-CN.md) · [Endpoint routes](net-route.md) · [Back to the feature index](https://github.com/crabsatellite/SDGO-Mod-Framework/blob/master/README.md)

Run these commands in a source checkout on Windows with Visual Studio 2022 C++ tools, CMake, and Python. No game client, Sakura account, server, database, or credentials are required for the automated suites.

## Automated test commands

```powershell
cmake -S . -B build -A Win32
cmake --build build --config Release --parallel
python -m unittest discover -s tests -p "test_frp*.py" -v
ctest --test-dir build -C Release --output-on-failure
powershell -NoProfile -ExecutionPolicy Bypass -File tests/net_route_test.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tests/net_login_test.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tests/agent_udp_pool_test.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tests/frp_install_test.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package.ps1
```

The CI workflow in `.github/workflows/frp-tests.yml` runs these same suites.

## What each suite covers

- **`net_route_test.ps1`:** TCP aliases, independent services, UDP reverse translation, `MSG_PEEK`, zero-length and truncated packets, disabled mode, invalid rules, and hook rollback.
- **`net_login_test.ps1`:** Supplied argument string preservation including quoted, empty, and trailing-backslash arguments.
- **`agent_udp_pool_test.ps1`:** Pool exhaustion, port reuse, call-site/type gates, and separate configuration.
- **`frp_install_test.ps1`:** In-place profiles, UTF-16 symbol merging via the Windows INI API, checksum validation, unlisted file rejection, config preservation, and scoped uninstall.
- **CTest:** Native AI contracts, framework regressions, and staged metadata repair checks (optional Lua simulation uses `SDGO_LUA50_SOURCE`; the eight native/framework CTest checks run without it).

## Technical details

- **Standalone FRP kit packaging:** Run `tools/package_frp.py --out <new-directory>` to generate the standalone kit; the full framework package embeds the same kit in `frp/`. Packaging validates Win32 PE DLL versions, archive contents, `SHA256.json`, and internal Markdown links (`validate_markdown_links`).
- **Optional local package audit:** `tests/frp_package_audit.py --help` describes installing a candidate kit into an isolated minimal copy of a supplied client without executing the game or modifying the reference client (its reference `core.dll` must predate the candidate kit to verify downgrade rejection).
