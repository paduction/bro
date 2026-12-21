#include "bro/browser/ui/onboarding.h"

#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/base64.h"
#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "bro/browser/import/import_source.h"
#include "bro/browser/spaces/arc_import.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_settings.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/onboarding/onboarding_page.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "chrome/common/chrome_switches.h"
#include "components/input/native_web_keyboard_event.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "third_party/blink/public/common/input/web_input_event.h"
#include "ui/base/hit_test.h"
#include "ui/base/page_transition_types.h"
#include "ui/compositor/layer.h"
#include "ui/display/screen.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "ui/views/widget/widget_observer.h"
#include "ui/views/window/frame_view.h"
#include "url/gurl.h"

namespace bro {

namespace {

// The prototype's window: 1080 × 700, 18 px corners.
constexpr gfx::Size kSize(1080, 700);
constexpr float kRadius = 18;
// Under the page (its background, dark or light as the Mac) until it paints.
constexpr SkColor kBackgroundDark = SkColorSetRGB(0x07, 0x0A, 0x1C);
constexpr SkColor kBackgroundLight = SkColorSetRGB(0xF4, 0xF6, 0xFC);
// The window moves by its top 56 px, but for the page's window buttons (on
// the left) and its "Passer la visite" (on the right).
constexpr int kDragHeight = 56;
constexpr int kButtonsWidth = 80;
constexpr int kSkipWidth = 190;

// The current "Quoi de neuf", one more each time its page has some to show.
constexpr int kNews = 1;

// No frame: the page draws the window. Its top edge drags the window.
class OnboardingFrameView : public views::FrameView {
 public:
  explicit OnboardingFrameView(views::Widget* widget) : widget_(widget) {}

  gfx::Rect GetBoundsForClientView() const override { return bounds(); }

  int NonClientHitTest(const gfx::Point& point) override {
    if (!bounds().Contains(point)) {
      return HTNOWHERE;
    }
    if (!widget_->IsFullscreen() && point.y() < kDragHeight &&
        point.x() > kButtonsWidth && point.x() < width() - kSkipWidth) {
      return HTCAPTION;
    }
    return HTCLIENT;
  }

