/* Time source for TOTP. All clock access is in vault_time.c. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Seconds since 1970-01-01 00:00 UTC for a proleptic Gregorian date/time (year >= 1970). */
uint32_t vault_civil_to_unix(uint32_t year, uint32_t month, uint32_t day,
                             uint32_t hour, uint32_t minute, uint32_t second);

/* Current Unix time (UTC). The player clock is local time, so the vault's UTC offset (minutes,
 * east of UTC positive, e.g. +420 for WIB) is subtracted. Returns false when there is no
 * plausible clock reading ("No clock" in the UI). */
bool vault_unix_time(int32_t utc_offset_min, uint32_t *out);

/* The raw player clock (local time) as day, month, hour, minute, second, shown next to the code so
 * a wrong clock is easy to spot. Returns false when there is no plausible clock reading. */
bool vault_local_clock(uint8_t out[5]);
