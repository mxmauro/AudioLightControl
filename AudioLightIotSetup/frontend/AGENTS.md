# AudioLight IoT Setup Agent Notes

## Scope

These instructions apply to the `frontend/` directory and its descendants. This directory contains the Wails frontend; JavaScript/TypeScript package commands run from `frontend/`, while Wails and Go application code resides at the repository root.

## Skill routing

- Use `engineering-principles`, `secure-code-changes`, and `code-review` as applicable.
- Use `javascript-typescript-style` for handwritten frontend code and `svelte-component-style` for Svelte component/reactive-state guidance.
- Use `repository-text-style` for handwritten configuration and documentation.

## Device protocol and security

- Keep protocol encoding, decoding, validation, and command IDs outside Svelte components; UI components consume typed application data.
- Treat device data as untrusted. Reject malformed, unsupported, truncated, oversized, or trailing payloads; keep protocol integers explicitly big-endian and enforce firmware limits.
- Validate forms before sending commands, while preserving firmware validation as the authority for board-specific GPIO availability and ownership.
- Store only the approved fingerprint for a normalized host. Require explicit confirmation before replacing a changed fingerprint.
- Never log or persist private keys, raw public keys, session tickets, encrypted payloads, or command payloads. Private keys are session memory only.

## UI and verification

- Prefer Skeleton components and utility classes before custom CSS. Keep controls keyboard-accessible, visibly labelled, and visually distinct from their containing card.
- Disable duplicate submissions while a request is pending. Preserve form values after command failures and present safe connection errors without protocol detail.
- Require explicit confirmation for user deletion, credential reset, and output-configuration changes.
- Run `npm run biome:check` and `npm run check` for every frontend change; run `npm run build` for release-ready work. Manually verify connection, fingerprint, reconnect, command-error, and RGB5050/DMX boundary flows when affected.
