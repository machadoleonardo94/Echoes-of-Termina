//? ------------------------------------------------------------------------------------------
//*! Firmware identity — one source for the board, version and update capability that the
//*  console, /api/info and the release manifest generator all report.
//*!
//*  Every value is a build flag (platformio.ini), not something inferred at runtime. A board
//*  ID has to distinguish boards that share a pinout but not a flash layout: Echoes V1
//*  N8 and N4 are the same PCB with different modules; V2 is N8R2.
//? ------------------------------------------------------------------------------------------

#ifndef ECHOES_FIRMWARE_IDENTITY_H
#define ECHOES_FIRMWARE_IDENTITY_H

#include <string.h>

#ifndef ECHOES_FW_VERSION
#define ECHOES_FW_VERSION "0.9.0-pre"
#endif

#ifndef ECHOES_BUILD_ID
#define ECHOES_BUILD_ID 21
#endif

// The integer the firmware has always reported. Keep the name so existing telemetry and
// log lines do not change meaning; the build flag is the single source of truth.
#define FIRMWARE_BUILD ECHOES_BUILD_ID

#ifndef ECHOES_BOARD_ID
#define ECHOES_BOARD_ID "unknown"
#endif

#ifndef ECHOES_FLASH_MB
#define ECHOES_FLASH_MB 0
#endif

#ifndef ECHOES_HAS_PSRAM
#define ECHOES_HAS_PSRAM 0
#endif

#ifndef ECHOES_PARTITION_LAYOUT
#define ECHOES_PARTITION_LAYOUT "unknown"
#endif

// Where the console's "Check for updates" button fetches its manifest from. The browser
// does the HTTPS request (see docs/firmware-update.md), so this string is advisory: the
// user can override it in the page and the device never dereferences it.
#ifndef ECHOES_UPDATE_MANIFEST_URL
#define ECHOES_UPDATE_MANIFEST_URL ""
#endif

// A 4 MB module has one app slot, so Update.h has nowhere to write. That switch is declared
// here because /api/info and the update path both need it before any component is included.
#if defined(ECHOES_NO_OTA) && ECHOES_NO_OTA
#define ECHOES_OTA 0
#else
#define ECHOES_OTA 1
#endif

// LITE builds keep network OTA off but still want an SD-card update path. The
// main app can stage an upload on the SD card and then hands the request to a
// small updater in ota_1; it never writes the running ota_0 image itself. Those
// capabilities are separate: an N4 dev build has neither, while an N8 build
// still keeps its own dual-slot OTA path.
#ifndef ECHOES_SD_RECOVERY
#define ECHOES_SD_RECOVERY 0
#endif

#if ECHOES_OTA && ECHOES_SD_RECOVERY
#error "ECHOES_OTA and ECHOES_SD_RECOVERY are mutually exclusive: one build owns only one update path"
#endif

// Every app image carries this literal. The boot check looks for it even when
// /firmware.force skips the metadata sidecar, so a wrong-board image cannot be
// installed from a card just because its metadata was bypassed.
#define ECHOES_FW_BOARD_MARKER "ECHOES_SD_BOARD=" ECHOES_BOARD_ID

// The portal can stage an image on the SD card when the board has either the
// network-OTA path (N8/V2) or the LITE hand-off (N4). The apply endpoints only
// write the marker; the actual flash stays in updatefromSD()/the updater.
#if ECHOES_OTA || ECHOES_SD_RECOVERY
#define ECHOES_FW_STAGE 1
#else
#define ECHOES_FW_STAGE 0
#endif

// If the build flags ever omit the human-readable name, show the ID rather than an empty
// field. The mapping is deliberately explicit: the board ID is the stable contract.
static inline const char *echoes_board_name()
{
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n8") == 0)
        return "Echoes V1 (N8)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n4") == 0)
        return "Echoes V1 (N4)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n4-lite") == 0)
        return "Echoes V1 (N4 LITE)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v2") == 0)
        return "Echoes V2";
    return ECHOES_BOARD_ID;
}

#endif // ECHOES_FIRMWARE_IDENTITY_H
