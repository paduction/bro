#include "bro/browser/ui/little_bro.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

#include "base/callback_list.h"
#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_menu.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/invites.h"
#include "bro/browser/ui/page_dialogs.h"
#include "bro/browser/ui/side_actions.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/autocomplete/autocomplete_classifier_factory.h"
#include "chrome/browser/external_protocol/external_protocol_handler.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/hit_test.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/frame_view.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kHeaderHeight = 48;
constexpr int kRadius = 12;
constexpr int kButtonSize = 30;
// The edges that resize the window.
constexpr int kResizeEdge = 6;
// The window: this much of the screen, at most kMaxSize; each new one
// slightly below and right of the last.
constexpr gfx::Size kMaxSize(1080, 780);
constexpr float kScreenShare = 0.64f;
constexpr int kCascade = 26;
// Like Little Arc: a window left unused this long is archived (its page in
// its Space's archive, where the command bar finds it).
constexpr base::TimeDelta kArchiveAfter = base::Hours(6);

// What ↵ in the address field opens: a site or an address (as the address
// field would), else a search with Bro's engine.
GURL UrlForInput(Profile* profile,
                 SpacesController* controller,
                 const std::u16string& raw) {
  const std::u16string typed(base::TrimWhitespace(raw, base::TRIM_ALL));
  if (typed.empty()) {
    return GURL();
  }
  AutocompleteMatch match;
  if (AutocompleteClassifier* classifier =
          AutocompleteClassifierFactory::GetForProfile(profile)) {
    classifier->Classify(typed, false, false,
                         metrics::OmniboxEventProto::OTHER, &match, nullptr);
  }
  if (match.destination_url.is_valid() &&
      !AutocompleteMatch::IsSearchType(match.type)) {
    return match.destination_url;
  }
  if (controller) {
    if (const GURL search = controller->SearchUrl(typed); search.is_valid()) {
      return search;
    }
  }
  return match.destination_url;
}

// The address field: Bro's inline field, which stays when it loses the
// focus (↵ opens, esc cancels); `on_blur` lets the window decide.
class AddressField : public InlineRenameField {
  METADATA_HEADER(AddressField, InlineRenameField)

 public:
  AddressField(const std::u16string& text,
               SkColor accent,
               EndCallback on_end,
               base::RepeatingClosure on_blur)
      : InlineRenameField(text,
                          Tr(u"Rechercher ou saisir une adresse"),
                          accent,
                          /*semibold=*/false,
                          std::move(on_end)),
        on_blur_(std::move(on_blur)) {
    SetPlaceholderText(Tr(u"Rechercher ou saisir une adresse"));
  }

  // InlineRenameField:
  void OnBlur() override {
    views::Textfield::OnBlur();
    on_blur_.Run();
  }

 private:
  base::RepeatingClosure on_blur_;
};

BEGIN_METADATA(AddressField)
END_METADATA

SkColor CardColor(bool dark) {
  return dark ? SkColorSetRGB(0x2C, 0x2D, 0x31) : SK_ColorWHITE;
}

// A square button with one of Bro's line icons, a hover background.
class IconButton : public views::Button {
  METADATA_HEADER(IconButton, views::Button)

 public:
  IconButton(PressedCallback callback, Icon icon, std::u16string tooltip)
      : views::Button(std::move(callback)), icon_(icon) {
    SetTooltipText(tooltip);
    GetViewAccessibility().SetName(tooltip);
    SetPreferredSize(gfx::Size(kButtonSize, kButtonSize));
  }

  void SetIcon(Icon icon) {
    icon_ = icon;
    SchedulePaint();
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(dark ? tokens::kHoverStrongDark
                          : tokens::kHoverStrongLight);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 8, flags);
    }
    PaintIcon(canvas, icon_,
              gfx::RectF((width() - 16) / 2.0f, (height() - 16) / 2.0f, 16, 16),
              dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight);
  }

 private:
  Icon icon_;
};

BEGIN_METADATA(IconButton)
END_METADATA

// The Space the page would go to: its pastille, its name, a chevron.
class SpaceChip : public views::Button {
  METADATA_HEADER(SpaceChip, views::Button)

 public:
  explicit SpaceChip(PressedCallback callback)
      : views::Button(std::move(callback)) {
    GetViewAccessibility().SetName(Tr(u"Space"));
    SetTooltipText(Tr(u"Choisir le Space"));
  }

