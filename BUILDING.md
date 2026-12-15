# Build and provision the standalone cluster

## Build

Use ESP-IDF v5.5.3 at commit `2c211b236707889e8400c4dc5644dd5c4ee071e0` with recursive submodules and the ESP32-C5 toolchain. The [framework source](https://github.com/espressif/esp-idf/tree/2c211b236707889e8400c4dc5644dd5c4ee071e0) and [dependency manifest](DEPENDENCIES.json) pin the source used by this project. Install and activate the SDK according to its instructions.

From this repository in the activated SDK shell:

```sh
python build.py master
python build.py node
```

Build output is under `builds/usb/master` and `builds/usb/node`. Use `--build-dir` for a different directory and `--dry-run` to print the command. The wrapper checks the framework revision and the CMake entry point checks that the role matches the SDK configuration.

## Provision settings offline

Choose a hotspot name and a private WPA2 passphrase. Enter the same values for both roles. Allocate slots 1 through 20 without duplicates. The firmware stores slot 1 as Node ID 0.

```sh
python source/firmware/tools/slot_nvs.py master --out master-settings.bin
python source/firmware/tools/slot_nvs.py node --slot 1 --out node-1-settings.bin
```

The generated images hold credentials in plaintext. Keep them local and out of Git, ZIPs and issue reports. The helper writes files locally and never connects to hardware.

## Flash a standalone module

Identify the serial port and verify the ESP32-C5 target and module flash capacity. Use the correct role directory and enter USB download mode according to the module documentation.

For a clean 8 MB module, run the following inside the corresponding role’s build directory. Replace `PORT` and `SETTINGS.bin` with the verified port and the full path to that device’s NVS image.

```sh
python -m esptool --chip esp32c5 -p PORT write_flash 0x2000 bootloader/bootloader.bin 0x8000 partition_table/partition-table.bin 0x9000 SETTINGS.bin 0x10000 hellzgate.bin
```

Writing at `0x9000` replaces the entire 0x5000-byte NVS settings partition. Back up existing settings before replacing them. An app-only update preserves NVS when the installed partition table already matches `source/firmware/partitions_beta_usb.csv`. Use the same source revision for both roles. On the Master, open a serial monitor at 115200 baud to capture output and diagnostics. For CSV-only capture, enable `HG_CSV_ONLY` when configuring the Master.

Recording requests from local API clients use `X-HellzGate-Client: 1`. Run names allow up to 23 UTF-8 bytes. `/api/start` accepts `preset=survey` or `preset=wardriving`. Use `/api/pause?action=pause` or `/api/pause?action=resume` and `/api/stop` to control the active run.

## Run offline checks

```sh
make -C source/firmware/test
node source/firmware/test/test_survey_page.cjs
node source/firmware/test/test_sense_page.cjs
```

The native checks use GCC or a compatible C/C++ toolchain. Browser tests use Node.js and synthetic device responses.

