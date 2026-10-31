/* Diagnostic: the hook lands here and immediately calls the stock Ebook list page.
 * If Ebook behaves exactly like stock with this build, code at 0xDC4000 runs fine. */
#include "yp3.h"

int page_ebook_list_create(void);

static int app_main(void)
{
    return page_ebook_list_create();
}

YP3_APP("Passthrough", app_main);