  void SetSpace(const std::u16string& name, SkColor color) {
    name_ = name;
    color_ = color;
    GetViewAccessibility().SetName(name);
    PreferredSizeChanged();
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(10 + 8 + 7 + gfx::GetStringWidth(name_, Font()) + 6 + 10 + 10,
                     kButtonSize);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(GetState() == STATE_HOVERED || GetState() == STATE_PRESSED
                       ? (dark ? tokens::kHoverStrongDark
                               : tokens::kHoverStrongLight)
                       : (dark ? tokens::kFieldDark : tokens::kFieldLight));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), height() / 2.0f,
                          flags);
    flags.setColor(color_);
    canvas->DrawCircle(gfx::PointF(14, height() / 2.0f), 4, flags);
    const int text_x = 10 + 8 + 7;
    const int text_width = std::max(0, width() - text_x - 26);
    canvas->DrawStringRect(name_, Font(),
                           dark ? tokens::kTextDark : tokens::kTextLight,
                           gfx::Rect(text_x, 0, text_width, height()));
    // The chevron points down: the menu opens below.
    gfx::ScopedCanvas scoped(canvas);
    canvas->Translate(gfx::Vector2d(width() - 16, height() / 2));
    canvas->sk_canvas()->rotate(90);
    PaintIcon(canvas, Icon::kChevron, gfx::RectF(-6, -6, 12, 12),
              dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight);
  }

 private:
  static gfx::FontList Font() {
    return gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM);
  }

  std::u16string name_;
  SkColor color_ = SK_ColorGRAY;
};

BEGIN_METADATA(SpaceChip)
END_METADATA

class LittleBro;

std::vector<std::unique_ptr<LittleBro>>& Windows() {
  static base::NoDestructor<std::vector<std::unique_ptr<LittleBro>>> windows;
  return *windows;
}

// The window: its header, the page.
class LittleBroView : public views::View {
  METADATA_HEADER(LittleBroView, views::View)

 public:
  LittleBroView(content::BrowserContext* context,
                views::Button::PressedCallback copy,
                views::Button::PressedCallback space) {
    title_ = AddChildView(std::make_unique<views::Label>());
    title_->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetAutoColorReadabilityEnabled(false);
    title_->SetSubpixelRenderingEnabled(false);
    host_ = AddChildView(std::make_unique<views::Label>());
    host_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-1));
    host_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    host_->SetElideBehavior(gfx::ELIDE_HEAD);
    host_->SetAutoColorReadabilityEnabled(false);
    host_->SetSubpixelRenderingEnabled(false);
    copy_ = AddChildView(std::make_unique<IconButton>(
        std::move(copy), Icon::kLink, Tr(u"Copier le lien · ⇧⌘C")));
    space_ = AddChildView(std::make_unique<SpaceChip>(std::move(space)));
    web_view_ = AddChildView(std::make_unique<views::WebView>(context));
  }

  views::WebView* web_view() { return web_view_; }
  SpaceChip* space_chip() { return space_; }
  IconButton* copy_button() { return copy_; }
  AddressField* field() { return field_; }

  // The address field in place of the title (⌥⌘N, ⌘L), focused.
  void StartEditing(const std::u16string& text,
                    SkColor accent,
                    InlineRenameField::EndCallback on_end,
                    base::RepeatingClosure on_blur) {
    EndEditing();
    field_ = AddChildView(std::make_unique<AddressField>(
        text, accent, std::move(on_end), std::move(on_blur)));
    title_->SetVisible(false);
    host_->SetVisible(false);
    InvalidateLayout();
    DeprecatedLayoutImmediately();
    field_->Begin();
  }

  void EndEditing() {
    if (!field_) {
      return;
    }
    RemoveChildViewT(field_.ExtractAsDangling());
    title_->SetVisible(true);
    host_->SetVisible(true);
    InvalidateLayout();
  }

  // Without a page yet (⌥⌘N): nothing to copy.
  void SetHasPage(bool has_page) {
    copy_->SetVisible(has_page);
    InvalidateLayout();
  }

  void SetPage(const std::u16string& title, const std::u16string& host) {
    title_->SetText(title.empty() ? host : title);
    host_->SetText(title.empty() ? u"" : host);
    InvalidateLayout();
  }

  void SetSpace(const std::u16string& name, SkColor accent) {
    space_->SetSpace(name, accent);
    InvalidateLayout();
  }

  // Whether `point` (in the view) is on one of the header's buttons.
  bool IsOnButton(const gfx::Point& point) const {
    const views::View* buttons[] = {copy_, space_, field_};
    for (const views::View* button : buttons) {
      if (button && button->GetVisible() &&
          button->bounds().Contains(point)) {
        return true;
      }
    }
    return false;
  }

  // views::View:
  void Layout(PassKey) override {
    const int y = (kHeaderHeight - kButtonSize) / 2;
    int right = width() - 10;
    const gfx::Size space = space_->GetPreferredSize();
    right -= std::min(space.width(), 200);
    space_->SetBounds(right, y, std::min(space.width(), 200), kButtonSize);
    if (copy_->GetVisible()) {
      right -= 6 + kButtonSize;
      copy_->SetBounds(right, y, kButtonSize, kButtonSize);
    }
    const int x = 16;
    const int room = std::max(0, right - 12 - x);
    if (field_) {
      field_->SetBounds(x - 4, y, room + 4, kButtonSize);
    }
    const int host_width =
        std::min(host_->GetPreferredSize().width(), room / 2);
    const int title_width =
        std::min(title_->GetPreferredSize().width(), room - host_width - 8);
    title_->SetBounds(x, 0, title_width, kHeaderHeight);
    host_->SetBounds(x + title_width + 8, 0, host_width, kHeaderHeight);
    web_view_->SetBounds(0, kHeaderHeight, width(),
                         std::max(0, height() - kHeaderHeight));
  }

  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    const bool dark = IsDarkTheme(this);
    title_->SetEnabledColor(dark ? tokens::kTextDark : tokens::kTextLight);
    host_->SetEnabledColor(dark ? tokens::kTextTertiaryDark
                                : tokens::kTextTertiaryLight);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(CardColor(dark));
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), kRadius, flags);
    canvas->FillRect(gfx::Rect(0, kHeaderHeight - 1, width(), 1),
                     dark ? tokens::kHairDark : tokens::kHairLight);
  }

 private:
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Label> host_ = nullptr;
  raw_ptr<IconButton> copy_ = nullptr;
  raw_ptr<SpaceChip> space_ = nullptr;
  raw_ptr<views::WebView> web_view_ = nullptr;
  raw_ptr<AddressField> field_ = nullptr;
};

