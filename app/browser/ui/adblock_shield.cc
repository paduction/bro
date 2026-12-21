#include "bro/browser/ui/adblock_shield.h"

#include <memory>
#include <utility>

#include "base/command_line.h"
#include "base/i18n/number_formatting.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "bro/browser/adblock/adblock_hooks.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/content_settings/host_content_settings_map_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "components/content_settings/core/browser/host_content_settings_map.h"
#include "components/content_settings/core/common/content_settings.h"
#include "components/content_settings/core/common/content_settings_types.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/toggle_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/table_layout.h"
#include "ui/views/layout/table_layout_view.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kIconSize = 13;
constexpr int kGap = 4;
constexpr int kPadding = 7;
// Design: 300 px ("Publicités bloquées" wraps, as in the mockup).
constexpr int kPopoverWidth = 300;

gfx::FontList CountFont() {
  return gfx::FontList().DeriveWithSizeDelta(-2);
}

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

HostContentSettingsMap* SettingsFor(content::WebContents* contents) {
  return contents ? HostContentSettingsMapFactory::GetForProfile(
                        contents->GetBrowserContext())
                  : nullptr;
}

std::u16string Count(int count) {
  return base::FormatNumber(count);
}

views::Label* AddLabel(views::View* parent,
                       std::u16string text,
                       const gfx::FontList& font,
                       SkColor color) {
  auto* label = parent->AddChildView(std::make_unique<views::Label>(text));
  label->SetFontList(font);
  label->SetEnabledColor(color);
  label->SetAutoColorReadabilityEnabled(false);
  label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  label->SetMultiLine(true);
  return label;
}

// The shield in its tile (design: 32 px, radius 8).
class IconTile : public views::View {
  METADATA_HEADER(IconTile, views::View)

 public:
  IconTile(SkColor foreground, SkColor background)
      : foreground_(foreground), background_(background) {
    SetPreferredSize(gfx::Size(32, 32));
  }

  void OnPaint(gfx::Canvas* canvas) override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(background_);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    PaintIcon(canvas, Icon::kShieldCheck, gfx::RectF(7, 7, 18, 18),
              foreground_);
  }

 private:
  const SkColor foreground_;
  const SkColor background_;
};

BEGIN_METADATA(IconTile)
END_METADATA

// A count in a tile (design: 24 px number over a 12 px caption).
void AddCountTile(views::View* parent,
                  int count,
                  std::u16string caption,
                  SkColor primary,
                  SkColor secondary,
                  SkColor field) {
  auto* tile = parent->AddChildView(std::make_unique<views::BoxLayoutView>());
  tile->SetOrientation(views::BoxLayout::Orientation::kVertical);
  tile->SetInsideBorderInsets(gfx::Insets::VH(10, 12));
  tile->SetBetweenChildSpacing(2);
  tile->SetBackground(views::CreateRoundedRectBackground(field, 8));
  AddLabel(tile, Count(count),
           gfx::FontList().DeriveWithSizeDelta(11).DeriveWithWeight(
               gfx::Font::Weight::SEMIBOLD),
           primary);
  AddLabel(tile, std::move(caption), gfx::FontList().DeriveWithSizeDelta(-1),
           secondary);
}

