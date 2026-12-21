#ifndef BRO_RENDERER_WEBKIT_REFUSAL_MESSAGE_H_
#define BRO_RENDERER_WEBKIT_REFUSAL_MESSAGE_H_

namespace bro::webkit {

// The console messages (verbose: hidden unless asked for) by which a page's
// process tells the browser that it was refused Widevine, right after a click
// or a key, or not. As cookie_accept.js does: no line of Chromium to change
// for it. A page could write the same: at most, it is looked at, and only a
// player that doesn't start gets the offer (ui/webkit_offer.h).
inline constexpr char kRefusedMessage[] = "bro-widevine: refused";
inline constexpr char kRefusedAfterClickMessage[] =
    "bro-widevine: refused after a click";

}  // namespace bro::webkit

#endif  // BRO_RENDERER_WEBKIT_REFUSAL_MESSAGE_H_
