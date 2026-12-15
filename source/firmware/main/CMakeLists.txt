idf_component_register(SRCS "main.c" "tally.c" "unique_index.c" "unique_tracker.c" "scan_mode.c" "csv.c" "scan.c" "selftest.c" "espnow.c" "ble.c" "slotid.c" "straps.c" "gnss.c" "storage.c" "screen.c" "session.c" "web.c" "sdcard.c" "fan.c" "pending.c"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "sense_page.html")
target_sources(${COMPONENT_LIB} PRIVATE "sense_config.c" "sense_protocol.c" "sense_master.c" "sense_node.cpp")
target_compile_features(${COMPONENT_LIB} PRIVATE cxx_std_17)
