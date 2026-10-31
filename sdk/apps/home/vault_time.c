/* Time source for TOTP.
 *
 * Device: the firmware's software clock, read with clock_get() (0xD5DFF8, sdk/syms/research.txt,
 * notes/research.md section 3, high confidence, static analysis only). It copies a 10-byte cache
 * that is ticked every second and re-synced from /dev/rtc every minute; the stock status bar reads
 * it from the view task too. The clock holds LOCAL time with a 2-digit year (26 = 2026).
 * The presenter sets 2022-09-01 08:00 when the RTC reads year 0, so years before 2024 are treated
 * as "clock not set". */
#include "vault_time.h"

uint32_t vault_civil_to_unix(uint32_t y, uint32_t m, uint32_t d, uint32_t hh, uint32_t mm, uint32_t ss)
{
    /* days_from_civil (H. Hinnant), unsigned form valid for years >= 1970 */
    y -= m <= 2;
    uint32_t era = y / 400, yoe = y - era * 400;
    uint32_t doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    uint32_t days = era * 146097 + doe - 719468;
    return days * 86400u + hh * 3600u + mm * 60u + ss;
}

#ifndef VAULT_HOST
struct rtc_time {               /* rtc_time_t, 10 bytes */
    uint16_t year;              /* +0 two digits: 26 = 2026 */
    uint8_t month;              /* +2 1..12 */
    uint8_t day;                /* +3 1..31 */
    uint16_t weekday;           /* +4 */
    uint8_t hour;               /* +6 */
    uint8_t minute;             /* +7 */
    uint8_t second;             /* +8 */
    uint8_t pad;
};
_Static_assert(__builtin_offsetof(struct rtc_time, hour) == 6, "rtc_time.hour");
_Static_assert(__builtin_offsetof(struct rtc_time, second) == 8, "rtc_time.second");

void clock_get(struct rtc_time *out);

static bool read_clock(struct rtc_time *t)
{
    clock_get(t);
    return !(t->year < 24 || t->year > 99 || t->month < 1 || t->month > 12 || t->day < 1 ||
             t->day > 31 || t->hour > 23 || t->minute > 59 || t->second > 59);
}

bool vault_local_clock(uint8_t out[5])
{
    struct rtc_time t = { 0 };
    if (!read_clock(&t)) return false;
    out[0] = t.day; out[1] = t.month; out[2] = t.hour; out[3] = t.minute; out[4] = t.second;
    return true;
}

bool vault_unix_time(int32_t utc_offset_min, uint32_t *out)
{
    struct rtc_time t = { 0 };
    if (!read_clock(&t)) return false;
    int64_t local = vault_civil_to_unix(2000u + t.year, t.month, t.day, t.hour, t.minute, t.second);
    int64_t utc = local - (int64_t)utc_offset_min * 60;
    if (utc <= 0 || utc > 0xFFFFFFFFll) return false;
    *out = (uint32_t)utc;
    return true;
}
#endif
