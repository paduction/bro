#include "bro/browser/ui/about_window.h"

#import <Cocoa/Cocoa.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ui/about_update_hook.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/update_checker.h"
#include "build/build_config.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "components/version_info/version_info.h"
#include "third_party/skia/include/core/SkPathBuilder.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_util_mac.h"
#include "ui/gfx/range/range.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/md_text_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/link.h"
#include "ui/views/controls/styled_label.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "url/gurl.h"

namespace bro {

namespace {

// The mockup's proportions: a narrow window, the content running under its
// title bar (the traffic lights' band).
constexpr int kWidth = 416;
constexpr int kInset = 28;
constexpr int kTitleBar = 28;
constexpr int kCardRadius = 14;
constexpr int kCardPadding = 16;
constexpr char16_t kAuthor[] = u"David CELLIER";

struct Palette {
  SkColor background;
  SkColor card;
  SkColor pill;
  SkColor hair;
  SkColor text;
  SkColor secondary;
  SkColor link;
};

Palette PaletteFor(bool dark) {
  if (dark) {
    return {SkColorSetRGB(0x1F, 0x20, 0x23), SkColorSetRGB(0x2A, 0x2C, 0x30),
            SkColorSetRGB(0x2C, 0x2E, 0x32), tokens::kHairDark,
            tokens::kTextDark,                tokens::kTextSecondaryDark,
            SkColorSetRGB(0x6E, 0xA8, 0xFF)};
  }
  return {SkColorSetRGB(0xF7, 0xF8, 0xFA), SkColorSetRGB(0xED, 0xEF, 0xF2),
          SkColorSetRGB(0xE9, 0xEB, 0xEE), tokens::kHairLight,
          tokens::kTextLight,               tokens::kTextSecondaryLight,
          SkColorSetRGB(0x1A, 0x5C, 0xFF)};
}

// A page in a new tab of the window used last.
void Open(const GURL& url) {
  BrowserWindowInterface* window =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  if (SpacesController* controller =
          window ? SpacesController::FromWindow(window) : nullptr) {
    controller->OpenInNewTab(url);
  }
}

// browith.me, in French or English.
GURL Site(std::string_view path = {}) {
  return GURL(std::string("https://browith.me/") + (IsFrench() ? "fr/" : "") +
              std::string(path));
}

// "Version 2026.11.3.2315 · Build officiel · arm64".
std::u16string VersionText() {
  const std::string version = BroVersion();
  std::u16string text =
      version.empty() ? Tr(u"Version de développement")
                      : Tr(u"Version $1", {base::UTF8ToUTF16(version)});
  if (!version.empty() && version_info::IsOfficialBuild()) {
    text += u" · " + Tr(u"Build officiel");
  }
#if defined(ARCH_CPU_ARM64)
  text += u" · arm64";
#else
  text += u" · x86_64";
#endif
  return text;
}

// "Vérifié aujourd'hui à 09:14".
std::u16string CheckedText(base::Time when) {
  if (when.is_null()) {
    return Tr(u"Pas encore vérifié");
  }
  const std::u16string time = base::TimeFormatTimeOfDay(when);
  const base::Time today = base::Time::Now().LocalMidnight();
  if (when >= today) {
    return Tr(u"Vérifié aujourd’hui à $1", {time});
  }
  if (when >= today - base::Days(1)) {
    return Tr(u"Vérifié hier à $1", {time});
  }
  return Tr(u"Vérifié le $1", {base::TimeFormatShortDate(when)});
}

std::unique_ptr<views::Label> Text(std::u16string text,
                                   int size_delta,
                                   gfx::Font::Weight weight =
                                       gfx::Font::Weight::NORMAL) {
  auto label = std::make_unique<views::Label>(std::move(text));
  label->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(size_delta).DeriveWithWeight(weight));
  label->SetAutoColorReadabilityEnabled(false);
  label->SetSubpixelRenderingEnabled(false);
  return label;
}

// Bro's icon (the app's, its white tile included) in a soft glow of its blue.
class LogoView : public views::View {
  METADATA_HEADER(LogoView, views::View)

 public:
  static constexpr int kIcon = 128;  // The tile is ~80 % of it.

