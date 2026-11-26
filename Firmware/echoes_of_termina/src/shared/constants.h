#if !defined(PROJECT_GLOBAL_CONSTANTS)
#define PROJECT_GLOBAL_CONSTANTS

//* Multiplier to convert microseconds to seconds.
#define one_second_in_microseconds 1000000ULL

//* Local time zone for the clock and the alarm.
//*
//* POSIX TZ string (used by configTzTime/newlib) plus the IANA name the console
//* uses with Intl.DateTimeFormat. Both default to Brazil (UTC-3, no DST since
//* 2019); override with -DECHOES_TZ=... / -DECHOES_TZ_NAME=... for another site.
#ifndef ECHOES_TZ
#define ECHOES_TZ "<-03>3"
#endif
#ifndef ECHOES_TZ_NAME
#define ECHOES_TZ_NAME "America/Sao_Paulo"
#endif

static const char *server_certificate =
    "-----BEGIN CERTIFICATE-----r\n"
    "ADDYOURSERVERCERTIFICATESHERE\r\n"
    "-----END CERTIFICATE-----\r\n";

#endif // PROJECT_GLOBAL_CONSTANTS
