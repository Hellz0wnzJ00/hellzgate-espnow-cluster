# HellzGate ESP-NOW

**0.9.8-espnow-beta.1 · XIAO ESP32-C5 · 8 MB flash · Source prerelease**

A standalone Master and Node cluster for passive Wi-Fi and BLE surveying and 2.4 GHz Wi-Fi motion sensing. Nodes send their observations and motion reports to the Master over ESP-NOW. The Master serves the dashboard on its own WPA2 hotspot.

## What's new

- **Survey and Wardriving.** Record every accepted sighting or trim repeated sightings during a drive. Pause and resume a run and see active time separately from elapsed time.
- **Sense on the same cluster.** View motion reports by Node, label areas in the browser, and adjust sensitivity or recalibrate individual Nodes.
- **Standalone USB builds.** Build both roles with the pinned SDK, provision a unique slot for each Node, and capture CSV over the Master's USB serial port.

Update the Master and every Node together. This beta uses a new ESP-NOW protocol. See the [changelog](RELEASE_NOTES.md) for the full changes and upgrade details.

## Get started

1. Build the Master and Node images with [the pinned SDK](BUILDING.md).
2. Attach a suitable antenna to each module. Set a unique slot for each Node and configure the same hotspot credentials on the Master and every Node.
3. Join the Master hotspot and open [Survey](http://192.168.4.1/). Check that each Node is online.
4. Use **Start recording** for CSV output over the Master’s USB serial port. **Survey** records each accepted sighting. **Wardriving** trims repeats. Switch to **Sense** to calibrate stationary Nodes and view motion reports.

Recording starts idle. Pause freezes active recording time. Lifetime observation counts continue while the Nodes are surveying. Sense closes the current run. Returning to Survey leaves recording idle.

## Operating limits

- There are 20 logical Node slots. The hotspot can associate up to 10 Wi-Fi clients total, including dashboard viewers. One viewer leaves up to nine slots for Sense Nodes. Field capacity depends on placement and radio conditions.
- Sense reports motion at a sensor. Wi-Fi signals can cross room boundaries. Recalibrate after moving a Node or antenna. Treat results as experimental.
- ESP-NOW uses unencrypted discovery and enrollment. Use a single controlled array on the configured channel. Keep hotspot access restricted to trusted devices.
- The USB build uses serial CSV. Optional peripheral code is included for custom builds. See the [offline checks](VALIDATION.md).

Published by **HellzGate LLC**. The combined source is GPL-3.0-only. See [licenses and dependency source](NOTICES.md).