  LogoView()
      : icon_(gfx::ImageSkiaFromResizedNSImage(NSApp.applicationIconImage,
                                               NSMakeSize(kIcon, kIcon))) {
    SetPreferredSize(gfx::Size(kWidth - 2 * kInset, kIcon + 16));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::PointF center(width() / 2.0f, height() / 2.0f);
    const SkColor4f colors[] = {
        SkColor4f::FromColor(SkColorSetARGB(0x30, 0x3D, 0x6B, 0xFF)),
        SkColor4f::FromColor(SkColorSetARGB(0x00, 0x3D, 0x6B, 0xFF))};
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setShader(cc::PaintShader::MakeRadialGradient(
        SkPoint::Make(center.x(), center.y()), kIcon * 0.62f, colors, nullptr,
        2, SkTileMode::kClamp));
    canvas->DrawCircle(center, kIcon * 0.62f, flags);
    canvas->DrawImageInt(icon_, std::round(center.x() - kIcon / 2.0f),
                         std::round(center.y() - kIcon / 2.0f));
  }

 private:
  const gfx::ImageSkia icon_;
};

BEGIN_METADATA(LogoView)
END_METADATA

// The update's state: a colored disc and its sign.
class StatusIcon : public views::View {
  METADATA_HEADER(StatusIcon, views::View)

 public:
  enum class Kind { kUpToDate, kNew, kProblem, kNone };
  static constexpr int kSize = 26;

  StatusIcon() { SetPreferredSize(gfx::Size(kSize, kSize)); }

  void Set(Kind kind) {
    kind_ = kind;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const gfx::PointF center = bounds.CenterPoint();
    SkColor color = SkColorSetRGB(0x9A, 0x9D, 0xA3);
    switch (kind_) {
      case Kind::kUpToDate:
        color = SkColorSetRGB(0x2F, 0xA8, 0x55);
        break;
      case Kind::kNew:
        color = SkColorSetRGB(0x2F, 0x6B, 0xFF);
        break;
      case Kind::kProblem:
        color = SkColorSetRGB(0xE8, 0x83, 0x3A);
        break;
      case Kind::kNone:
        break;
    }
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color);
    canvas->DrawCircle(center, kSize / 2.0f, flags);
    const gfx::RectF sign(center.x() - 7, center.y() - 7, 14, 14);
    switch (kind_) {
      case Kind::kUpToDate:
        PaintIcon(canvas, Icon::kCheck, sign, SK_ColorWHITE);
        break;
      case Kind::kNew:
        PaintIcon(canvas, Icon::kDownload, sign, SK_ColorWHITE);
        break;
      case Kind::kProblem:
      case Kind::kNone:
        canvas->DrawStringRectWithFlags(
            kind_ == Kind::kProblem ? u"!" : u"·",
            gfx::FontList().DeriveWithSizeDelta(2).DeriveWithWeight(
                gfx::Font::Weight::BOLD),
            SK_ColorWHITE, gfx::ToEnclosingRect(bounds),
            gfx::Canvas::TEXT_ALIGN_CENTER);
        break;
    }
  }

 private:
  Kind kind_ = Kind::kNone;
};

BEGIN_METADATA(StatusIcon)
END_METADATA

// "Obtenir de l'aide sur Bro" and its external-link sign: the whole row.
class HelpRow : public views::Button {
  METADATA_HEADER(HelpRow, views::Button)

