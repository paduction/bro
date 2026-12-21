#ifndef BRO_BROWSER_UI_MOTION_H_
#define BRO_BROWSER_UI_MOTION_H_

#include <memory>
#include <vector>

#include "base/functional/callback.h"
#include "base/time/time.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/vector2d.h"

namespace views {
class BubbleDialogDelegate;
class Button;
class View;
class Widget;
}  // namespace views

// Bro's movements, the same everywhere: short, slowing down at the end, what
// leaves faster than what comes. None when macOS asks to reduce them. The
// layers they need go as soon as they end.
namespace bro::motion {

// What leaves.
inline constexpr base::TimeDelta kOut = base::Milliseconds(100);
// A panel, a menu, a page that comes.
inline constexpr base::TimeDelta kIn = base::Milliseconds(170);
// What moves within the window (the rows of the tabs).
inline constexpr base::TimeDelta kMove = base::Milliseconds(220);

// `view` (laid out) fades in, from `from` away to its place.
void Enter(views::View* view,
           const gfx::Vector2d& from,
           base::TimeDelta duration = kIn);
// Several at once, as one.
void EnterTogether(const std::vector<views::View*>& views,
                   const gfx::Vector2d& from,
                   base::TimeDelta duration = kIn);
// `view` fades in, growing a little around `pivot` (its coordinates).
void Grow(views::View* view,
          const gfx::PointF& pivot,
          base::TimeDelta duration = kIn);

// `button`'s hover comes and goes in a fade: it paints its tint as Part() of
// its hover_animation().
void FadeHover(views::Button* button);
SkColor Part(SkColor color, double part);

// A whole window (motion_mac.mm): `widget`, about to be shown, fades in...
void FadeIn(views::Widget* widget);
// ...or out, then is deleted, then `after` runs. It stops at once from
// taking events, the keyboard goes back to its parent, and its views paint
// no more: what they refer to may go. It is never deleted within this call:
// one of its views' events may close it.
void FadeOut(std::unique_ptr<views::Widget> widget,
             base::OnceClosure after = base::OnceClosure());
// The same for a bubble, its delegate deleted after it.
void FadeOut(std::unique_ptr<views::Widget> widget,
             std::unique_ptr<views::BubbleDialogDelegate> delegate);

}  // namespace bro::motion

#endif  // BRO_BROWSER_UI_MOTION_H_
