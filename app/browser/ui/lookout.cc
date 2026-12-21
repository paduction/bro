#include "bro/browser/ui/lookout.h"

#include <string>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/link_preview.h"
#include "bro/browser/ui/page_dialogs.h"
#include "bro/browser/ui/side_actions.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/window_open_disposition.h"
#include "ui/compositor/layer.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/views/animation/animation_builder.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace bro {

namespace {

constexpr int kHeaderHeight = 40;
constexpr int kRadius = 12;
// Around the card, inside the web zone (its actions on the right).
constexpr int kMarginX = SideActions::kRoom;
constexpr int kMarginY = 22;

SkColor CardColor(bool dark) {
  return dark ? SkColorSetRGB(0x2C, 0x2D, 0x31) : SK_ColorWHITE;
}

}  // namespace

// The card: a header (the page's title and site), the page.
class LookoutView : public views::View {
  METADATA_HEADER(LookoutView, views::View)

 public:
  explicit LookoutView(content::BrowserContext* context) {
    title_ = AddChildView(std::make_unique<views::Label>());
    title_->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
    title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_->SetElideBehavior(gfx::ELIDE_TAIL);
    title_->SetAutoColorReadabilityEnabled(false);
    // On a translucent layer: no subpixel text.
    title_->SetSubpixelRenderingEnabled(false);
    host_ = AddChildView(std::make_unique<views::Label>());
    host_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-1));
    host_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    host_->SetAutoColorReadabilityEnabled(false);
    host_->SetSubpixelRenderingEnabled(false);
    web_view_ = AddChildView(std::make_unique<views::WebView>(context));
  }

  views::WebView* web_view() { return web_view_; }

  void SetPage(const std::u16string& title, const std::u16string& host) {
    title_->SetText(title.empty() ? host : title);
    host_->SetText(title.empty() ? u"" : host);
    InvalidateLayout();
  }

  // views::View:
  void Layout(PassKey) override {
    const int x = 16;
    const int room = std::max(0, width() - 2 * x);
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
  raw_ptr<views::WebView> web_view_ = nullptr;
};

BEGIN_METADATA(LookoutView)
END_METADATA

Lookout::Lookout(BrowserView* browser_view, SpacesController* controller)
    : browser_view_(browser_view),
      controller_(controller),
      preview_(std::make_unique<LinkPreview>(browser_view,
                                             controller->profile())) {}

Lookout::~Lookout() {
  preview_.reset();
  actions_.reset();
  dialogs_.reset();
  card_observation_.Reset();
  window_observation_.Reset();
  widget_.reset();
  contents_.reset();
}

gfx::Rect Lookout::CardBounds() const {
  gfx::Rect zone = browser_view_->multi_contents_view()->GetBoundsInScreen();
  zone.Inset(gfx::Insets::VH(std::min(kMarginY, zone.height() / 10),
                             kMarginX));
  return zone;
}