 public:
  HelpRow() : views::Button(base::BindRepeating([] { Open(Site("contact")); })) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal,
        gfx::Insets::VH(12, 0)));
    label_ = AddChildView(Text(Tr(u"Obtenir de l’aide sur Bro"), 2));
    label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label_->SetCanProcessEventsWithinSubtree(false);
    static_cast<views::BoxLayout*>(GetLayoutManager())
        ->SetFlexForView(label_, 1);
    GetViewAccessibility().SetName(std::u16string(label_->GetText()));
  }

  void SetColors(SkColor text, SkColor sign) {
    label_->SetEnabledColor(text);
    sign_ = sign;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    // A square open at its top right, an arrow out of it.
    const float x = width() - 15, y = (height() - 14) / 2.0f;
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    flags.setStrokeCap(cc::PaintFlags::kRound_Cap);
    flags.setStrokeJoin(cc::PaintFlags::kRound_Join);
    flags.setColor(GetState() == STATE_HOVERED ? SkColorSetA(sign_, 0xFF)
                                               : SkColorSetA(sign_, 0xC8));
    SkPathBuilder box;
    box.moveTo(x + 6, y + 1);
    box.lineTo(x + 1, y + 1);
    box.lineTo(x + 1, y + 13);
    box.lineTo(x + 13, y + 13);
    box.lineTo(x + 13, y + 8);
    canvas->DrawPath(box.detach(), flags);
    SkPathBuilder arrow;
    arrow.moveTo(x + 7, y + 7);
    arrow.lineTo(x + 14, y);
    arrow.moveTo(x + 9, y);
    arrow.lineTo(x + 14, y);
    arrow.lineTo(x + 14, y + 5);
    canvas->DrawPath(arrow.detach(), flags);
  }

 private:
  raw_ptr<views::Label> label_ = nullptr;
  SkColor sign_ = SK_ColorBLACK;
};

BEGIN_METADATA(HelpRow)
END_METADATA

class AboutView : public views::View {
  METADATA_HEADER(AboutView, views::View)

