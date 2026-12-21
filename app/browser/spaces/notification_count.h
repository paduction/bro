#ifndef BRO_BROWSER_SPACES_NOTIFICATION_COUNT_H_
#define BRO_BROWSER_SPACES_NOTIFICATION_COUNT_H_

#include <string_view>

namespace bro::spaces {

// The count of new things a page puts in its title, as sites do for their
// tab: "(3) YouTube", "Boîte de réception (12) - … - Gmail", "(1) WhatsApp",
// "* Slack | …" (unread, no count: 1). 0 when there is none.
//
// A number in parentheses elsewhere ("Film (1977) - Wikipédia") counts too:
// what shows news is the count going up (SpacesController), and a title
// like that one does not change.
int NotificationCount(std::u16string_view title);

}  // namespace bro::spaces

#endif  // BRO_BROWSER_SPACES_NOTIFICATION_COUNT_H_
