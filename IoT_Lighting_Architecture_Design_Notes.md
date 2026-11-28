# Design Discussion: IoT Lighting Architecture

## Context

-   ESP32-C3 based IoT nodes.
-   Windows "controller" captures audio, analyzes frequency bands and
    sends lighting commands.
-   Supported outputs:
    -   5050 RGB PWM strip
    -   DMX-512 output (MAX485)
    -   Future WS2815 strips
    -   Possible future Ethernet MCU

## Architecture Recommendation

Use a centralized architecture:

-   **Controller**
    -   Owns the artistic/rendering logic.
    -   Performs audio analysis.
    -   Generates colors and effects.
    -   Knows the installation layout.
    -   Knows DMX fixture patch.
    -   Knows WS2815 logical layout.
    -   Sends lighting commands.
-   **IoT Device**
    -   Owns the hardware.
    -   Drives PWM/DMX/WS2815.
    -   Performs local fades/interpolation.
    -   Applies safety limits.
    -   Stores hardware configuration in NVS.

## DMX

The controller should know:

-   Fixture types.
-   Fixture modes.
-   Start addresses.
-   Channel meanings.

Example:

-   3-channel beam at address 1.
-   6-channel beam at address 16.

The IoT node should simply output a DMX universe.

It does **not** need to understand fixture models.

## WS2815

The controller owns:

-   Pixel layout.
-   Logical segments.
-   Installation pixel count.

The device should know:

-   Maximum supported pixels.
-   Active configured pixel count.
-   Hardware timing.

## Firmware Organization

Recommended:

One firmware image with multiple output drivers.

Example startup:

``` cpp
switch (outputType)
{
    case Rgb5050:
        CreateRgbDriver();
        break;

    case Dmx512:
        CreateDmxDriver();
        break;

    case Ws2815:
        CreateWsDriver();
        break;
}
```

Most of the firmware is shared:

-   Networking
-   Security
-   Provisioning
-   OTA
-   Protocol
-   NVS
-   Discovery

Only the output driver changes.

## Driver Abstraction

Use an interface similar to:

``` cpp
class IOutputDriver
{
public:
    virtual esp_err_t Initialize() = 0;
    virtual void Shutdown() = 0;
    virtual esp_err_t HandleCommand(const OutputCommand&) = 0;
};
```

Implementations:

-   RgbPwmDriver
-   DmxDriver
-   Ws2815Driver

## NVS

Store hardware configuration:

-   Output type
-   GPIO assignments
-   PWM frequency
-   UART selection
-   Maximum pixel count

Do **not** store installation patch information such as DMX fixtures.

## Final Separation

Controller:

-   Audio processing
-   Rendering
-   Effect generation
-   Fixture database
-   DMX patch
-   WS2815 layout
-   Scene management

IoT:

-   Hardware drivers
-   DMX transmission
-   PWM generation
-   WS2815 protocol
-   Local interpolation
-   Safety
-   Hardware configuration

## Overall Recommendation

Use:

-   One codebase.
-   One universal firmware.
-   Driver selected from NVS.
-   Controller owns logical configuration.
-   Device owns physical hardware.

This keeps rendering centralized while allowing the firmware to support
different hardware with minimal maintenance.
