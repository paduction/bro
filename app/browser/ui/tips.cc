#include "bro/browser/ui/tips.h"

#include <algorithm>
#include <utility>

#include "base/command_line.h"
#include "base/values.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/prompt_parts.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/view.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// One tip a day at most (a day: from one session to the next one).
constexpr base::TimeDelta kBetweenTips = base::Hours(20);
// The bubble: 272 px, 14 px from the sidebar's edge; it leaves by itself
// after a while.
constexpr int kWidth = 272;
constexpr int kGap = 14;
constexpr base::TimeDelta kLifetime = base::Seconds(45);

// The tip shown in some window (one at a time).
Tips* g_showing = nullptr;

const char* Key(TipId id) {
  switch (id) {
    case TipId::kFavoriteGroup:
      return "favorite_group";
    case TipId::kFavoritePages:
      return "favorite_pages";
    case TipId::kSplit:
      return "split";
    case TipId::kTidy:
      return "tidy";
    case TipId::kCommandBar:
      return "command_bar";
  }
  return "";
}

std::unique_ptr<views::Label> MakeText(std::u16string text,
                                       int size_delta,
                                       gfx::Font::Weight weight,
                                       SkColor color) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  // The card is drawn by its frame, on a see-through layer.
  label->SetSubpixelRenderingEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  label->SetLineHeight(17);
  return label;
}

// The tip's mark: Bro's sparkle in blue.
class TipGlyph : public views::View {
  METADATA_HEADER(TipGlyph, views::View)

 public:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(16, 16);
  }
  void OnPaint(gfx::Canvas* canvas) override {
    PaintIcon(canvas, Icon::kSparkle, gfx::RectF(0, 0, 16, 16), kBroBlue);
  }
};

BEGIN_METADATA(TipGlyph)
END_METADATA

}  // namespace

Tips::Tips(views::View* sidebar, PrefService* prefs)
    : sidebar_(sidebar), prefs_(prefs) {}

Tips::~Tips() {
  Close();
}

// static
bool Tips::IsTest() {
  return base::CommandLine::ForCurrentProcess()->HasSwitch("bro-tips-test");
}

bool Tips::Seen(TipId id) const {
  const auto& seen = prefs_->GetList(spaces::kTipsSeenPref);
  return std::ranges::any_of(seen, [&](const base::Value& value) {
    return value.is_string() && value.GetString() == Key(id);
  });
}

void Tips::MarkSeen(TipId id) {
  if (!Seen(id)) {
    ScopedListPrefUpdate(prefs_, spaces::kTipsSeenPref)->Append(Key(id));
  }
}

bool Tips::CanShow(TipId id) const {
  if (g_showing || !sidebar_->GetWidget() ||
      !sidebar_->GetWidget()->IsVisible()) {
    return false;
  }
  if (IsTest()) {
    return true;
  }
  return prefs_->GetBoolean(spaces::kTipsEnabledPref) &&
         prefs_->GetBoolean(spaces::kOnboardingDonePref) && !Seen(id) &&
         base::Time::Now() - prefs_->GetTime(spaces::kTipsLastPref) >=
             kBetweenTips &&
         sidebar_->GetWidget()->IsActive();
}

void Tips::Show(TipId id,
                base::RepeatingCallback<views::View*()> anchor,
                TipContent content) {
  if (!CanShow(id) || !anchor.Run()) {
    return;
  }
  MarkSeen(id);
  prefs_->SetTime(spaces::kTipsLastPref, base::Time::Now());
  shown_ = id;
  Open(std::move(anchor), std::move(content));
}

bool Tips::ShowNotice(TipContent content) {
  if (g_showing || !sidebar_->GetWidget() ||
      !sidebar_->GetWidget()->IsVisible()) {
    return false;
  }
  shown_ = std::nullopt;
  Open(base::BindRepeating([](views::View* sidebar) { return sidebar; },
                           base::Unretained(sidebar_.get())),
       std::move(content));
  return true;
}

