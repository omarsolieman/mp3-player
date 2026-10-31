/* Message handling for the app's page, replacing the stock page's reply handler. */
#include "yp3.h"

int view_page_create(uint16_t page);

/* Message layout (from the stock handlers): +0 u16 target page, +2 u16 type, +6 u16 subtype,
 * +12 u16 new page for a page change. Only "change page" (type 1, subtype 2) matters to an app;
 * the presenter's data updates for the stock Alarm page are ignored. Same logic as 0xD4AF2C. */
void yp3_reply(const uint8_t *msg)
{
    uint16_t type = *(const uint16_t *)(msg + 2);
    uint16_t sub = *(const uint16_t *)(msg + 6);
    uint16_t page = *(const uint16_t *)(msg + 12);
    if (type == 1 && sub == 2 && (uint16_t)(page - 1) < 0x50)
        view_page_create(page);
}