// The popover (design "6a · Popover anti-pub"): ads and trackers blocked on
// the page, the memory saved, a switch for the site, today's count on every
// site. `on_toggled` gets whether blocking is now on.
std::unique_ptr<views::View> MakePopoverContents(
    content::WebContents* contents,
    SkColor accent,
    bool dark,
    base::RepeatingCallback<void(bool)> on_toggled) {
  const bool allowed = AreAdsAllowedOnSite(contents);
  const SkColor primary = dark ? tokens::kTextDark : tokens::kTextLight;
  const SkColor secondary =
      dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
  const SkColor tertiary =
      dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
  const SkColor field = dark ? tokens::kFieldDark : tokens::kFieldLight;
  // Off on this site: the figures fade (design: opacity 0.45).
  const SkColor figures =
      allowed ? SkColorSetA(primary, 0x73) : primary;
  const SkColor captions = allowed ? SkColorSetA(secondary, 0x73) : secondary;

  auto view = std::make_unique<views::BoxLayoutView>();
  view->SetOrientation(views::BoxLayout::Orientation::kVertical);
  view->SetBetweenChildSpacing(14);
  view->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);

  // Header: the shield, the state and the site.
  auto* header = view->AddChildView(std::make_unique<views::BoxLayoutView>());
  header->SetBetweenChildSpacing(10);
  header->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  header->AddChildView(std::make_unique<IconTile>(
      allowed ? tertiary : accent,
      allowed ? field : SkColorSetA(accent, 0x24)));
  auto* titles = header->AddChildView(std::make_unique<views::BoxLayoutView>());
  titles->SetOrientation(views::BoxLayout::Orientation::kVertical);
  titles->SetBetweenChildSpacing(1);
  header->SetFlexForView(titles, 1);
  AddLabel(titles, allowed ? Tr(u"Anti-pub désactivé ici") : Tr(u"Anti-pub actif"),
           gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD),
           primary);
  views::Label* site = AddLabel(
      titles,
      contents ? base::UTF8ToUTF16(contents->GetLastCommittedURL().host())
               : std::u16string(),
      gfx::FontList().DeriveWithSizeDelta(-1), secondary);
  site->SetMultiLine(false);
  site->SetElideBehavior(gfx::ELIDE_TAIL);

  // Ads and trackers, side by side.
  const adblock::PageBlocked blocked = adblock::BlockedOnPageDetail(contents);
  auto* tiles = view->AddChildView(std::make_unique<views::TableLayoutView>());
  // Two equal columns, 8 px apart, in the popover's width less 2 × 16 px.
  constexpr int kTileWidth = (kPopoverWidth - 2 * 16 - 8) / 2;
  tiles->AddColumn(views::LayoutAlignment::kStretch,
                   views::LayoutAlignment::kStretch,
                   views::TableLayout::kFixedSize,
                   views::TableLayout::ColumnSize::kFixed, kTileWidth, 0);
  tiles->AddPaddingColumn(views::TableLayout::kFixedSize, 8);
  tiles->AddColumn(views::LayoutAlignment::kStretch,
                   views::LayoutAlignment::kStretch,
                   views::TableLayout::kFixedSize,
                   views::TableLayout::ColumnSize::kFixed, kTileWidth, 0);
  tiles->AddRows(1, views::TableLayout::kFixedSize);
  AddCountTile(tiles, blocked.ads, Tr(u"Publicités bloquées"), figures, captions,
               field);
  AddCountTile(tiles, blocked.trackers, Tr(u"Traqueurs bloqués"), figures,
               captions, field);

  // The memory saved: an estimate (adblock_hooks.h).
  auto* memory = view->AddChildView(std::make_unique<views::BoxLayoutView>());
  views::Label* memory_label =
      AddLabel(memory, Tr(u"Mémoire économisée"), gfx::FontList(), captions);
  memory->SetFlexForView(memory_label, 1);
  views::Label* memory_value = AddLabel(
      memory,
      Tr(u"≈ $1 Mo", {Count(adblock::EstimatedMemorySavedMb(blocked))}),
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD), figures);
  memory_value->SetMultiLine(false);
  memory_value->SetTooltipText(
      Tr(u"Estimation : ce que les scripts et cadres bloqués auraient occupé"));

  auto* separator = view->AddChildView(std::make_unique<views::View>());
  separator->SetPreferredSize(gfx::Size(1, 1));
  separator->SetBackground(views::CreateSolidBackground(
      dark ? tokens::kHairDark : tokens::kHairLight));

  // The switch: off on this site.
  auto* row = view->AddChildView(std::make_unique<views::BoxLayoutView>());
  row->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  auto* label =
      AddLabel(row, Tr(u"Désactiver sur ce site"), gfx::FontList(), primary);
  row->SetFlexForView(label, 1);
  auto* toggle = row->AddChildView(std::make_unique<views::ToggleButton>());
  toggle->SetIsOn(allowed);
  toggle->SetThumbOnColor(SK_ColorWHITE);
  toggle->SetTrackOnColor(accent);
  toggle->GetViewAccessibility().SetName(Tr(u"Désactiver l'anti-pub sur ce site"));
  toggle->SetCallback(base::BindRepeating(
      [](views::ToggleButton* toggle,
         base::RepeatingCallback<void(bool)> on_toggled) {
        on_toggled.Run(!toggle->GetIsOn());
      },
      base::Unretained(toggle), std::move(on_toggled)));

  AddLabel(view.get(),
           Tr(u"Aujourd'hui, tous sites confondus : $1 éléments bloqués",
              {Count(adblock::BlockedToday())}),
           gfx::FontList().DeriveWithSizeDelta(-2), tertiary);
  return view;
}

}  // namespace