BEGIN_METADATA(LittleBroView)
END_METADATA

// No frame: the header drags the window (but for its buttons), the edges
// resize it.
class LittleBroFrameView : public views::FrameView {
 public:
  LittleBroFrameView(views::Widget* widget,
                     base::RepeatingCallback<LittleBroView*()> view)
      : widget_(widget), view_(std::move(view)) {}

  gfx::Rect GetBoundsForClientView() const override { return bounds(); }

  int NonClientHitTest(const gfx::Point& point) override {
    if (!bounds().Contains(point)) {
      return HTNOWHERE;
    }
    const bool left = point.x() < kResizeEdge;
    const bool right = point.x() >= width() - kResizeEdge;
    const bool top = point.y() < kResizeEdge;
    const bool bottom = point.y() >= height() - kResizeEdge;
    if (top && left) return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left) return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left) return HTLEFT;
    if (right) return HTRIGHT;
    if (top) return HTTOP;
    if (bottom) return HTBOTTOM;
    LittleBroView* view = view_.Run();
    if (point.y() < kHeaderHeight && !(view && view->IsOnButton(point))) {
      return HTCAPTION;
    }
    return HTCLIENT;
  }

 private:
  const raw_ptr<views::Widget> widget_;
  base::RepeatingCallback<LittleBroView*()> view_;
};

