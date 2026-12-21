#ifndef BRO_BROWSER_UI_AI_SPINNER_H_
#define BRO_BROWSER_UI_AI_SPINNER_H_

#include "base/time/time.h"
#include "base/timer/timer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace bro {

// Apple Intelligence thinking: a ring whose purple-to-pink spectrum turns,
// in a soft aura that breathes. Animated while started.
class AiSpinner : public views::View {
  METADATA_HEADER(AiSpinner, views::View)

 public:
  // The ring's diameter; the aura takes kAura more around it.
  static constexpr int kAura = 5;

  explicit AiSpinner(int diameter = 14);
  AiSpinner(const AiSpinner&) = delete;
  AiSpinner& operator=(const AiSpinner&) = delete;
  ~AiSpinner() override;

  void Start();
  void Stop();
  bool running() const { return timer_.IsRunning(); }

  // The spectrum's color at `t` (0..1, wrapping), shifted by `phase` (in
  // turns): for other things that think along (the divider's line).
  static SkColor4f Spectrum(float t, float phase = 0);
  // How far the animation is, in seconds since it started.
  float Seconds() const;

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  const int diameter_;
  base::TimeTicks start_;
  base::RepeatingTimer timer_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_AI_SPINNER_H_
