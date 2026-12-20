[undefined](https://www.freepik.com/author/iyahicon/icons)

AudioLightStreamer starts without a configuration when launched without `--config`. Use **Choose configuration** above the device list to
load or replace a configuration. To load a file at startup, pass `--config "path\to\AudioLightStreamer.conf.json"`. Choose an audio source
in the source panel after startup.

AudioLight node configurations can include a `fingerprint` field containing the node's 64 hexadecimal SHA-256 fingerprint.
Obtain and verify it through a trusted connection. When supplied, it must match the node; when omitted, any node key is accepted.
Govee devices do not use this field.

The Streamer dashboard and effect builder use the Microsoft WebView2 Runtime. The build requires Node.js and npm to compile the Svelte
frontend, and restores the native WebView2 SDK with the solution's packages:

```powershell
msbuild AudioLightSuite.slnx /t:Restore /p:RestorePackagesConfig=true
msbuild AudioLightSuite.slnx /p:Configuration=Debug /p:Platform=x64
```

The dashboard and effect builder are embedded in the executable. Install the WebView2 Runtime on the target machine. Open the editor
with **Open Effect Builder** in the effects panel. It edits a clipboard-only draft; copy a valid lighting object into a configuration
to use it with a device. When no audio source is selected, the builder attempts to use temporary system loopback capture for its preview.
