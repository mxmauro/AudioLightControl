# Building and flashing

Run `idf-build.ps1` in an ESP-IDF environment. Every action requires a board target:
`C3-SuperMini` or `S3-Zero` (case insensitive). Debug is the default; add `-Release`
to select Release. Builds are stored in `build/<debug|release>/<board>`.

```powershell
.\idf-build.ps1 build -Target C3-SuperMini
.\idf-build.ps1 rebuild -Target S3-Zero -Release
.\idf-build.ps1 flash -Target C3-SuperMini -Port COM16
.\idf-build.ps1 monitor -Target S3-Zero -Release -Port COM16
```

Rebuild removes only the selected board and profile's build directory and updates
dependencies. ESP-IDF uses a shared `dependencies.lock` and may update its target
when switching between C3 and S3 builds. Flash starts the monitor by default; use
`-NoMonitor` to skip it or `-Erase` to erase flash first. For flash and monitor,
omit `-Port` to detect an Espressif USB serial device automatically. Select the
profile that matches the firmware on the device so the monitor uses the correct
debugging symbols.