class LittleBro : public views::WidgetDelegate,
                  public views::WidgetObserver,
                  public content::WebContentsDelegate,
                  public content::WebContentsObserver,
                  public ProfileObserver {
 public:
  LittleBro(SpacesController* controller,
            const GURL& url,
            const ExternalLinkSource& source)
      : controller_(controller->GetWeakPtr()),
        profile_(controller->profile()),
        space_id_(controller->active_space().id),
        source_(source) {
    SetTitle(Tr(u"Little Bro"));
    SetCanResize(true);
    SetCanMinimize(true);
    SetCanMaximize(true);
    SetFrameViewFactory(base::BindRepeating(
        [](LittleBro* self,
           views::Widget* widget) -> std::unique_ptr<views::FrameView> {
          return std::make_unique<LittleBroFrameView>(
              widget, base::BindRepeating(
                          [](LittleBro* self) -> LittleBroView* {
                            return self->view_;
                          },
                          base::Unretained(self)));
        },
        base::Unretained(this)));
    profile_observation_.Observe(profile_);

    auto view = std::make_unique<LittleBroView>(
        profile_,
        base::BindRepeating(&LittleBro::CopyLink, base::Unretained(this)),
        base::BindRepeating(&LittleBro::ShowSpaceMenu, base::Unretained(this)));
    view_ = view.get();
    SetContentsView(std::move(view));

    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW);
    params.delegate = this;
    params.remove_standard_frame = true;
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
    params.name = "BroLittleBro";
    params.bounds = InitialBounds();
    params.native_widget = CreateLittleBroNativeWidget(
        widget_.get(), base::BindRepeating(&LittleBro::SetGliding,
                                           weak_factory_.GetWeakPtr()));
    widget_->Init(std::move(params));
    widget_observation_.Observe(widget_.get());
    if (ui::Layer* layer = widget_->GetLayer()) {
      layer->SetFillsBoundsOpaquely(false);
      layer->SetRoundedCornerRadius(gfx::RoundedCornersF(kRadius));
    }
    PrepareLittleBroWindow(widget_.get());
    ListLittleBroWindow(widget_.get(), GetWindowTitle());

    // ⌥⌘N: no page yet, the address field instead.
    if (url.is_valid()) {
      MakeContents(url);
    }
    UpdateSpace();
    widget_->Show();
    widget_->Activate();
    ShowActions();
    SetHasPage(contents_ != nullptr);
    if (contents_) {
      view_->web_view()->RequestFocus();
    } else {
      Edit();
    }
    // Archived when left unused (like Little Arc).
    last_used_ = base::Time::Now();
    archive_timer_.Start(FROM_HERE,
                         std::min(base::Minutes(10), ArchiveAfter() / 4),
                         base::BindRepeating(&LittleBro::ArchiveIfUnused,
                                             base::Unretained(this)));
    // bro-in: 200 ms, from slightly smaller.
    view_->SetPaintToLayer();
    view_->layer()->SetFillsBoundsOpaquely(false);
    ui::Layer* layer = view_->layer();
    const gfx::Size size = widget_->GetWindowBoundsInScreen().size();
    gfx::Transform start;
    start.Translate(size.width() / 2.0f, size.height() / 2.0f);
    start.Scale(0.96f, 0.96f);
    start.Translate(-size.width() / 2.0f, -size.height() / 2.0f);
    layer->SetTransform(start);
    layer->SetOpacity(0);
    // The page (a native view) is placed through the transform: placed
    // again once the window is at its full size, or it keeps the 96% one.
    views::AnimationBuilder()
        .OnEnded(base::BindOnce(&LittleBro::PlacePage,
                                weak_factory_.GetWeakPtr()))
        .OnAborted(base::BindOnce(&LittleBro::PlacePage,
                                  weak_factory_.GetWeakPtr()))
        .Once()
        .SetDuration(base::Milliseconds(200))
        .SetTransform(layer, gfx::Transform(), gfx::Tween::FAST_OUT_SLOW_IN_3)
        .SetOpacity(layer, 1, gfx::Tween::FAST_OUT_SLOW_IN_3);
  }

  ~LittleBro() override {
    actions_.reset();
    dialogs_.reset();
    widget_observation_.Reset();
    widget_.reset();
    view_ = nullptr;
    Observe(nullptr);
    contents_.reset();
  }

  views::Widget* widget() { return widget_.get(); }
  base::WeakPtr<LittleBro> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

  // Its window is being enlarged, or put back (animated).
  void SetGliding(bool gliding) {
    if (actions_) {
      actions_->SetGliding(gliding);
    }
  }

  void PlacePage() {
    if (view_) {
      view_->web_view()->holder()->InvalidateLayout();
    }
  }

  // Closes it; its page goes to its Space's archive (like Little Arc), where
  // the command bar finds it.
  void Close() {
    if (closing_) {
      return;
    }
    closing_ = true;
    archive_timer_.Stop();
    actions_.reset();
    if (contents_) {
      const GURL url = contents_->GetLastCommittedURL();
      if (url.SchemeIsHTTPOrHTTPS()) {
        spaces::AddToArchive(
            profile_->GetPrefs(),
            {{.url = url.spec(),
              .title = base::UTF16ToUTF8(contents_->GetTitle()),
              .space_id = space_id_,
              .archived = base::Time::Now()}});
      }
    }
    BroMenu::Close();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](LittleBro* self) {
                         std::erase_if(Windows(),
                                       [self](const auto& w) {
                                         return w.get() == self;
                                       });
                       },
                       base::Unretained(this)));
    if (widget_) {
      widget_->Hide();
    }
  }

  // Its page becomes a tab of the chosen Space.
  void Keep() {
    SpacesController* controller = Controller();
    if (!contents_ || !controller || closing_) {
      return;
    }
    std::unique_ptr<content::WebContents> contents = TakeContents();
    controller->AdoptInSpace(std::move(contents), space_id_);
    Close();
  }

  // Its page goes next to the one Bro's window shows, in a split (whatever
  // the chosen Space: a split's pages are in the same one).
  void KeepInSplit() {
    SpacesController* controller = Controller();
    if (!contents_ || !controller || closing_ ||
        !controller->CanSplitNextToShown()) {
      return;
    }
    controller->AdoptNextToShown(TakeContents());
    Close();
  }

  std::unique_ptr<content::WebContents> TakeContents() {
    dialogs_.reset();
    view_->web_view()->SetWebContents(nullptr);
    Observe(nullptr);
    std::unique_ptr<content::WebContents> contents = std::move(contents_);
    contents->SetDelegate(nullptr);
    return contents;
  }

  // ⌘L (and ⌥⌘N): the address field, with the page's address.
  void Edit() {
    if (!view_ || closing_) {
      return;
    }
    const spaces::Space* space = ChosenSpace();
    view_->StartEditing(
        contents_ ? base::UTF8ToUTF16(contents_->GetVisibleURL().spec())
                  : std::u16string(),
        space ? spaces::AccentColor(space->hue) : SK_ColorBLUE,
        base::BindOnce(&LittleBro::FinishEditing, weak_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<LittleBro> self) {
              // Elsewhere with a page: back to its title. Without one, the
              // field stays (esc closes).
              if (self && self->contents_) {
                base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(
                        [](base::WeakPtr<LittleBro> self) {
                          if (self && self->view_ && self->contents_) {
                            self->view_->EndEditing();
                          }
                        },
                        self));
              }
            },
            weak_factory_.GetWeakPtr()));
  }

  // ↵: opens what was typed; esc (or nothing typed): back to the page, or
  // closes a window without one.
  void FinishEditing(std::optional<std::u16string> text) {
    if (!view_) {
      return;
    }
    view_->EndEditing();
    const GURL url =
        text ? UrlForInput(profile_, Controller(), *text) : GURL();
    if (!url.is_valid()) {
      if (contents_) {
        view_->web_view()->RequestFocus();
      } else {
        Close();
      }
      return;
    }
    // As from the address bar: the page may open an app.
    ExternalProtocolHandler::PermitLaunchUrl();
    if (!contents_) {
      MakeContents(url);
    } else {
      content::NavigationController::LoadURLParams load(url);
      load.transition_type = ui::PAGE_TRANSITION_TYPED;
      contents_->GetController().LoadURLWithParams(load);
    }
    SetHasPage(true);
    view_->web_view()->RequestFocus();
  }

  // views::WidgetObserver:
  void OnWidgetActivationChanged(views::Widget* widget, bool active) override {
    last_used_ = base::Time::Now();
  }

  void OnWidgetDestroying(views::Widget* widget) override {
    widget_observation_.Reset();
    actions_.reset();
    view_ = nullptr;
    if (!closing_) {
      closing_ = true;
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](LittleBro* self) {
                           std::erase_if(Windows(), [self](const auto& w) {
                             return w.get() == self;
                           });
                         },
                         base::Unretained(this)));
    }
  }

  // content::WebContentsDelegate:
  content::WebContents* OpenURLFromTab(
      content::WebContents* source,
      const content::OpenURLParams& params,
      base::OnceCallback<void(content::NavigationHandle&)>
          navigation_handle_callback) override {
    if (params.disposition == WindowOpenDisposition::kCurrentTab) {
      content::NavigationController::LoadURLParams load(params);
      source->GetController().LoadURLWithParams(load);
      return source;
    }
    // Elsewhere (a link to a new tab): a tab of the chosen Space.
    if (SpacesController* controller = Controller()) {
      controller->OpenInSpace(space_id_, params.url);
    }
    return nullptr;
  }

  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override {
    SpacesController* controller = Controller();
    if (!user_gesture || !controller) {
      if (was_blocked) {
        *was_blocked = true;
      }
      return nullptr;
    }
    content::WebContents* raw = new_contents.get();
    controller->AdoptInSpace(std::move(new_contents), space_id_);
    return raw;
  }

  bool HandleKeyboardEvent(content::WebContents* source,
                           const input::NativeWebKeyboardEvent& event) override {
    if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown) {
      return false;
    }
    const int modifiers = event.GetModifiers();
    const bool command = modifiers & blink::WebInputEvent::kMetaKey;
    const bool shift = modifiers & blink::WebInputEvent::kShiftKey;
    const bool option = modifiers & blink::WebInputEvent::kAltKey;
    if (!command) {
      return false;
    }
    base::OnceClosure action;
    const int key = event.windows_key_code;
    if (key == ui::VKEY_W) {
      action = base::BindOnce(&LittleBro::Close, weak_factory_.GetWeakPtr());
    } else if (option && key == ui::VKEY_O) {
      // ⌥⌘O: to another Space (Little Arc's).
      action = base::BindOnce(&LittleBro::ShowSpaceMenu,
                              weak_factory_.GetWeakPtr());
    } else if (key == ui::VKEY_L) {
      action = base::BindOnce(&LittleBro::Edit, weak_factory_.GetWeakPtr());
    } else if (!shift && (key == ui::VKEY_OEM_4 || key == ui::VKEY_LEFT ||
                          key == ui::VKEY_OEM_6 || key == ui::VKEY_RIGHT)) {
      // ⌘[ ⌘← back, ⌘] ⌘→ forward.
      const bool back = key == ui::VKEY_OEM_4 || key == ui::VKEY_LEFT;
      action = base::BindOnce(
          [](base::WeakPtr<LittleBro> self, bool back) {
            if (!self || !self->contents_) {
              return;
            }
            content::NavigationController& nav =
                self->contents_->GetController();
            if (back && nav.CanGoBack()) {
              nav.GoBack();
            } else if (!back && nav.CanGoForward()) {
              nav.GoForward();
            }
          },
          weak_factory_.GetWeakPtr(), back);
    } else if (option && key == ui::VKEY_S) {
      action =
          base::BindOnce(&LittleBro::KeepInSplit, weak_factory_.GetWeakPtr());
    } else if (key == ui::VKEY_RETURN || key == ui::VKEY_O) {
      action = base::BindOnce(&LittleBro::Keep, weak_factory_.GetWeakPtr());
    } else if (shift && event.windows_key_code == ui::VKEY_C) {
      action = base::BindOnce(&LittleBro::CopyLink, weak_factory_.GetWeakPtr());
    } else if (event.windows_key_code == ui::VKEY_R) {
      action = base::BindOnce(
          [](base::WeakPtr<LittleBro> self) {
            if (self && self->contents_) {
              self->contents_->GetController().Reload(
                  content::ReloadType::NORMAL, true);
            }
          },
          weak_factory_.GetWeakPtr());
    } else {
      return false;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(FROM_HERE,
                                                             std::move(action));
    return true;
  }

  void NavigationStateChanged(content::WebContents* source,
                              content::InvalidateTypes changed_flags) override {
    UpdateHeader();
  }

  // content::WebContentsObserver:
  void TitleWasSet(content::NavigationEntry* entry) override { UpdateHeader(); }
  void DidFinishNavigation(content::NavigationHandle* handle) override {
    UpdateHeader();
  }

  // ProfileObserver: its page goes before its profile.
  void OnProfileWillBeDestroyed(Profile* profile) override {
    profile_observation_.Reset();
    dialogs_.reset();
    if (view_) {
      view_->web_view()->SetWebContents(nullptr);
    }
    Observe(nullptr);
    contents_.reset();
    Close();
  }

 private:
  // The archive delay (--bro-archive-after-seconds, the tabs' test flag,
  // shortens it).
  static base::TimeDelta ArchiveAfter() {
    int seconds = 0;
    if (base::StringToInt(
            base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
                "bro-archive-after-seconds"),
            &seconds) &&
        seconds > 0) {
      return base::Seconds(seconds);
    }
    return kArchiveAfter;
  }

  void ArchiveIfUnused() {
    if (widget_ && !widget_->IsActive() &&
        base::Time::Now() - last_used_ >= ArchiveAfter()) {
      Close();
    }
  }

  gfx::Rect InitialBounds() const {
    display::Screen* screen = display::Screen::Get();
    gfx::Rect area =
        screen->GetDisplayNearestPoint(screen->GetCursorScreenPoint())
            .work_area();
    gfx::Size size(
        std::min(kMaxSize.width(),
                 static_cast<int>(area.width() * kScreenShare)),
        std::min(kMaxSize.height(),
                 static_cast<int>(area.height() * (kScreenShare + 0.14f))));
    gfx::Rect bounds = area;
    bounds.ClampToCenteredSize(size);
    // A little above the middle; each new window lower and to the right.
    const int open = static_cast<int>(Windows().size()) % 6;
    bounds.Offset(open * kCascade, -area.height() / 40 + open * kCascade);
    bounds.AdjustToFit(area);
    return bounds;
  }

  // The controller of this profile's window to use: the one it came from,
  // or the last used one.
  SpacesController* Controller() {
    if (controller_) {
      return controller_.get();
    }
    SpacesController* found = nullptr;
    ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
        [&](BrowserWindowInterface* window) {
          SpacesController* c = SpacesController::FromWindow(window);
          if (c && window->GetProfile() == profile_) {
            found = c;
            return false;
          }
          return true;
        });
    if (found) {
      controller_ = found->GetWeakPtr();
    }
    return found;
  }

  const spaces::Space* ChosenSpace() {
    SpacesController* controller = Controller();
    if (!controller) {
      return nullptr;
    }
    for (const spaces::Space& space : controller->spaces()) {
      if (space.id == space_id_) {
        return &space;
      }
    }
    space_id_ = controller->active_space().id;
    return &controller->active_space();
  }

  // The chosen Space's profile.
  std::string ProfileId() {
    return spaces::ProfileOfTab(profile_->GetPrefs(), space_id_,
                                std::string());
  }

  // Its page, in the chosen Space's profile (its sign-ins), showing `url`.
  // `url` by value: it may come from the page being replaced.
  void MakeContents(GURL url) {
    const std::string page_profile_id = ProfileId();
    Profile* page_profile = profiles::Get(profile_, page_profile_id);
    content::WebContents::CreateParams create_params(
        page_profile, content::SiteInstance::CreateForURL(page_profile, url));
    create_params.initially_hidden = false;
    dialogs_.reset();
    if (view_) {
      view_->web_view()->SetWebContents(nullptr);
    }
    Observe(nullptr);
    contents_ = content::WebContents::Create(create_params);
    contents_->SetDelegate(this);
    Observe(contents_.get());
    page_profile_id_ = page_profile_id;
    view_->web_view()->SetWebContents(contents_.get());
    dialogs_ =
        std::make_unique<PageDialogs>(contents_.get(), view_->web_view());
    SetHasPage(true);
    content::NavigationController::LoadURLParams load(url);
    load.transition_type = ui::PAGE_TRANSITION_LINK;
    contents_->GetController().LoadURLWithParams(load);
    UpdateHeader();
  }

  // Beside the window: close, make it a tab, open it next to Bro's page.
  void ShowActions() {
    std::vector<SideActions::Action> actions;
    actions.push_back(
        {Icon::kX, Tr(u"Fermer · ⌘W"),
         base::BindRepeating(&LittleBro::Close, weak_factory_.GetWeakPtr())});
    actions.push_back(
        {Icon::kExpand, Tr(u"Ouvrir dans Bro · ⌘↵"),
         base::BindRepeating(&LittleBro::Keep, weak_factory_.GetWeakPtr())});
    actions.push_back(
        {Icon::kSplit, Tr(u"Ouvrir en split · ⌥⌘S"),
         base::BindRepeating(&LittleBro::KeepInSplit,
                             weak_factory_.GetWeakPtr()),
         base::BindRepeating(
             [](base::WeakPtr<LittleBro> self) {
               SpacesController* controller =
                   self ? self->Controller() : nullptr;
               return controller && controller->CanSplitNextToShown();
             },
             weak_factory_.GetWeakPtr())});
    actions_ = std::make_unique<SideActions>(widget_.get(), kHeaderHeight,
                                             std::move(actions));
  }

  // Without a page yet (⌥⌘N), it can only be closed.
  void SetHasPage(bool has_page) {
    view_->SetHasPage(has_page);
    if (actions_) {
      actions_->SetShownCount(has_page ? 3 : 1);
    }
  }

  void UpdateHeader() {
    if (!view_ || !contents_) {
      return;
    }
    const GURL url = contents_->GetVisibleURL();
    const std::u16string title = contents_->GetTitle();
    view_->SetPage(title == base::UTF8ToUTF16(url.spec()) ? std::u16string()
                                                           : title,
                   base::UTF8ToUTF16(spaces::SiteOf(url)));
    if (widget_) {
      widget_->UpdateWindowTitle();
      ListLittleBroWindow(widget_.get(), GetWindowTitle());
    }
  }

  void UpdateSpace() {
    const spaces::Space* space = ChosenSpace();
    if (!space || !view_) {
      return;
    }
    view_->SetSpace(base::UTF8ToUTF16(space->name),
                    spaces::AccentColor(space->hue));
  }

  // Sends the page to Space `space_id` instead; opened again in its profile
  // when it is of another.
  void ChooseSpace(const std::string& space_id) {
    space_id_ = space_id;
    UpdateSpace();
    if (contents_ && ProfileId() != page_profile_id_) {
      const GURL url = contents_->GetVisibleURL();
      MakeContents(url);
    }
  }

  // "Toujours ouvrir… ici": a rule for the site or the app, then the page
  // goes there now.
  void AddRule(spaces::LinkRule::Kind kind) {
    SpacesController* controller = Controller();
    if (!controller || !contents_) {
      return;
    }
    PrefService* prefs = profile_->GetPrefs();
    std::vector<spaces::LinkRule> rules = spaces::LoadLinkRules(prefs);
    if (kind == spaces::LinkRule::Kind::kApp) {
      spaces::AddLinkRule(rules, {kind, source_.bundle_id, source_.app_name,
                                  space_id_});
    } else {
      const std::string site = spaces::SiteOf(contents_->GetVisibleURL());
      spaces::AddLinkRule(rules, {kind, site, site, space_id_});
    }
    spaces::SaveLinkRules(prefs, rules);
    Keep();
  }

  void ShowSpaceMenu() {
    SpacesController* controller = Controller();
    if (!controller || !view_ || BroMenu::ClosedJustNow()) {
      return;
    }
    const spaces::Space* chosen = ChosenSpace();
    BroMenu::ShowBelow(
        view_->space_chip(),
        base::BindRepeating(
            [](base::WeakPtr<LittleBro> self) {
              BroMenu::Page page;
              SpacesController* c = self ? self->Controller() : nullptr;
              if (!c) {
                return page;
              }
              for (const spaces::Space& space : c->spaces()) {
                page.items.push_back(
                    {.text = base::UTF8ToUTF16(space.name),
                     .dot = spaces::AccentColor(space.hue),
                     .dot_size = 9,
                     .trailing = space.id == self->space_id_ ? u"✓" : u"",
                     .run = base::BindRepeating(
                         [](base::WeakPtr<LittleBro> self, std::string id) {
                           if (self) {
                             self->ChooseSpace(id);
                           }
                         },
                         self, space.id)});
              }
              const spaces::Space* chosen = self->ChosenSpace();
              const std::u16string space_name =
                  chosen ? base::UTF8ToUTF16(chosen->name) : u"";
              const std::string site =
                  self->contents_
                      ? spaces::SiteOf(self->contents_->GetVisibleURL())
                      : std::string();
              if (!site.empty()) {
                page.items.push_back(
                    {.text = Tr(u"Toujours ouvrir $1 dans « $2 »",
                                {base::UTF8ToUTF16(site), space_name}),
                     .icon = Icon::kGlobe,
                     .run = base::BindRepeating(
                         [](base::WeakPtr<LittleBro> self) {
                           if (self) {
                             self->AddRule(spaces::LinkRule::Kind::kSite);
                           }
                         },
                         self),
                     .separator_before = true});
              }
              if (!self->source_.bundle_id.empty()) {
                page.items.push_back(
                    {.text = Tr(u"Toujours ouvrir les liens de $1 dans « $2 »",
                                {base::UTF8ToUTF16(self->source_.app_name),
                                 space_name}),
                     .icon = Icon::kLittleWindow,
                     .run = base::BindRepeating(
                         [](base::WeakPtr<LittleBro> self) {
                           if (self) {
                             self->AddRule(spaces::LinkRule::Kind::kApp);
                           }
                         },
                         self),
                     .separator_before = site.empty()});
              }
              return page;
            },
            weak_factory_.GetWeakPtr()),
        chosen ? spaces::AccentColor(chosen->hue) : SK_ColorBLUE);
  }

  void CopyLink() {
    if (!contents_ || !view_) {
      return;
    }
    ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
        .WriteText(base::UTF8ToUTF16(contents_->GetVisibleURL().spec()));
    // A check mark for a moment.
    view_->copy_button()->SetIcon(Icon::kCheck);
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<LittleBro> self) {
              if (self && self->view_) {
                self->view_->copy_button()->SetIcon(Icon::kLink);
              }
            },
            weak_factory_.GetWeakPtr()),
        base::Milliseconds(1200));
  }

  // views::WidgetDelegate:
  std::u16string GetWindowTitle() const override {
    return contents_ && !contents_->GetTitle().empty() ? contents_->GetTitle()
                                                       : Tr(u"Little Bro");
  }

  base::WeakPtr<SpacesController> controller_;
  const raw_ptr<Profile> profile_;
  std::string space_id_;
  std::string page_profile_id_;
  const ExternalLinkSource source_;
  std::unique_ptr<content::WebContents> contents_;
  std::unique_ptr<views::Widget> widget_;
  raw_ptr<LittleBroView> view_ = nullptr;
  std::unique_ptr<PageDialogs> dialogs_;
  std::unique_ptr<SideActions> actions_;
  bool closing_ = false;
  base::Time last_used_;
  base::RepeatingTimer archive_timer_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<LittleBro> weak_factory_{this};
};

}  // namespace