 public:
  AboutView() {
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::TLBR(kTitleBar, kInset, 22, kInset)));
    layout->set_cross_axis_alignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);

    AddChildView(std::make_unique<LogoView>());
    name_ = AddChildView(Text(u"Bro", 15, gfx::Font::Weight::BOLD));
    name_->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(2, 0, 0, 0));
    by_ = AddChildView(Text(Tr(u"par $1", {kAuthor}), 2));

    // The version, in a pill.
    auto* pill_row = AddChildView(std::make_unique<views::BoxLayoutView>());
    pill_row->SetMainAxisAlignment(views::BoxLayout::MainAxisAlignment::kCenter);
    pill_row->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(14, 0, 0, 0));
    version_ = pill_row->AddChildView(Text(VersionText(), 1));
    version_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 14)));
    version_->SetSelectable(true);

    // The updates.
    update_card_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    update_card_->SetProperty(views::kMarginsKey,
                              gfx::Insets::TLBR(20, 0, 0, 0));
    update_card_->SetInsideBorderInsets(
        gfx::Insets::TLBR(14, kCardPadding, 14, 12));
    update_card_->SetBetweenChildSpacing(12);
    update_card_->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kCenter);
    status_ = update_card_->AddChildView(std::make_unique<StatusIcon>());
    throbber_ = update_card_->AddChildView(std::make_unique<views::Throbber>());
    throbber_->SetPreferredSize(
        gfx::Size(StatusIcon::kSize, StatusIcon::kSize));
    auto* texts = update_card_->AddChildView(
        std::make_unique<views::BoxLayoutView>());
    texts->SetOrientation(views::BoxLayout::Orientation::kVertical);
    texts->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStart);
    texts->SetBetweenChildSpacing(1);
    update_card_->SetFlexForView(texts, 1);
    update_title_ =
        texts->AddChildView(Text(std::u16string(), 3, gfx::Font::Weight::SEMIBOLD));
    update_title_->SetMultiLine(true);
    update_title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    update_subtitle_ = texts->AddChildView(Text(std::u16string(), 1));
    update_subtitle_->SetMultiLine(true);
    update_subtitle_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    action_ = update_card_->AddChildView(std::make_unique<views::MdTextButton>(
        base::BindRepeating(&AboutView::OnAction, base::Unretained(this))));

    // Author, website, engine, help.
    info_card_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    info_card_->SetOrientation(views::BoxLayout::Orientation::kVertical);
    info_card_->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    info_card_->SetInsideBorderInsets(gfx::Insets::VH(2, kCardPadding));
    info_card_->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(10, 0, 0, 0));
    InfoRow(Tr(u"Auteur"), Text(kAuthor, 2, gfx::Font::Weight::MEDIUM));
    auto site = std::make_unique<views::Link>(u"browith.me  ↗");
    site->SetFontList(gfx::FontList().DeriveWithSizeDelta(2).DeriveWithWeight(
        gfx::Font::Weight::MEDIUM));
    site->SetForceUnderline(false);
    site->SetCallback(base::BindRepeating([] { Open(Site()); }));
    site_ = site.get();
    InfoRow(Tr(u"Site web"), std::move(site));
    InfoRow(Tr(u"Moteur"),
            Text(u"Chromium " +
                     base::UTF8ToUTF16(version_info::GetVersionNumber()),
                 2, gfx::Font::Weight::MEDIUM));
    help_ = info_card_->AddChildView(std::make_unique<HelpRow>());

    // The footer.
    const int year = [] {
      base::Time::Exploded now;
      base::Time::Now().LocalExplode(&now);
      return now.year;
    }();
    copyright_ = AddChildView(Text(
        Tr(u"© $1 David CELLIER. Tous droits réservés.",
           {base::NumberToString16(year)}),
        0));
    copyright_->SetProperty(views::kMarginsKey,
                            gfx::Insets::TLBR(20, 0, 0, 0));
    credits_ = AddChildView(std::make_unique<views::StyledLabel>());
    credits_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    credits_->SetProperty(views::kMarginsKey, gfx::Insets::TLBR(4, 0, 0, 0));

    update_subscription_ = UpdateChecker::Get().RegisterOnChanged(
        base::BindRepeating(&AboutView::RefreshUpdate, base::Unretained(this)));
    RefreshUpdate();
    // Opened, it looks again if the last look is old.
    const base::Time last = UpdateChecker::Get().last_checked();
    if (UpdateChecker::IsConfigured() &&
        (last.is_null() || base::Time::Now() - last > base::Hours(1))) {
      Check();
    }
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const Palette p = PaletteFor(color_utils::IsDark(
        GetColorProvider()->GetColor(ui::kColorDialogBackground)));
    SetBackground(views::CreateSolidBackground(p.background));
    update_card_->SetBackground(
        views::CreateRoundedRectBackground(p.card, kCardRadius));
    info_card_->SetBackground(
        views::CreateRoundedRectBackground(p.card, kCardRadius));
    version_->SetBackground(views::CreateRoundedRectBackground(
        p.pill, version_->GetPreferredSize().height() / 2.0f));
    name_->SetEnabledColor(p.text);
    update_title_->SetEnabledColor(p.text);
    for (views::Label* label : values_) {
      label->SetEnabledColor(p.text);
    }
    for (views::Label* label : {by_.get(), version_.get(),
                                update_subtitle_.get(), copyright_.get()}) {
      label->SetEnabledColor(p.secondary);
    }
    for (views::Label* label : names_) {
      label->SetEnabledColor(p.secondary);
    }
    for (views::View* hair : hairs_) {
      hair->SetBackground(views::CreateSolidBackground(p.hair));
    }
    site_->SetEnabledColor(p.link);
    // The mockup's button: white (raised in dark), the text's color.
    action_->SetBgColorOverride(
        p.text == tokens::kTextDark ? SkColorSetRGB(0x3A, 0x3C, 0x41)
                                    : SK_ColorWHITE);
    action_->SetStrokeColorOverride(SkColorSetA(p.text, 0x24));
    action_->SetEnabledTextColors(p.text);
    help_->SetColors(p.text, p.text);
    SetCredits(p);
  }

 private:
  // "Auteur ……… David CELLIER", then a hairline.
  void InfoRow(std::u16string name, std::unique_ptr<views::View> value) {
    auto* row = info_card_->AddChildView(std::make_unique<views::BoxLayoutView>());
    row->SetInsideBorderInsets(gfx::Insets::VH(12, 0));
    row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    views::Label* label = row->AddChildView(Text(std::move(name), 2));
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    row->SetFlexForView(label, 1);
    names_.push_back(label);
    views::View* added = row->AddChildView(std::move(value));
    if (auto* text = views::AsViewClass<views::Label>(added);
        text && !views::IsViewClass<views::Link>(added)) {
      values_.push_back(text);
    }
    auto* hair = info_card_->AddChildView(std::make_unique<views::View>());
    hair->SetPreferredSize(gfx::Size(1, 1));
    hairs_.push_back(hair);
  }

  // "Bro est rendu possible par le projet open source Chromium et d'autres
  // logiciels open source.", its two names links.
  void SetCredits(const Palette& p) {
    const std::u16string chromium = u"Chromium";
    const std::u16string software = Tr(u"logiciels open source");
    const std::u16string text =
        Tr(u"Bro est rendu possible par le projet open source $1 et d’autres "
           u"$2.",
           {chromium, software});
    credits_->SetText(text);
    views::StyledLabel::RangeStyleInfo plain;
    plain.custom_font = gfx::FontList();
    plain.override_color = p.secondary;
    credits_->AddStyleRange(gfx::Range(0, text.size()), plain);
    const auto link = [&](const std::u16string& word, GURL url) {
      const size_t at = text.find(word);
      if (at == std::u16string::npos) {
        return;
      }
      auto style = views::StyledLabel::RangeStyleInfo::CreateForLink(
          base::BindRepeating([](GURL url) { Open(url); }, std::move(url)));
      style.custom_font = gfx::FontList().DeriveWithStyle(gfx::Font::UNDERLINE);
      style.override_color = p.secondary;
      credits_->AddStyleRange(gfx::Range(at, at + word.size()), style);
    };
    link(chromium, GURL("https://www.chromium.org/"));
    link(software, GURL("chrome://credits/"));
    credits_->SizeToFit(kWidth - 2 * kInset);
  }

  enum class Action { kNone, kCheck, kInstall, kDownload };

  void RefreshUpdate() {
    UpdateChecker& checker = UpdateChecker::Get();
    StatusIcon::Kind kind = StatusIcon::Kind::kNone;
    bool busy = false;
    std::u16string title, subtitle, button;
    action_kind_ = Action::kNone;
    if (!UpdateChecker::IsConfigured()) {
      title = Tr(u"Version de développement");
      subtitle = Tr(u"Les nouvelles versions ne sont pas recherchées");
    } else if (checking_) {
      busy = true;
      title = Tr(u"Recherche d’une nouvelle version…");
      button = Tr(u"Rechercher");
    } else if (const auto& update = checker.update()) {
      const std::u16string label =
          base::UTF8ToUTF16(UpdateChecker::VersionLabel(update->version));
      if (update->ready) {
        kind = StatusIcon::Kind::kNew;
        title = Tr(u"Bro $1 est prêt", {label});
        subtitle = Tr(u"Il s’installe au prochain lancement");
        button = Tr(u"Redémarrer");
        action_kind_ = Action::kInstall;
      } else if (checker.installs()) {
        busy = true;
        title = Tr(u"Bro $1 se télécharge…", {label});
      } else {
        kind = StatusIcon::Kind::kNew;
        title = Tr(u"Bro $1 est disponible", {label});
        subtitle = Tr(u"À télécharger sur browith.me");
        button = Tr(u"Télécharger");
        action_kind_ = Action::kDownload;
      }
    } else if (checker.feed_failed()) {
      kind = StatusIcon::Kind::kProblem;
      title = Tr(u"Impossible de vérifier");
      subtitle = Tr(u"browith.me ne répond pas");
      button = Tr(u"Réessayer");
      action_kind_ = Action::kCheck;
    } else {
      kind = StatusIcon::Kind::kUpToDate;
      title = Tr(u"Bro est à jour");
      subtitle = CheckedText(checker.last_checked());
      button = Tr(u"Rechercher");
      action_kind_ = Action::kCheck;
    }
    status_->Set(kind);
    status_->SetVisible(!busy);
    throbber_->SetVisible(busy);
    if (busy) {
      throbber_->Start();
    } else {
      throbber_->Stop();
    }
    update_title_->SetText(title);
    update_subtitle_->SetText(subtitle);
    update_subtitle_->SetVisible(!subtitle.empty());
    action_->SetText(button);
    action_->SetVisible(!button.empty());
    action_->SetEnabled(action_kind_ != Action::kNone);
    InvalidateLayout();
    // Its text may take another line: the window follows.
    if (views::Widget* widget = GetWidget()) {
      gfx::Rect bounds = widget->GetWindowBoundsInScreen();
      bounds.set_height(GetHeightForWidth(kWidth));
      widget->SetBounds(bounds);
    }
  }

  void Check() {
    checking_ = true;
    RefreshUpdate();
    UpdateChecker::Get().CheckNow(base::BindOnce(
        [](base::WeakPtr<AboutView> self, bool found) {
          if (self) {
            self->checking_ = false;
            self->RefreshUpdate();
          }
        },
        weak_factory_.GetWeakPtr()));
  }

  void OnAction() {
    switch (action_kind_) {
      case Action::kCheck:
        Check();
        break;
      case Action::kInstall:
        UpdateChecker::Get().InstallNow();
        break;
      case Action::kDownload:
        if (const auto& update = UpdateChecker::Get().update()) {
          Open(update->page);
        }
        break;
      case Action::kNone:
        break;
    }
  }

  raw_ptr<views::Label> name_ = nullptr;
  raw_ptr<views::Label> by_ = nullptr;
  raw_ptr<views::Label> version_ = nullptr;
  raw_ptr<views::BoxLayoutView> update_card_ = nullptr;
  raw_ptr<StatusIcon> status_ = nullptr;
  raw_ptr<views::Throbber> throbber_ = nullptr;
  raw_ptr<views::Label> update_title_ = nullptr;
  raw_ptr<views::Label> update_subtitle_ = nullptr;
  raw_ptr<views::MdTextButton> action_ = nullptr;
  raw_ptr<views::BoxLayoutView> info_card_ = nullptr;
  raw_ptr<views::Link> site_ = nullptr;
  raw_ptr<HelpRow> help_ = nullptr;
  raw_ptr<views::Label> copyright_ = nullptr;
  raw_ptr<views::StyledLabel> credits_ = nullptr;
  std::vector<raw_ptr<views::Label>> names_;
  std::vector<raw_ptr<views::Label>> values_;
  std::vector<raw_ptr<views::View>> hairs_;
  Action action_kind_ = Action::kNone;
  bool checking_ = false;
  base::CallbackListSubscription update_subscription_;
  base::WeakPtrFactory<AboutView> weak_factory_{this};
};

