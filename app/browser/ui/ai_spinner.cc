#include "bro/browser/ui/ai_spinner.h"

#include <array>
#include <cmath>

#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "third_party/skia/include/core/SkMatrix.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/point_f.h"

namespace bro {

namespace {

// Violet, magenta, pink, indigo: Apple Intelligence's purples.
constexpr std::array<SkColor4f, 4> kSpectrum = {{
    {0.55f, 0.36f, 0.96f, 1},  // #8B5CF6
    {0.85f, 0.27f, 0.94f, 1},  // #D946EF
    {0.96f, 0.45f, 0.71f, 1},  // #F472B6
    {0.39f, 0.40f, 0.95f, 1},  // #6366F1
}};

SkColor4f Mix(const SkColor4f& a, const SkColor4f& b, float t) {
  return {a.fR + (b.fR - a.fR) * t, a.fG + (b.fG - a.fG) * t,
          a.fB + (b.fB - a.fB) * t, a.fA + (b.fA - a.fA) * t};
}

}  // namespace

AiSpinner::AiSpinner(int diameter) : diameter_(diameter) {
  SetCanProcessEventsWithinSubtree(false);
}

AiSpinner::~AiSpinner() = default;

void AiSpinner::Start() {
  if (timer_.IsRunning()) {
    return;
  }
  start_ = base::TimeTicks::Now();
  // 60 frames a second while it thinks.
  timer_.Start(FROM_HERE, base::Milliseconds(16),
               base::BindRepeating(&AiSpinner::SchedulePaint,
                                   base::Unretained(this)));
  SchedulePaint();
}

void AiSpinner::Stop() {
  timer_.Stop();
  SchedulePaint();
}

float AiSpinner::Seconds() const {
  return start_.is_null()
             ? 0
             : static_cast<float>((base::TimeTicks::Now() - start_)
                                      .InSecondsF());
}

// static
SkColor4f AiSpinner::Spectrum(float t, float phase) {
  float x = std::fmod(t + phase, 1.0f);
  if (x < 0) {
    x += 1;
  }
  const float scaled = x * kSpectrum.size();
  const size_t i = static_cast<size_t>(scaled) % kSpectrum.size();
  return Mix(kSpectrum[i], kSpectrum[(i + 1) % kSpectrum.size()],
             scaled - std::floor(scaled));
}

gfx::Size AiSpinner::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(diameter_ + 2 * kAura, diameter_ + 2 * kAura);
}

void AiSpinner::OnPaint(gfx::Canvas* canvas) {
  const float seconds = Seconds();
  const gfx::PointF center(width() / 2.0f, height() / 2.0f);
  const float radius = diameter_ / 2.0f - 1;

  // The aura: the spectrum's current color, breathing (1.6 s).
  const float breath = 0.5f + 0.5f * std::sin(seconds * 2 * M_PI / 1.6f);
  SkColor4f glow = Spectrum(0, seconds * 0.35f);
  const std::array<SkColor4f, 3> aura = {
      SkColor4f{glow.fR, glow.fG, glow.fB, 0.28f + 0.22f * breath},
      SkColor4f{glow.fR, glow.fG, glow.fB, 0.12f * breath},
      SkColor4f{glow.fR, glow.fG, glow.fB, 0}};
  const std::array<SkScalar, 3> aura_stops = {0.45f, 0.75f, 1.0f};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(cc::PaintShader::MakeRadialGradient(
      SkPoint::Make(center.x(), center.y()), radius + kAura, aura.data(),
      aura_stops.data(), aura.size(), SkTileMode::kClamp));
  canvas->DrawCircle(center, radius + kAura, flags);

  // The ring: the spectrum around it, turning (one turn a second), its
  // colors drifting.
  std::array<SkColor4f, 9> ring;
  std::array<SkScalar, 9> stops;
  for (size_t i = 0; i < ring.size(); ++i) {
    stops[i] = static_cast<float>(i) / (ring.size() - 1);
    ring[i] = Spectrum(stops[i], seconds * 0.15f);
  }
  // A tail: the ring fades out behind its head.
  ring.front().fA = 0.15f;
  SkMatrix rotation;
  rotation.setRotate(seconds * 360.0f, center.x(), center.y());
  cc::PaintFlags ring_flags;
  ring_flags.setAntiAlias(true);
  ring_flags.setStyle(cc::PaintFlags::kStroke_Style);
  ring_flags.setStrokeWidth(2.2f);
  ring_flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
  ring_flags.setShader(cc::PaintShader::MakeSweepGradient(
      center.x(), center.y(), ring.data(), stops.data(), ring.size(),
      SkTileMode::kClamp, 0, 360, SkGradient::Interpolation(), 0,
      &rotation));
  canvas->DrawCircle(center, radius, ring_flags);
}

BEGIN_METADATA(AiSpinner)
END_METADATA

}  // namespace bro