namespace {

// The last used Bro window (not a private one).
SpacesController* LastController() {
  SpacesController* controller = nullptr;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        SpacesController* c = SpacesController::FromWindow(window);
        if (c && !window->GetProfile()->IsOffTheRecord()) {
          controller = c;
          return false;
        }
        return true;
      });
  return controller;
}

}  // namespace

bool RouteExternalLinks(const std::vector<GURL>& urls,
                        const ExternalLinkSource& source) {
  SpacesController* controller = LastController();
  if (!controller) {
    return false;
  }
  PrefService* prefs = controller->profile()->GetPrefs();
  const std::vector<spaces::LinkRule> rules = spaces::LoadLinkRules(prefs);
  std::vector<std::string> space_ids;
  for (const spaces::Space& space : controller->spaces()) {
    space_ids.push_back(space.id);
  }
  const bool little_bro = prefs->GetBoolean(spaces::kLittleBroPref);
  const spaces::LinkSource link_source{source.bundle_id, source.app_name};
  // The click in the other app counts as one in the page: the page may open
  // an app (a sign-in going back to it, Figma…) right away. Chromium allows
  // one per click, and the last one may have been used.
  ExternalProtocolHandler::PermitLaunchUrl();
  for (const GURL& url : urls) {
    if (base::CommandLine::ForCurrentProcess()->HasSwitch("bro-log-links")) {
      LOG(ERROR) << "Bro link: " << url.spec() << " from \""
                 << source.bundle_id << "\" (" << source.app_name << ")";
    }
    if (Invites* invites = Invites::ForProfile(controller->profile())) {
      invites->OnLinkOpened(url);
    }
    if (std::optional<spaces::LinkRule> rule =
            spaces::MatchLinkRule(rules, url, link_source, space_ids)) {
      controller->OpenInSpace(rule->space_id, url);
    } else if (little_bro) {
      OpenInLittleBro(controller, url, source);
    } else {
      controller->OpenInNewTab(url);
    }
  }
  return true;
}

