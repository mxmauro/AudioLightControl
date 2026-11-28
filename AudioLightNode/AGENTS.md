# AudioLightNode Agent Notes

## Scope and skill routing

These instructions apply to the whole repository. Treat `managed_components/` as vendored dependencies; if a task explicitly changes `managed_components/mxmauro__esp-utils/`, follow that component's local guidance.

- Use the canonical engineering, security, review, repository-text, and embedded C/C++ skills as applicable.
- Use the canonical `esp-idf-guidance` skill for ESP-IDF and FreeRTOS changes, `audiolightnode-build-flash` for device workflow, and `audiolightnode-feature-workflow` for application behavior.

## Repository and application constraints

- Keep product orchestration in `main/main.cpp` and DMX transmit/fade-queue behavior in `main/dmx/dmx_controller.cpp`.
- Keep build and flash workflow aligned with `idf-build.ps1`, the debug/release sdkconfig files, and `partitions/partition_table.csv`. Use the wrapper for build/rebuild/flash/monitor; Debug is the default. Do not flash unless explicitly requested.
- Keep the target as `esp32c3` unless hardware support is deliberately changed.
- Preserve binary-reader parsing for custom commands and deliberately extend both WebSocket and UDP handlers when transport behavior changes.
- Reset is a factory reset: stop services, deinitialize subsystems, erase all NVS, and reboot.

## DMX and API constraints

- The DMX controller is a queue-driven worker over UART timing and a MAX485 transceiver, not an `led_strip` component.
- Keep public DMX APIs minimal and C-compatible. Preserve queue-driven animation changes and the `CMD_STOP` worker-shutdown/notification lifetime contract.
- Preserve established API names: PascalCase `*_t` types, `_s`/`_e` tags, lower-camel module functions, and the existing utility helpers.

## GuiTerminal integration

- For the sibling Windows consumer, begin with the installed GuiTerminal `docs/ai-index.md`; installed public headers are authoritative.
- Create controls during `WM_CREATE`, forward messages to `Control::WndProc` before app-specific handling, and let the `HWND` own a created control.
- Treat render-target sizing separately from logical-grid resizing. Use normal regions for clipped panels and custom-draw regions for non-cell graphics.
- Callback drawing and cleanup run under the control lock: do not call `Control` methods there, avoid lock-order inversions, and recreate transient Direct2D resources lazily.
