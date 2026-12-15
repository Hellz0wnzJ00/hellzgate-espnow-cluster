# Changelog

## 0.9.8-espnow-beta.1

Standalone source prerelease for XIAO ESP32-C5. Changes are shown against [v0.1.0-beta.1](https://github.com/Hellz0wnzJ00/hellzgate-espnow-cluster/releases/tag/v0.1.0-beta.1), the previous tagged public release.

### Survey and recordings

- **Start, pause, resume, and stop.** The Master boots idle. The dashboard shows active recording time separately from elapsed time. Live observation totals continue updating while recording is paused.
- **Survey preset.** Save every accepted sighting, including repeats.
- **Wardriving preset.** Save the first sighting, the first with a GPS fix, sightings at least 6 dB stronger than the strongest already saved, and sightings at least 30 seconds after the last one saved for that device, type, and band. A bounded repeat cache means displaced entries can appear again.
- **Master hotspot filtering.** The Master filters its own Wi-Fi BSSID before counting observations or writing a log.
- **Cluster-wide scan modes.** Wi-Fi only and Wi-Fi plus BLE, the channel-priority scan plan, and unique-count overflow to SD carry forward from the public branch update published after the previous tag. SD overflow applies to SD-enabled builds.

### Sense

- **One cluster, two modes.** The same Master and Nodes can switch from Survey to 2.4 GHz Wi-Fi motion sensing. Switching to Sense ends the active Survey recording. Returning to Survey leaves recording idle.
- **Per-Node controls.** View motion status by Node, label areas in the browser, and adjust sensitivity or recalibrate individual Nodes from the local dashboard.
- Sense reports activity at a sensor. Placement affects results, and Wi-Fi signals can cross room boundaries.

### Builds, CSV, and upgrades

- **Update the Master and all Nodes together.** This beta uses ESP-NOW protocol `0x8202`. The previous tagged beta used `0x0103`, and the later public branch used `0x8104`. The embedded observation record format remains `0x0102`.
- **Standalone USB profiles.** Build the Master and Node with pinned ESP-IDF 5.5.3. Assign each Node a unique slot and use matching hotspot settings across the cluster. The previous tag includes its own board-specific and strap-based profiles. See [Building](BUILDING.md).
- **CSV output.** The supplied USB Master sends CSV over serial. Custom SD-enabled builds pause recording on card faults and allow completed CSVs to be downloaded through the local dashboard. Coordinates require a GNSS-enabled build and a fix.
- **Capacity.** The firmware supports 20 logical Node slots. The hotspot allows 10 associated Wi-Fi clients, shared by Sense Nodes and dashboard viewers. Actual coverage and capacity depend on placement and radio conditions.
- **License.** The combined ESP-NOW and Sense release uses GPL-3.0-only. The prior MIT notice and dependency attribution are included. See [Notices](NOTICES.md).

## v0.1.0-beta.1 · October 2, 2026

The previous tagged beta shipped passive Wi-Fi and BLE observation, a local Master status page, and separate board-specific Master, strapped Node, and NVS-provisioned Node build profiles. The later publisher update changed documentation only.