void OpenInLittleBro(SpacesController* controller,
                     const GURL& url,
                     const ExternalLinkSource& source) {
  Windows().push_back(std::make_unique<LittleBro>(controller, url, source));
}

void OpenNewLittleBro(SpacesController* controller) {
  if (!controller) {
    controller = LastController();
  }
  if (!controller) {
    return;
  }
  Windows().push_back(
      std::make_unique<LittleBro>(controller, GURL(), ExternalLinkSource()));
  // Development aid: --bro-little-bro-type=TEXT, as if typed then ↵.
  const std::string typed =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-little-bro-type");
  if (!typed.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&LittleBro::FinishEditing,
                       Windows().back()->GetWeakPtr(),
                       std::optional<std::u16string>(base::UTF8ToUTF16(typed))),
        base::Seconds(1));
  }
}

void ApplyLittleBroHotKey(PrefService* prefs) {
  static bool on = false;
  on = prefs->GetBoolean(spaces::kLittleBroPref);
  auto apply = [] {
    const shortcuts::ShortcutService& service =
        shortcuts::ShortcutService::Get();
    const std::vector<shortcuts::Shortcut>& mine =
        service.map().For(IDC_BRO_LITTLE_BRO);
    std::optional<shortcuts::Shortcut> shortcut;
    // Not a key that other apps type or edit text with, nor F5 alone: those
    // work in Bro only.
    if (on && !service.recording() && !mine.empty() &&
        (mine.front().modifiers & ~shortcuts::kShift) &&
        !shortcuts::EditsText(mine.front())) {
      shortcut = mine.front();
    }
    SetLittleBroHotKey(shortcut,
                       base::BindRepeating([] { OpenNewLittleBro(nullptr); }));
  };
  static const base::NoDestructor<base::CallbackListSubscription> changed(
      shortcuts::ShortcutService::Get().RegisterOnChanged(
          base::BindRepeating(apply)));
  apply();
}

std::vector<views::Widget*> LittleBroWidgets() {
  std::vector<views::Widget*> widgets;
  for (const auto& window : Windows()) {
    if (window->widget()) {
      widgets.push_back(window->widget());
    }
  }
  return widgets;
}

}  // namespace bro