void Tips::Open(base::RepeatingCallback<views::View*()> anchor,
                TipContent content) {
  const bool dark = sidebar_->GetColorProvider() &&
                    color_utils::IsDark(sidebar_->GetColorProvider()->GetColor(
                        ui::kColorWindowBackground));
  const SkColor text = dark ? tokens::kTextDark : tokens::kTextLight;
  const SkColor secondary =
      dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;

  auto contents = std::make_unique<views::View>();
  contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), 8));
  auto* header = contents->AddChildView(std::make_unique<views::View>());
  auto* header_layout =
      header->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
  header_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  header->AddChildView(std::make_unique<TipGlyph>());
  header_layout->SetFlexForView(
      header->AddChildView(MakeText(std::move(content.title), 0,
                                    gfx::Font::Weight::SEMIBOLD, text)),
      1);
  contents->AddChildView(MakeText(std::move(content.text), -1,
                                  gfx::Font::Weight::NORMAL, secondary));

  auto* buttons = contents->AddChildView(std::make_unique<views::View>());
  buttons->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::TLBR(4, 0, 0, 0),
      8));
  run_ = std::move(content.run);
  const bool has_action = !content.action.empty() && run_;
  if (has_action) {
    buttons->AddChildView(std::make_unique<PromptButton>(
        std::move(content.action), /*primary=*/true,
        base::BindRepeating(&Tips::OnAction, base::Unretained(this))));
  }
  buttons->AddChildView(std::make_unique<PromptButton>(
      Tr(u"Compris"), /*primary=*/!has_action,
      base::BindRepeating(&Tips::Close, base::Unretained(this))));

  auto frame =
      std::make_unique<PopoverFrame>(std::move(contents), 14, gfx::Insets(14));
  const gfx::Size size = frame->CardSize(kWidth);
  anchor_ = std::move(anchor);
  widget_ = ShowPopover(sidebar_->GetWidget(), std::move(frame),
                        gfx::Rect(size), /*activatable=*/false, "BroTip");
  g_showing = this;
  shown_at_ = base::TimeTicks::Now();
  Follow();
  follow_timer_.Start(FROM_HERE, base::Milliseconds(200),
                      base::BindRepeating(&Tips::Follow,
                                          base::Unretained(this)));
}

void Tips::Follow() {
  views::View* anchor = widget_ ? anchor_.Run() : nullptr;
  if (!anchor || !anchor->IsDrawn() || !sidebar_->IsDrawn() ||
      base::TimeTicks::Now() - shown_at_ > kLifetime) {
    Close();
    return;
  }
  // Its rows where they show (a rebuilt list is laid out at the next frame).
  sidebar_->GetWidget()->LayoutRootViewIfNecessary();
  // To the sidebar's right, across from the anchor (its middle), inside
  // the window.
  const gfx::Rect window = sidebar_->GetWidget()->GetWindowBoundsInScreen();
  const gfx::Rect side = sidebar_->GetBoundsInScreen();
  const gfx::Rect at = anchor->GetBoundsInScreen();
  const gfx::Size size =
      static_cast<PopoverFrame*>(widget_->GetContentsView())->CardSize(kWidth);
  int y = shown_ ? at.CenterPoint().y() - size.height() / 2 : side.bottom();
  y = std::clamp(y, window.y() + 12,
                 std::max(window.y() + 12, window.bottom() - 12 - size.height()));
  const gfx::Rect bounds =
      PopoverWindowBounds(gfx::Rect(side.right() + kGap, y, size.width(),
                                    size.height()));
  if (widget_->GetWindowBoundsInScreen() != bounds) {
    widget_->SetBounds(bounds);
  }
  // Its arrow toward the anchor.
  static_cast<PopoverFrame*>(widget_->GetContentsView())
      ->SetLeftArrow(shown_ ? std::make_optional(at.CenterPoint().y() - y)
                            : std::nullopt);
}

void Tips::OnAction() {
  base::OnceClosure run = std::move(run_);
  Close();
  if (run) {
    std::move(run).Run();
  }
}

void Tips::Done(TipId id) {
  MarkSeen(id);
  if (widget_ && shown_ == id) {
    Close();
  }
}

void Tips::Close() {
  follow_timer_.Stop();
  if (g_showing == this) {
    g_showing = nullptr;
  }
  if (widget_) {
    motion::FadeOut(std::move(widget_));
  }
  anchor_.Reset();
  run_.Reset();
}

}  // namespace bro
