//? ------------------------------------------------------------------------------------------
//*! Firmware identity — one source for the board, version and update capability that the
//*  console, /api/info and the release manifest generator all report.
//*!
//*  Every value is a build flag (platformio.ini), not something inferred at runtime. A board
//*  ID has to distinguish boards that share a pinout but not a flash layout: Echoes V1
//*  N8R2, Echoes V1 N4 and Echoes V1 N16 are the same PCB with different modules.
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

// If the build flags ever omit the human-readable name, show the ID rather than an empty
// field. The mapping is deliberately explicit: the board ID is the stable contract.
static inline const char *echoes_board_name()
{
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n8r2") == 0)
        return "Echoes V1 (N8R2)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n4") == 0)
        return "Echoes V1 (N4)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v1-n16") == 0)
        return "Echoes V1 (N16)";
    if (strcmp(ECHOES_BOARD_ID, "echoes-v2") == 0)
        return "Echoes V2";
    if (strcmp(ECHOES_BOARD_ID, "marajoara-v3") == 0)
        return "Marajoara V3";
    return ECHOES_BOARD_ID;
}

#endif // ECHOES_FIRMWARE_IDENTITY_H
