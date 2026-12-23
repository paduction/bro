#include "bro/browser/ui/pip_dock.h"

#include <utility>

#include "base/task/sequenced_task_runner.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/video_pip.h"
#include "cc/paint/paint_flags.h"
#include "components/prefs/pref_service.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

constexpr float kRadius = 10;
// var(--sel): white at 92 % (light), 11 % (dark); var(--selsh).
constexpr SkColor kCardLight = SkColorSetARGB(0xEB, 0xFF, 0xFF, 0xFF);
constexpr SkColor kCardDark = SkColorSetARGB(0x1C, 0xFF, 0xFF, 0xFF);

}  // namespace

// What the PiP window holds: its link to the card.
class PipDockCard::Dock : public PipDock {
 public:
  Dock(base::WeakPtr<PipDockCard> card, PipDockClient* client)
      : card_(std::move(card)), client_(client) {}
  ~Dock() override {
    if (card_) {
      card_->Detach(client_);
    }
  }

  // PipDock:
  void Show(bool audio) override {
    if (card_) {
      card_->Show(client_, audio);
    }
  }
  void Hide() override {
    if (card_) {
      card_->Hide(client_);
    }
  }
  gfx::Rect GetBounds() const override {
    return card_ && card_->client_ == client_ ? card_->GetCardBounds()
                                              : gfx::Rect();
  }
  gfx::NativeView GetParentView() const override {
    return card_ && card_->GetWidget() ? card_->GetWidget()->GetNativeView()
                                       : gfx::NativeView();
  }
  bool IsDark() const override { return card_ && card_->IsDark(); }
  SkColor GetAccent() const override {
    return card_ ? card_->accent_.Run() : SK_ColorBLUE;
  }
  bool IsPreferred() const override {
    // Asked for on the page in sight (VideoPip): a window, this time.
    if (TakeNextPipFloats()) {
      return false;
    }
    return card_ && card_->prefs_->GetBoolean(spaces::kPipDockedPref);
  }
  void SetPreferred(bool docked) override {
    if (card_) {
      card_->prefs_->SetBoolean(spaces::kPipDockedPref, docked);
    }
  }

 private:
  base::WeakPtr<PipDockCard> card_;
  const raw_ptr<PipDockClient> client_;
};

PipDockCard::PipDockCard(PrefService* prefs,
                         base::RepeatingCallback<SkColor()> accent)
    : prefs_(prefs), accent_(std::move(accent)) {
  SetVisible(false);
}

PipDockCard::~PipDockCard() {
  // The window floats again.
  if (PipDockClient* client = std::exchange(client_, nullptr)) {
    client->OnPipDockChanged();
  }
}

std::unique_ptr<PipDock> PipDockCard::Attach(PipDockClient* client) {
  if (client_ && client_ != client) {
    PipDockClient* previous = std::exchange(client_, nullptr);
    shown_ = false;
    previous->OnPipDockChanged();
  }
  client_ = client;
  return std::make_unique<Dock>(weak_factory_.GetWeakPtr(), client);
}

int PipDockCard::GetHeightForCardWidth(int width) const {
  return PipDockHeight(width, audio_);
}

void PipDockCard::SetAvailable(bool available) {
  if (available_ != available) {
    available_ = available;
    Changed();
  }
}

void PipDockCard::OnAccentChanged() {
  if (HasPlayer()) {
    Changed();
  }
}

void PipDockCard::Show(PipDockClient* client, bool audio) {
  if (client != client_ || (shown_ && audio_ == audio)) {
    return;
  }
  shown_ = true;
  audio_ = audio;
  // The sidebar makes room.
  if (parent()) {
    parent()->InvalidateLayout();
  }
  Changed();
}

void PipDockCard::Hide(PipDockClient* client) {
  if (client != client_ || !shown_) {
    return;
  }
  shown_ = false;
  if (parent()) {
    parent()->InvalidateLayout();
  }
}

void PipDockCard::Detach(PipDockClient* client) {
  if (client != client_) {
    return;
  }
  client_ = nullptr;
  shown_ = false;
  if (parent()) {
    parent()->InvalidateLayout();
  }
}

gfx::Rect PipDockCard::GetCardBounds() const {
  if (!HasPlayer() || !available_ || !IsDrawn() || !GetWidget() ||
      width() <= 0 || height() <= 0) {
    return gfx::Rect();
  }
  return GetBoundsInScreen();
}

bool PipDockCard::IsDark() const {
  return GetColorProvider() &&
         color_utils::IsDark(
             GetColorProvider()->GetColor(ui::kColorWindowBackground));
}

void PipDockCard::OnPaint(gfx::Canvas* canvas) {
  const bool dark = IsDark();
  const gfx::RectF card(GetLocalBounds());
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (!dark) {
    // 0 1px 2px oklch(0 0 0 / 0.08), then the 0.5px ring.
    flags.setColor(SkColorSetARGB(0x10, 0, 0, 0));
    canvas->DrawRoundRect(card + gfx::Vector2dF(0, 1), kRadius, flags);
  }
  flags.setColor(dark ? kCardDark : kCardLight);
  canvas->DrawRoundRect(card, kRadius, flags);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(1);
  flags.setColor(dark ? tokens::kHairDark : SkColorSetARGB(0x0F, 0, 0, 0));
  gfx::RectF ring = card;
  ring.Inset(0.5f);
  canvas->DrawRoundRect(ring, kRadius - 0.5f, flags);
}

void PipDockCard::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  Changed();
}

void PipDockCard::OnThemeChanged() {
  views::View::OnThemeChanged();
  Changed();
}

void PipDockCard::VisibilityChanged(views::View* starting_from,
                                    bool is_visible) {
  Changed();
}

void PipDockCard::AddedToWidget() {
  widget_observation_.Observe(GetWidget());
}

void PipDockCard::RemovedFromWidget() {
  widget_observation_.Reset();
  Changed();
}

void PipDockCard::OnWidgetBoundsChanged(views::Widget* widget,
                                        const gfx::Rect& new_bounds) {
  Changed();
}

void PipDockCard::Changed() {
  if (!client_ || notify_pending_) {
    return;
  }
  notify_pending_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&PipDockCard::NotifyClient,
                                weak_factory_.GetWeakPtr()));
}

void PipDockCard::NotifyClient() {
  notify_pending_ = false;
  if (client_) {
    client_->OnPipDockChanged();
  }
}

BEGIN_METADATA(PipDockCard)
END_METADATA

}  // namespace bro