bool Lookout::Open(content::WebContents* source,
                   const content::OpenURLParams& params) {
  views::Widget* window = browser_view_->GetWidget();
  if (!window) {
    return false;
  }
  // A link opening a new tab (not ⇧-clicked): only from a favorite's or a
  // pinned site's tab (Gmail, Notion…), to another site (Arc's Peek).
  if (params.disposition != WindowOpenDisposition::kNewWindow) {
    const tabs::TabInterface* tab =
        tabs::TabInterface::MaybeGetFromContents(source);
    Profile* profile = controller_->profile();
    if (!tab || !profile ||
        !profile->GetPrefs()->GetBoolean(spaces::kPinnedLinksLookoutPref) ||
        !(controller_->IsFavoriteTab(tab) || controller_->IsPinnedTab(tab)) ||
        IsSameSite(source->GetLastCommittedURL(), params.url)) {
      return false;
    }
  }
  if (!contents_) {
    // In the source page's storage (its Space's, when Spaces are separate),
    // without a link to it (no opener).
    content::BrowserContext* context = source->GetBrowserContext();
    const content::StoragePartitionConfig config =
        source->GetPrimaryMainFrame()->GetStoragePartition()->GetConfig();
    content::WebContents::CreateParams create_params(
        context,
        config.is_default()
            ? content::SiteInstance::CreateForURL(context, params.url)
            : content::SiteInstance::CreateForFixedStoragePartition(
                  context, params.url, config));
    create_params.initially_hidden = false;
    contents_ = content::WebContents::Create(create_params);
    contents_->SetDelegate(this);
    Observe(contents_.get());
  }
  content::NavigationController::LoadURLParams load(params.url);
  load.referrer = params.referrer;
  load.transition_type = ui::PAGE_TRANSITION_LINK;
  contents_->GetController().LoadURLWithParams(load);

  if (!widget_) {
    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams init(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_POPUP);
    init.parent = window->GetNativeView();
    init.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    init.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
    init.rounded_corners = gfx::RoundedCornersF(kRadius);
    init.activatable = views::Widget::InitParams::Activatable::kYes;
    init.bounds = CardBounds();
    init.name = "BroLookout";
    widget_->Init(std::move(init));
    view_ = widget_->SetContentsView(
        std::make_unique<LookoutView>(source->GetBrowserContext()));
    view_->SetPaintToLayer();
    view_->layer()->SetFillsBoundsOpaquely(false);
    view_->web_view()->SetWebContents(contents_.get());
    dialogs_ =
        std::make_unique<PageDialogs>(contents_.get(), view_->web_view());
    card_observation_.Observe(widget_.get());
    window_observation_.Observe(window);
    widget_->Show();
    widget_->Activate();
    view_->web_view()->RequestFocus();
    std::vector<SideActions::Action> actions;
    actions.push_back({Icon::kX, Tr(u"Fermer · Échap"),
                       base::BindRepeating(&Lookout::Close,
                                           weak_factory_.GetWeakPtr())});
    actions.push_back({Icon::kExpand, Tr(u"Garder dans un onglet · ⌘↵"),
                       base::BindRepeating(&Lookout::Keep,
                                           weak_factory_.GetWeakPtr(), false)});
    actions.push_back(
        {Icon::kSplit, Tr(u"Ouvrir en split · ⌥⌘S"),
         base::BindRepeating(&Lookout::Keep, weak_factory_.GetWeakPtr(), true),
         base::BindRepeating(
             [](base::WeakPtr<SpacesController> controller) {
               return controller && controller->CanSplitNextToShown();
             },
             controller_->GetWeakPtr())});
    actions_ = std::make_unique<SideActions>(widget_.get(), kHeaderHeight,
                                             std::move(actions));
    // bro-in: 180 ms, from slightly smaller.
    ui::Layer* layer = view_->layer();
    const gfx::Rect bounds = widget_->GetWindowBoundsInScreen();
    gfx::Transform start;
    start.Translate(bounds.width() / 2.0f, bounds.height() / 2.0f);
    start.Scale(0.97f, 0.97f);
    start.Translate(-bounds.width() / 2.0f, -bounds.height() / 2.0f);
    layer->SetTransform(start);
    layer->SetOpacity(0);
    views::AnimationBuilder()
        .Once()
        .SetDuration(base::Milliseconds(180))
        .SetTransform(layer, gfx::Transform(), gfx::Tween::FAST_OUT_SLOW_IN_3)
        .SetOpacity(layer, 1, gfx::Tween::FAST_OUT_SLOW_IN_3);
  }
  UpdateHeader();
  return true;
}

void Lookout::Close() {
  actions_.reset();
  dialogs_.reset();
  card_observation_.Reset();
  window_observation_.Reset();
  view_ = nullptr;
  // Not from inside the card's own event handling.
  if (widget_) {
    std::unique_ptr<views::Widget> widget = std::move(widget_);
    widget->CloseNow();
  }
  Observe(nullptr);
  contents_.reset();
}