AdblockShield::AdblockShield(SpacesController* controller)
    : views::Button(base::BindRepeating(&AdblockShield::ShowPopover,
                                        base::Unretained(this))),
      controller_(controller) {
  SetTooltipText(Tr(u"Anti-pub"));
  GetViewAccessibility().SetName(Tr(u"Anti-pub"));
  // The count of the day survives restarts (profile prefs).
  PrefService* prefs = controller_->profile()->GetPrefs();
  const base::DictValue& saved = prefs->GetDict(spaces::kAdblockTodayPref);
  adblock::RestoreToday(base::Time::FromSecondsSinceUnixEpoch(
                            saved.FindDouble("day").value_or(0)),
                        saved.FindInt("count").value_or(0));
  blocked_subscription_ = adblock::RegisterOnBlockedChanged(base::BindRepeating(
      [](AdblockShield* shield, content::WebContents* contents) {
        shield->controller_->profile()->GetPrefs()->SetDict(
            spaces::kAdblockTodayPref,
            base::DictValue()
                .Set("day", adblock::TodayStart().InSecondsFSinceUnixEpoch())
                .Set("count", adblock::BlockedToday()));
        if (contents == shield->ActiveContents()) {
          shield->Update();
        }
      },
      base::Unretained(this)));
  controller_subscription_ = controller_->RegisterOnChanged(
      base::BindRepeating(&AdblockShield::Update, base::Unretained(this)));
  Update();

  // Development aid: --bro-adblock-dump=<seconds> logs what the shown page
  // blocked.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-adblock-dump")) {
    int seconds = 30;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-adblock-dump"),
                      &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<AdblockShield> shield) {
              if (!shield) {
                return;
              }
              const adblock::PageBlocked blocked =
                  adblock::BlockedOnPageDetail(shield->ActiveContents());
              LOG(WARNING) << "Bro adblock-dump: ads=" << blocked.ads
                           << " trackers=" << blocked.trackers
                           << " scripts=" << blocked.scripts
                           << " frames=" << blocked.frames << " memory="
                           << adblock::EstimatedMemorySavedMb(blocked);
            },
            weak_factory_.GetWeakPtr()),
        base::Seconds(seconds));
  }
  // Development aid: --bro-show-adblock=<seconds> opens the popover.
  if (const base::CommandLine* command_line =
          base::CommandLine::ForCurrentProcess();
      command_line->HasSwitch("bro-show-adblock")) {
    int seconds = 8;
    base::StringToInt(command_line->GetSwitchValueASCII("bro-show-adblock"),
                      &seconds);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&AdblockShield::ShowPopover,
                       weak_factory_.GetWeakPtr()),
        base::Seconds(seconds));
  }
}

AdblockShield::~AdblockShield() {
  // The widget goes before its delegate.
  popover_widget_.reset();
  popover_delegate_.reset();
}

void AdblockShield::Update() {
  content::WebContents* contents = ActiveContents();
  const int count = adblock::BlockedOnPage(contents);
  const bool allowed = AreAdsAllowedOnSite(contents);
  if (count == count_ && allowed == allowed_ && !text_.empty()) {
    return;
  }
  count_ = count;
  allowed_ = allowed;
  // Design: the count always, "—" where blocking is off.
  text_ = allowed ? u"—" : Count(count);
  SetTooltipText(allowed ? Tr(u"Anti-pub désactivé sur ce site")
                         : Tr(u"Anti-pub : $1 bloqués", {Count(count)}));
  PreferredSizeChanged();
  SchedulePaint();
}

gfx::Size AdblockShield::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  int width = 2 * kPadding + kIconSize;
  if (!text_.empty()) {
    width += kGap + gfx::GetStringWidth(text_, CountFont());
  }
  return gfx::Size(width, kHeight);
}

