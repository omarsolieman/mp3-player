/* Message handling for the home page (page 1) in `build.py --home` builds, replacing the stock
 * page_home_event_reply 0xD5196C (see notes/home.md). Linked into every build, but only referenced by
 * home-screen apps, so --gc-sections drops it elsewhere.
 *
 * Stock behaviour (msg +2 u16 type/ctrl group, +4 u16 ctrl, +6 u16 subtype, +12 u16 new page):
 *   type 1 sub 2 -> view_page_create(page) if 1..0x50   (0xD51824; leaving home from a grp-1 event)
 *   type 2 sub 2 -> view_page_create(page)              (0xD51888; leaving home after a tap, grp 2)
 *   type 2 sub 4 -> toggle the two home tabs            (0xD518C0; reply to a swipe, see pstr_page1_process)
 *   type 1 sub 4, type 3 sub 3, any other type          -> log only
 * Global messages (status icons, tips, popups, type 0xD/0xE page changes) never reach this handler:
 * view_page_msg_analysis 0xD47CA4 handles them before it indexes the reply table. */
#include "yp3.h"

int view_page_create(uint16_t page);

/* Called for type 2 / subtype 4 (the presenter's answer to a home swipe). Home apps override it. */
__attribute__((weak)) void yp3_home_toggle(void) {}

void yp3_home_reply(const uint8_t *msg)
{
    uint16_t type = *(const uint16_t *)(msg + 2);
    uint16_t sub = *(const uint16_t *)(msg + 6);
    uint16_t page = *(const uint16_t *)(msg + 12);
    if (sub == 2 && (type == 1 || type == 2)) {
        if ((uint16_t)(page - 1) < 0x50)   /* stock checks the range for type 1 only; the presenter only
                                              sends valid pages, and view_page_create cleans before it
                                              rejects an unknown one */
            view_page_create(page);
    } else if (type == 2 && sub == 4) {
        yp3_home_toggle();
    }
}