 private:
  const raw_ptr<views::Widget> widget_;
};

class Onboarding;
std::unique_ptr<Onboarding>& Instance() {
  static base::NoDestructor<std::unique_ptr<Onboarding>> instance;
  return *instance;
}

class Onboarding : public views::WidgetDelegate,
                   public views::WidgetObserver,
                   public content::WebContentsDelegate,
                   public content::WebContentsObserver,
                   public ProfileObserver {
 public:
  // `arc_importer`: at the first launch, the window's Spaces, into which the
  // end offers to import Arc's (when Arc is on this Mac). `try_it`: it is
  // "Quoi de neuf" instead.
  Onboarding(Profile* profile,
             views::Widget* parent,
             base::WeakPtr<SpacesController> arc_importer,
             TryNewsCallback try_it = {})
      : news_(!try_it.is_null()),
        arc_importer_(std::move(arc_importer)),
        try_it_(std::move(try_it)) {
    SetTitle(news_ ? Tr(u"Quoi de neuf dans Bro") : Tr(u"Bienvenue dans Bro"));
    SetCanResize(false);
    SetCanMinimize(true);
    SetCanMaximize(false);
    SetCanFullscreen(true);
    SetFrameViewFactory(base::BindRepeating(
        [](views::Widget* widget) -> std::unique_ptr<views::FrameView> {
          return std::make_unique<OnboardingFrameView>(widget);
        }));
    profile_observation_.Observe(profile);

    contents_ =
        content::WebContents::Create(content::WebContents::CreateParams(profile));
    contents_->SetDelegate(this);
    Observe(contents_.get());

    auto web_view = std::make_unique<views::WebView>(profile);
    web_view->SetWebContents(contents_.get());
    web_view_ = web_view.get();
    SetContentsView(std::move(web_view));

    widget_ = std::make_unique<views::Widget>();
    views::Widget::InitParams params(
        views::Widget::InitParams::CLIENT_OWNS_WIDGET,
        views::Widget::InitParams::TYPE_WINDOW);
    params.delegate = this;
    params.remove_standard_frame = true;
    params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
    params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
    params.name = "BroOnboarding";
    gfx::Rect bounds =
        parent ? display::Screen::Get()
                     ->GetDisplayNearestWindow(parent->GetNativeWindow())
                     .work_area()
               : display::Screen::Get()->GetPrimaryDisplay().work_area();
    bounds.ClampToCenteredSize(kSize);
    params.bounds = bounds;
    widget_->Init(std::move(params));
    widget_observation_.Observe(widget_.get());
    // Only the onboarding shows: the browser window waits, hidden, until it
    // closes (and is hidden again if it was about to show). "Quoi de neuf"
    // leaves it there.
    if (parent) {
      parent_ = parent->GetWeakPtr();
    }
    if (parent && !news_) {
      parent_observation_.Observe(parent);
      parent->Hide();
    }
    PrepareOnboardingWindow(widget_.get());
    UpdateCorners();

    // The page's background until it paints, then shown (no white flash);
    // shown anyway after a second.
    contents_->SetPageBaseBackgroundColor(
        ui::NativeTheme::GetInstanceForWeb()->preferred_color_scheme() ==
                ui::NativeTheme::PreferredColorScheme::kDark
            ? kBackgroundDark
            : kBackgroundLight);
    if (arc_importer_) {
      // Whether Arc or another browser is here, off the UI thread (a moment).
      base::ThreadPool::PostTaskAndReplyWithResult(
          FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
          base::BindOnce([] {
            return base::PathExists(spaces::ArcSidebarPath())
                       ? std::string("arc")
                   : importer::DetectImportSources().empty()
                       ? std::string()
                       : std::string("import");
          }),
          base::BindOnce(&Onboarding::LoadPage, weak_factory_.GetWeakPtr()));
    } else {
      LoadPage(std::string());
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(&Onboarding::ShowWindow, weak_factory_.GetWeakPtr()),
        base::Seconds(1));
  }

  // The page, its assets inlined; its fragment says "en" when Bro is in
  // English, and `offer`: "arc" when its end asks about Arc, "import" about
  // another browser, or nothing.
  void LoadPage(std::string offer) {
    if (!contents_) {
      return;
    }
    std::vector<std::string> flags;
    if (news_) {
      flags.push_back("news");
    }
    if (!IsFrench()) {
      flags.push_back("en");
    }
    if (!offer.empty()) {
      flags.push_back(std::move(offer));
    }
    std::string url = "data:text/html;charset=utf-8;base64," +
                      base::Base64Encode(kOnboardingPage);
    if (!flags.empty()) {
      url += "#" + base::JoinString(flags, ",");
    }
    contents_->GetController().LoadURL(GURL(url), content::Referrer(),
                                       ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
                                       std::string());
  }

  // "Importer" at the end: Arc's Spaces and favorites, then the page shows
  // what came in ("done:SPACES:PINNED:FAVORITES", or "none" when Arc's
  // sidebar could not be read).
  void ImportFromArc() {
    if (!arc_importer_ || importing_) {
      return;
    }
    importing_ = true;
    arc_importer_->ImportFromArc(base::BindOnce(
        [](base::WeakPtr<Onboarding> self,
           std::optional<SpacesController::ArcImportResult> result) {
          if (!self) {
            return;
          }
          self->importing_ = false;
          self->SetArcState(
              result ? "done:" + base::NumberToString(result->spaces) + ":" +
                           base::NumberToString(result->pinned) + ":" +
                           base::NumberToString(result->favorites)
                     : std::string("none"));
        },
        weak_factory_.GetWeakPtr()));
  }

  // To the page, which watches its root's data-arc (from an isolated world:
  // the page itself has no privileges).
  void SetArcState(const std::string& state) {
    if (!contents_) {
      return;
    }
    contents_->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
        u"document.documentElement.dataset.arc = '" +
            base::UTF8ToUTF16(state) + u"';",
        base::NullCallback(), ISOLATED_WORLD_ID_CHROME_INTERNAL);
  }

