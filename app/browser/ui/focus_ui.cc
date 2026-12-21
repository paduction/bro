#include "bro/browser/ui/focus_ui.h"

#include <algorithm>
#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_popover.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/sidebar_hide.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"

namespace bro {

namespace {

using focus::Phase;
using focus::Session;

constexpr int kPillHeight = 28;
// The pill's top, below the window's top edge (over the page's).
constexpr int kPillTop = 14;

const gfx::FontList& PillFont() {
  static const base::NoDestructor<gfx::FontList> font(
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD));
  return *font;
}

// "18:32".
std::u16string Clock(base::TimeDelta left) {
  const int64_t seconds = std::max<int64_t>(0, left.InSeconds());
  std::u16string clock = base::NumberToString16(seconds / 60) + u":";
  if (seconds % 60 < 10) {
    clock += u"0";
  }
  return clock + base::NumberToString16(seconds % 60);
}

}  // namespace

// "● Focus · 18:32": a dot of the phase's color, then where it stands.
class FocusWindow::Pill : public views::Button {
  METADATA_HEADER(Pill, views::Button)

 public:
  Pill(PressedCallback callback, SkColor accent)
      : views::Button(std::move(callback)), accent_(accent) {
    SetInstallFocusRingOnFocus(false);
  }

  // Whether its width changed.
  bool Update() {
    const Session& session = Session::Get();
    std::u16string text;
    switch (session.phase()) {
      case Phase::kFocus:
        text = session.IsTimed()
                   ? Tr(u"Focus · $1", {Clock(session.Remaining())})
                   : Tr(u"Focus");
        dot_ = accent_;
        break;
      case Phase::kBreak:
        text = Tr(u"Pause · $1", {Clock(session.Remaining())});
        dot_ = SkColorSetRGB(0x30, 0xA4, 0x6C);
        break;
      case Phase::kBreakOver:
        text = Tr(u"Pause terminée · Reprendre");
        dot_ = SkColorSetRGB(0xF5, 0xA6, 0x23);
        break;
      case Phase::kOff:
        break;
    }
    const bool resized =
        gfx::GetStringWidth(text, PillFont()) !=
        gfx::GetStringWidth(text_, PillFont());
    text_ = std::move(text);
    SetTooltipText(Tr(u"Mode focus"));
    GetViewAccessibility().SetName(text_);
    SchedulePaint();
    return resized;
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(14 + 8 + 8 + gfx::GetStringWidth(text_, PillFont()) + 14,
                     kPillHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(SkColorSetA(SK_ColorWHITE, 0x1A));
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.0f,
                            flags);
    }
    flags.setColor(dot_);
    canvas->DrawCircle(gfx::PointF(14 + 4, height() / 2.0f), 4, flags);
    canvas->DrawStringRectWithFlags(
        text_, PillFont(), SK_ColorWHITE,
        gfx::Rect(14 + 8 + 8, 0, width() - 30, height()),
        gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  const SkColor accent_;
  SkColor dot_ = SK_ColorWHITE;
  std::u16string text_;
};

BEGIN_METADATA(FocusWindow, Pill)
END_METADATA

FocusWindow::FocusWindow(BrowserView* browser_view,
                         SidebarHide* sidebar_hide,
                         SpacesController* controller)
    : browser_view_(browser_view),
      sidebar_hide_(sidebar_hide),
      controller_(controller) {
  session_subscription_ = Session::Get().AddObserver(
      base::BindRepeating(&FocusWindow::Update, base::Unretained(this)));
  period_end_subscription_ = Session::Get().AddPeriodEndObserver(
      base::BindRepeating(&FocusWindow::OnPeriodEnd, base::Unretained(this)));
  StartTest();
  // A window opened during a focus joins it.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&FocusWindow::Update, weak_factory_.GetWeakPtr()));
}

FocusWindow::~FocusWindow() {
  pill_ = nullptr;
  pill_frame_ = nullptr;
  pill_widget_.reset();
}

void FocusWindow::StartTest() {
  // Development aid: --bro-focus-test=ACTION:S;... (the first window), after
  // S seconds: "start" (the chosen length), "edge" and "away" (the pointer at
  // the left edge, then far from it), "menu", "skip", "stop", "log".
  static bool started = false;
  const std::string script =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-focus-test");
  if (started || script.empty()) {
    return;
  }
  started = true;
  for (std::string_view step : base::SplitStringPiece(
           script, ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const std::vector<std::string> parts = base::SplitString(
        step, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    int seconds = 0;
    if (parts.size() != 2 || !base::StringToInt(parts[1], &seconds)) {
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<FocusWindow> self, std::string action) {
              if (!self) {
                return;
              }
              Session& session = Session::Get();
              auto move = [&](int x) {
                ui::MouseEvent event(ui::EventType::kMouseMoved,
                                     gfx::Point(x, 300), gfx::Point(x, 300),
                                     base::TimeTicks::Now(), 0, 0);
                self->sidebar_hide_->OnEvent(event);
              };
              if (action == "start") {
                self->Toggle();
              } else if (action == "edge") {
                move(2);
              } else if (action == "away") {
                move(900);
              } else if (action == "menu") {
                self->ShowMenu();
              } else if (action == "skip") {
                session.SkipBreak();
              } else if (action == "stop") {
                session.Stop();
              }
              LOG(ERROR) << "Bro focus-test: " << action << " phase="
                         << static_cast<int>(session.phase()) << " reste="
                         << session.Remaining().InSeconds() << "s barre="
                         << (!self->sidebar_hide_->IsHidden() ? "visible"
                             : self->sidebar_hide_->IsFloating() ? "flottante"
                                                                 : "cachée")
                         << " pastille=" << (self->pill_ ? 1 : 0)
                         << " sessions=" << session.completed();
            },
            weak_factory_.GetWeakPtr(), parts[0]),
        base::Seconds(seconds));
  }
}

void FocusWindow::Toggle() {
  Session& session = Session::Get();
  if (session.phase() == Phase::kOff) {
    session.Start(
        controller_->profile()->GetPrefs()->GetInteger(focus::kMinutesPref));
  } else {
    session.Stop();
  }
}

void FocusWindow::ShowMenu() {
  if (!pill_ || BroMenu::ClosedJustNow()) {
    return;
  }
  const Phase phase = Session::Get().phase();
  if (phase == Phase::kBreakOver) {
    Session::Get().SkipBreak();
    return;
  }
  BroMenu::ShowBelow(
      pill_,
      base::BindRepeating([] {
        BroMenu::Page page;
        Session& session = Session::Get();
        if (session.completed() > 0) {
          page.text = session.completed() == 1
                          ? Tr(u"1 session de focus terminée.")
                          : Tr(u"$1 sessions de focus terminées.",
                               {base::NumberToString16(session.completed())});
        }
        auto run = [](void (*action)()) {
          return base::BindRepeating(action);
        };
        if (session.phase() == Phase::kFocus) {
          if (session.IsTimed()) {
            page.items.push_back(
                {.text = Tr(u"Ajouter 5 minutes"),
                 .icon = Icon::kPlus,
                 .run = run([] { Session::Get().AddTime(base::Minutes(5)); })});
          }
          page.items.push_back(
              {.text = Tr(u"Terminer le focus"),
               .icon = Icon::kX,
               .trailing = shortcuts::ShortcutLabel(IDC_BRO_FOCUS),
               .run = run([] { Session::Get().Stop(); })});
        } else {
          page.items.push_back(
              {.text = Tr(u"Reprendre le focus"),
               .icon = Icon::kPlay,
               .run = run([] { Session::Get().SkipBreak(); })});
          page.items.push_back(
              {.text = Tr(u"Terminer"),
               .icon = Icon::kX,
               .trailing = shortcuts::ShortcutLabel(IDC_BRO_FOCUS),
               .run = run([] { Session::Get().Stop(); })});
        }
        return page;
      }),
      spaces::AccentColor(controller_->active_space().hue));
}

void FocusWindow::Update() {
  const Session& session = Session::Get();
  const Phase phase = session.phase();
  SetHidden(phase == Phase::kFocus);

  if (phase == Phase::kOff) {
    tick_.Stop();
    pill_ = nullptr;
    pill_frame_ = nullptr;
    motion::FadeOut(std::move(pill_widget_));
    window_observation_.Reset();
    return;
  }
  if (!pill_widget_ && browser_view_->GetWidget()) {
    auto pill = std::make_unique<Pill>(
        base::BindRepeating(&FocusWindow::ShowMenu, base::Unretained(this)),
        spaces::AccentColor(controller_->active_space().hue));
    pill_ = pill.get();
    pill_->Update();
    auto frame = std::make_unique<PopoverFrame>(
        std::move(pill), kPillHeight / 2, gfx::Insets(),
        PopoverFrame::Pill{SkColorSetARGB(0xEB, 0x19, 0x1B, 0x1D)});
    pill_frame_ = frame.get();
    pill_widget_ = ShowPopover(browser_view_->GetWidget(), std::move(frame),
                               PillBounds(), /*activatable=*/false,
                               "BroFocusPill");
    if (!window_observation_.IsObserving()) {
      window_observation_.Observe(browser_view_->GetWidget());
    }
  }
  UpdatePill();
  if (session.IsTimed()) {
    tick_.Start(FROM_HERE, base::Seconds(1),
                base::BindRepeating(&FocusWindow::UpdatePill,
                                    base::Unretained(this)));
  } else {
    tick_.Stop();
  }
}

void FocusWindow::UpdatePill() {
  if (pill_ && pill_->Update() && pill_widget_) {
    pill_widget_->SetBounds(PopoverWindowBounds(PillBounds()));
  }
}

gfx::Rect FocusWindow::PillBounds() const {
  const gfx::Size size =
      pill_frame_ ? pill_frame_->CardSize() : gfx::Size(120, kPillHeight);
  const gfx::Rect window = browser_view_->GetWidget()->GetWindowBoundsInScreen();
  return gfx::Rect(window.CenterPoint().x() - size.width() / 2,
                   window.y() + kPillTop, size.width(), size.height());
}

void FocusWindow::OnPeriodEnd() {
  // One chime for every window.
  static base::TimeTicks last;
  if (base::TimeTicks::Now() - last > base::Seconds(2)) {
    last = base::TimeTicks::Now();
    PlayFocusChime();
  }
  if (!browser_view_->IsActive()) {
    browser_view_->FlashFrame(true);
  }
}

void FocusWindow::SetHidden(bool hidden) {
  sidebar_hide_->SetHiddenForFocus(hidden);
}

void FocusWindow::OnWidgetBoundsChanged(views::Widget* widget,
                                        const gfx::Rect& new_bounds) {
  if (pill_widget_) {
    pill_widget_->SetBounds(PopoverWindowBounds(PillBounds()));
  }
}

void FocusWindow::OnWidgetDestroying(views::Widget* widget) {
  window_observation_.Reset();
  pill_ = nullptr;
  pill_frame_ = nullptr;
  pill_widget_.reset();
}

}  // namespace bro