void Lookout::Keep(bool split) {
  if (!contents_) {
    return;
  }
  dialogs_.reset();
  if (view_) {
    view_->web_view()->SetWebContents(nullptr);
  }
  std::unique_ptr<content::WebContents> contents = std::move(contents_);
  contents->SetDelegate(nullptr);
  Close();
  if (split) {
    controller_->AdoptNextToShown(std::move(contents));
    return;
  }
  TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  model->AddWebContents(std::move(contents), model->active_index() + 1,
                        ui::PAGE_TRANSITION_LINK, AddTabTypes::ADD_ACTIVE);
}

void Lookout::UpdateHeader() {
  if (!view_ || !contents_) {
    return;
  }
  const GURL url = contents_->GetVisibleURL();
  view_->SetPage(contents_->GetTitle() == base::UTF8ToUTF16(url.spec())
                     ? std::u16string()
                     : contents_->GetTitle(),
                 base::UTF8ToUTF16(url.host()));
}

content::WebContents* Lookout::OpenURLFromTab(
    content::WebContents* source,
    const content::OpenURLParams& params,
    base::OnceCallback<void(content::NavigationHandle&)>
        navigation_handle_callback) {
  if (params.disposition == WindowOpenDisposition::kCurrentTab) {
    content::NavigationController::LoadURLParams load(params);
    source->GetController().LoadURLWithParams(load);
    return source;
  }
  // Elsewhere (a new tab...): the window's business.
  return browser_view_->browser()->OpenURL(
      params, std::move(navigation_handle_callback));
}

content::WebContents* Lookout::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  // A page the card's page opened: a tab of the window.
  if (!user_gesture) {
    if (was_blocked) {
      *was_blocked = true;
    }
    return nullptr;
  }
  TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  content::WebContents* raw = new_contents.get();
  model->AddWebContents(std::move(new_contents), -1, ui::PAGE_TRANSITION_LINK,
                        AddTabTypes::ADD_ACTIVE);
  return raw;
}

bool Lookout::HandleKeyboardEvent(content::WebContents* source,
                                  const input::NativeWebKeyboardEvent& event) {
  if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown) {
    return false;
  }
  const bool command = event.GetModifiers() & blink::WebInputEvent::kMetaKey;
  if (event.windows_key_code == ui::VKEY_ESCAPE ||
      (command && event.windows_key_code == ui::VKEY_W)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&Lookout::Close, weak_factory_.GetWeakPtr()));
    return true;
  }
  const bool split = command &&
                     (event.GetModifiers() & blink::WebInputEvent::kAltKey) &&
                     event.windows_key_code == ui::VKEY_S;
  if (split || (command && event.windows_key_code == ui::VKEY_RETURN)) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&Lookout::Keep, weak_factory_.GetWeakPtr(), split));
    return true;
  }
  return false;
}

void Lookout::TitleWasSet(content::NavigationEntry* entry) {
  UpdateHeader();
}

void Lookout::DidFinishNavigation(content::NavigationHandle* handle) {
  UpdateHeader();
}

void Lookout::OnWidgetActivationChanged(views::Widget* widget, bool active) {
  // A click outside the card (in the window, or another app) closes it; not
  // a dialog over its page.
  // Development aid: --bro-keep-lookout, tested with Bro in the background.
  if (widget == widget_.get() && !active &&
      !base::CommandLine::ForCurrentProcess()->HasSwitch("bro-keep-lookout")) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Lookout> self) {
                         if (self && self->widget_ &&
                             !self->widget_->IsActive() &&
                             !(self->dialogs_ && self->dialogs_->IsOpen())) {
                           self->Close();
                         }
                       },
                       weak_factory_.GetWeakPtr()));
  }
}

void Lookout::OnWidgetBoundsChanged(views::Widget* widget,
                                    const gfx::Rect& new_bounds) {
  if (widget != widget_.get() && widget_) {
    widget_->SetBounds(CardBounds());
  }
}

void Lookout::OnWidgetDestroying(views::Widget* widget) {
  // The window closing.
  actions_.reset();
  dialogs_.reset();
  card_observation_.Reset();
  window_observation_.Reset();
  view_ = nullptr;
  if (widget != widget_.get()) {
    widget_.reset();
  }
}

}  // namespace bro