  ~Onboarding() override {
    widget_observation_.Reset();
    widget_.reset();
    web_view_ = nullptr;
    contents_.reset();
  }

  void ShowWindow() {
    if (closing_ || widget_->IsVisible()) {
      return;
    }
    widget_->Show();
    web_view_->RequestFocus();
    // The window's shadow follows its rounded corners once drawn.
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<Onboarding> self) {
              if (self && self->widget_) {
                InvalidateOnboardingShadow(self->widget_.get());
              }
            },
            weak_factory_.GetWeakPtr()),
        base::Milliseconds(300));
  }

  // The prototype's 18 px corners, none in full screen.
  void UpdateCorners() {
    ui::Layer* layer = widget_->GetLayer();
    if (!layer) {
      return;
    }
    layer->SetFillsBoundsOpaquely(false);
    layer->SetRoundedCornerRadius(
        gfx::RoundedCornersF(widget_->IsFullscreen() ? 0 : kRadius));
    layer->SetIsFastRoundedCorner(true);
  }

  // content::WebContentsObserver:
  void DidFirstVisuallyNonEmptyPaint() override { ShowWindow(); }

  void Activate() { widget_->Activate(); }

  // Closes the window, the browser window back first (not when quitting);
  // this goes after (posted: it may be in its call).
  void Close(bool show_parent = true) {
    if (closing_) {
      return;
    }
    closing_ = true;
    parent_observation_.Reset();
    if (parent_) {
      if (!news_) {
        ConcealWindowForOnboarding(parent_.get(), false);
      }
      if (show_parent) {
        parent_->Show();
        parent_->Activate();
      }
    }
    widget_->Hide();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce([] { Instance().reset(); }));
  }

  // content::WebContentsObserver: the page's commands come in its title.
  void TitleWasSet(content::NavigationEntry* entry) override {
    const std::vector<std::string> parts =
        base::SplitString(base::UTF16ToUTF8(entry ? entry->GetTitle() : u""),
                          ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_ALL);
    if (parts.size() < 2 || parts[0] != "bro") {
      return;
    }
    if (parts[1] == "close") {
      Close();
    } else if (parts[1] == "minimize") {
      widget_->Minimize();
    } else if (parts[1] == "fullscreen") {
      widget_->SetFullscreen(!widget_->IsFullscreen());
    } else if (parts[1] == "arc-import") {
      ImportFromArc();
    } else if (parts[1] == "import-more" && arc_importer_) {
      // The rest is chosen in the Réglages, over the browser window.
      base::WeakPtr<SpacesController> controller = arc_importer_;
      Close();
      ShowBroSettingsAt(controller.get(), SettingsPage::kImport);
    } else if (parts[1] == "try" && parts.size() > 2 && try_it_) {
      // In the browser window, back in front.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(std::move(try_it_), parts[2]));
      Close();
    }
  }

  // content::WebContentsDelegate: ⌘W and Esc close it (Esc first leaves full
  // screen); handled here, they don't reach the browser window behind.
  bool HandleKeyboardEvent(
      content::WebContents* source,
      const input::NativeWebKeyboardEvent& event) override {
    if (event.GetType() != blink::WebInputEvent::Type::kRawKeyDown) {
      return false;
    }
    const bool command =
        event.GetModifiers() & blink::WebInputEvent::kMetaKey;
    if (event.windows_key_code == ui::VKEY_ESCAPE && widget_->IsFullscreen()) {
      widget_->SetFullscreen(false);
      return true;
    }
    if ((command && event.windows_key_code == ui::VKEY_W) ||
        event.windows_key_code == ui::VKEY_ESCAPE) {
      Close();
      return true;
    }
    return false;
  }

  // views::WidgetObserver:
  void OnWidgetBoundsChanged(views::Widget* widget,
                             const gfx::Rect& new_bounds) override {
    UpdateCorners();
  }

  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override {
    if (widget != widget_.get() && visible && !closing_) {
      // The browser window showing (at start-up): hidden again, after.
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](base::WeakPtr<views::Widget> parent) {
                           if (parent && Instance()) {
                             parent->Hide();
                           }
                         },
                         parent_));
    }
  }

  // Closed from outside (quitting).
  void OnWidgetDestroying(views::Widget* widget) override {
    if (widget != widget_.get()) {
      parent_observation_.Reset();
      return;
    }
    widget_observation_.Reset();
    Close(/*show_parent=*/false);
  }

  // ProfileObserver: its page goes before its profile.
  void OnProfileWillBeDestroyed(Profile* profile) override {
    profile_observation_.Reset();
    web_view_->SetWebContents(nullptr);
    Observe(nullptr);
    contents_.reset();
    Close(/*show_parent=*/false);
  }

 private:
  std::unique_ptr<content::WebContents> contents_;
  raw_ptr<views::WebView> web_view_ = nullptr;
  std::unique_ptr<views::Widget> widget_;
  bool closing_ = false;
  // "Quoi de neuf", not the onboarding.
  const bool news_;
  base::WeakPtr<SpacesController> arc_importer_;
  TryNewsCallback try_it_;
  bool importing_ = false;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  // The browser window, hidden meanwhile.
  base::WeakPtr<views::Widget> parent_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      parent_observation_{this};
  base::ScopedObservation<Profile, ProfileObserver> profile_observation_{this};
  base::WeakPtrFactory<Onboarding> weak_factory_{this};
};

}  // namespace

