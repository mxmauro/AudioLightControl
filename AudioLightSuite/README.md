[undefined](https://www.freepik.com/author/iyahicon/icons)

AudioLightStreamer starts without a configuration when launched without `--config`. Use **Select configuration** above the device list to
load or replace a configuration. To load a file at startup, pass `--config "path\to\AudioLightStreamer.conf.json"`. Choose an audio source
in the source panel after startup.

AudioLight node configurations can include a `fingerprint` field containing the node's 64 hexadecimal SHA-256 fingerprint.
Obtain and verify it through a trusted connection. When supplied, it must match the node; when omitted, any node key is accepted.
Govee devices do not use this field.