void AdblockShield::OnPaintBackground(gfx::Canvas* canvas) {
  // Design: the hover fill while hovered, and while its popover shows.
  if (GetState() != STATE_HOVERED && GetState() != STATE_PRESSED &&
      !popover_widget_) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(IsDark(this) ? tokens::kHoverDark : tokens::kHoverLight);
  canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
}

void AdblockShield::PaintButtonContents(gfx::Canvas* canvas) {
  const SkColor color = Foreground();
  const int icon_y = (height() - kIconSize) / 2;
  PaintIcon(canvas, Icon::kShield,
            gfx::RectF(kPadding, icon_y, kIconSize, kIconSize), color);
  if (!text_.empty()) {
    const int x = kPadding + kIconSize + kGap;
    canvas->DrawStringRect(text_, CountFont(), color,
                           gfx::Rect(x, 0, width() - x, height()));
  }
}

void AdblockShield::OnThemeChanged() {
  views::Button::OnThemeChanged();
  SchedulePaint();
}

SkColor AdblockShield::Foreground() const {
  // Design: tertiary text, primary while its popover shows.
  if (popover_widget_) {
    return IsDark(this) ? tokens::kTextDark : tokens::kTextLight;
  }
  return IsDark(this) ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
}

content::WebContents* AdblockShield::ActiveContents() const {
  tabs::TabInterface* tab = controller_->ActiveTab();
  return tab ? tab->GetContents() : nullptr;
}

void AdblockShield::ShowPopover() {
  if (popover_widget_) {
    popover_widget_->Close();
    return;
  }
  auto delegate = std::make_unique<views::BubbleDialogDelegate>(
      this, views::BubbleBorder::TOP_LEFT);
  delegate->SetShowTitle(false);
  delegate->SetShowCloseButton(false);
  delegate->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  delegate->set_close_on_deactivate(true);
  delegate->set_fixed_width(kPopoverWidth);
  delegate->set_margins(gfx::Insets(16));
  delegate->SetContentsView(MakePopoverContents(
      ActiveContents(), spaces::AccentColor(controller_->active_space().hue),
      IsDark(this),
      base::BindRepeating(
          [](base::WeakPtr<AdblockShield> shield, bool blocking) {
            if (!shield) {
              return;
            }
            SetAdsAllowedOnSite(shield->ActiveContents(), !blocking);
            shield->Update();
            if (shield->popover_widget_) {
              shield->popover_widget_->Close();
            }
          },
          weak_factory_.GetWeakPtr())));
  popover_delegate_ = std::move(delegate);
  popover_widget_ = views::BubbleDialogDelegate::CreateBubble(
      popover_delegate_.get(),
      base::BindOnce(
          [](base::WeakPtr<AdblockShield> shield,
             views::Widget::ClosedReason) {
            if (!shield) {
              return;
            }
            // The widget is closing: delete it, then its delegate, later.
            motion::FadeOut(std::move(shield->popover_widget_),
                            std::move(shield->popover_delegate_));
            shield->SchedulePaint();
          },
          weak_factory_.GetWeakPtr()));
  motion::FadeIn(popover_widget_.get());
  popover_widget_->Show();
  SchedulePaint();
}

void SetAdsAllowedOnSite(content::WebContents* contents, bool allowed) {
  HostContentSettingsMap* settings = SettingsFor(contents);
  if (!settings) {
    return;
  }
  const GURL url = contents->GetLastCommittedURL();
  settings->SetContentSettingDefaultScope(
      url, GURL(), ContentSettingsType::ADS,
      allowed ? CONTENT_SETTING_ALLOW : CONTENT_SETTING_DEFAULT);
  // Activation is decided when a page loads.
  contents->GetController().Reload(content::ReloadType::NORMAL, false);
}

bool AreAdsAllowedOnSite(content::WebContents* contents) {
  HostContentSettingsMap* settings = SettingsFor(contents);
  if (!settings) {
    return false;
  }
  const GURL url = contents->GetLastCommittedURL();
  return url.SchemeIsHTTPOrHTTPS() &&
         settings->GetContentSetting(url, GURL(), ContentSettingsType::ADS) ==
             CONTENT_SETTING_ALLOW;
}

BEGIN_METADATA(AdblockShield)
END_METADATA

}  // namespace bro