void ShowOnboarding(Profile* profile, views::Widget* parent) {
  if (Instance()) {
    Instance()->Activate();
    return;
  }
  Instance() = std::make_unique<Onboarding>(profile, parent, nullptr);
}

void ShowNews(Profile* profile, views::Widget* parent, TryNewsCallback try_it) {
  if (Instance()) {
    Instance()->Activate();
    return;
  }
  profile->GetPrefs()->SetInteger(spaces::kNewsSeenPref, kNews);
  Instance() =
      std::make_unique<Onboarding>(profile, parent, nullptr, std::move(try_it));
}

bool TakeNewsToShow(Profile* profile) {
  static bool tested = false;
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  if (command_line->HasSwitch("bro-news-test")) {
    return !std::exchange(tested, true);
  }
  PrefService* prefs = profile->GetPrefs();
  return !Instance() && !profile->IsOffTheRecord() &&
         !command_line->HasSwitch(switches::kNoFirstRun) &&
         prefs->GetBoolean(spaces::kOnboardingDonePref) &&
         prefs->GetInteger(spaces::kNewsSeenPref) < kNews;
}

bool WillShowOnboardingAtFirstRun(Profile* profile) {
  const base::CommandLine* command_line =
      base::CommandLine::ForCurrentProcess();
  return !Instance() &&
         (command_line->HasSwitch("bro-onboarding-test") ||
          (!command_line->HasSwitch(switches::kNoFirstRun) &&
           !profile->IsOffTheRecord() &&
           !profile->GetPrefs()->GetBoolean(spaces::kOnboardingDonePref)));
}

void MaybeShowOnboardingAtFirstRun(SpacesController* controller,
                                   views::Widget* parent) {
  Profile* profile = controller->profile();
  if (!WillShowOnboardingAtFirstRun(profile)) {
    return;
  }
  // Once: it can be seen again from the Help menu (without the question
  // about Arc: the Réglages de Bro import from it too).
  profile->GetPrefs()->SetBoolean(spaces::kOnboardingDonePref, true);
  profile->GetPrefs()->SetInteger(spaces::kNewsSeenPref, kNews);
  Instance() =
      std::make_unique<Onboarding>(profile, parent, controller->GetWeakPtr());
}

}  // namespace bro
