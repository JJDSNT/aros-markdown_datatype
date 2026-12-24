#ifndef MARKDOWN_LINK_H
#define MARKDOWN_LINK_H

#include "amdt_action.h"

/* Hands a link that leaves the document to openurl.library, after the user
 * followed it and never otherwise. Returns at once: a process of its own does
 * it, as the caller may be input.device. It tells the user, in a requester, if
 * the library is missing or could start nothing. Any other navigation, and an
 * address that is refused (amdt_action_address()), do nothing. FALSE: nothing
 * was started; TRUE also while the last one still runs. */
BOOL OpenLink(const amdt_navigation *link);

#endif
