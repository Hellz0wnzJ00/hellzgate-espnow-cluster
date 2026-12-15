# Validation

Offline coverage includes compilation of both ESP32-C5 USB roles, image and partition inspection, native record and CSV processing, Survey session timing and SD-fault state transitions, simulated ESP-NOW delivery, and both embedded dashboards with synthetic device responses.

The offline build used ESP-IDF 5.5.3, CMake 3.30.2, Ninja 1.12.1 and ESP GCC 14.2.0 (`esp-14.2.0_20241119`). The newer installed compiler failed to start its linker on this host. Both browser suites and the NVS generation fixtures passed. Fourteen native checks passed, including the CSV regression. The unique queue and pending-row executables compiled, and Windows Application Control blocked execution.
