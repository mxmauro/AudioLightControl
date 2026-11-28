# AudioLightSuite Agent Notes

## Scope and skill routing

These instructions apply to this repository.

- Use the canonical engineering, security, review, repository-text, and Windows C/C++ skills as applicable.
- Use local AudioLight skills for Streamer runtime, offline preprocessing, IoTComm, and project-specific MSBuild work. Use canonical `windows-msbuild-maintenance` for Windows project metadata.

## Repository shape and ownership

- This is a Windows C++ solution rooted at `AudioLightSuite.slnx`; source is under `src/`.
- `src/Streamer/` is the live host; `src/Preprocessor/` is offline extraction; `src/Common/` is shared code.
- Do not modify `src/Common/ThirdParty/nlohmann_json/json.hpp` unless explicitly upgrading or patching that dependency.
- Treat `keys/` as key material, and `bin/`, `obj/`, `.vs/`, and `vcpkg_installed/` as generated/dependency output. Avoid `*.vcxproj.user`.

## Project maintenance and runtime constraints

- When adding, renaming, or removing source/header/resource files, update the corresponding `.vcxproj` and `.vcxproj.filters`.
- The target is MSVC/Visual Studio, x64, C++20, with `x64-windows-static` vcpkg dependencies. Validate with the affected project or solution in a proper MSBuild environment.
- The default runtime config is `AudioLightStreamer.conf.json`; preserve its UTF-8 JSON/key-material expectations.
- Keep audio capture callbacks and audio `Process()` methods free of terminal/UI rendering. They may publish a thread-safe snapshot; only `TimerTick()` renders it.