BEGIN_METADATA(AboutView)
END_METADATA

// The window (it owns its widget, as the settings' does).
class AboutWindow : public views::WidgetDelegate,
                    public views::WidgetObserver {
 public:
  AboutWindow() {
    SetTitle(Tr(u"À propos de Bro"));
    SetShowTitle(false);
    SetShowCloseButton(true);
    SetCanResize(false);
    SetCanMinimize(false);
    SetModalType(ui::mojom::ModalType::kNone);
    auto* view = SetContentsView(std::make_unique<AboutView>());
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW);
    params.delegate = this;
    params.name = "BroAbout";
    widget_->Init(std::move(params));
    observation_.Observe(widget_.get());
    // The content runs under a transparent title bar (the mockup's): the
    // window is the view's size.
    NSWindow* window = widget_->GetNativeWindow().GetNativeNSWindow();
    window.titlebarAppearsTransparent = YES;
    window.titleVisibility = NSWindowTitleHidden;
    window.styleMask |= NSWindowStyleMaskFullSizeContentView;
    window.movableByWindowBackground = YES;
    [window standardWindowButton:NSWindowMiniaturizeButton].enabled = NO;
    widget_->CenterWindow(
        gfx::Size(kWidth, view->GetHeightForWidth(kWidth)));
    widget_->Show();
  }
  ~AboutWindow() override = default;

  static std::unique_ptr<AboutWindow>& Instance() {
    static base::NoDestructor<std::unique_ptr<AboutWindow>> instance;
    return *instance;
  }

  void Activate() { widget_->Activate(); }

  // views::WidgetObserver: closed by its button, or the app quitting.
  void OnWidgetDestroying(views::Widget* widget) override {
    observation_.Reset();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] { Instance().reset(); }));
  }

 private:
  std::unique_ptr<views::Widget> widget_;
  base::ScopedObservation<views::Widget, views::WidgetObserver> observation_{
      this};
};

}  // namespace

void ShowAboutWindow() {
  if (AboutWindow::Instance()) {
    AboutWindow::Instance()->Activate();
    return;
  }
  AboutWindow::Instance() = std::make_unique<AboutWindow>();
}

}  // namespace bro
