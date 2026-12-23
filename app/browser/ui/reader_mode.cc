#include "bro/browser/ui/reader_mode.h"

#include <algorithm>
#include <string_view>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/reader/reader_scripts.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/common/chrome_isolated_world_ids.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "third_party/blink/public/mojom/devtools/console_message.mojom.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_id.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/accessibility/view_accessibility.h"

namespace bro {

namespace {

constexpr char kMessagePrefix[] = "bro-reader:";
constexpr int kIconSize = 14;
// Single-page apps change their article without loading a page: checked
// again a moment after.
constexpr base::TimeDelta kSameDocumentDelay = base::Milliseconds(1200);

std::u16string FromUtf8(base::span<const uint8_t> utf8) {
  return base::UTF8ToUTF16(
      std::string_view(reinterpret_cast<const char*>(utf8.data()), utf8.size()));
}

// One copy of each script for the whole run.
const std::u16string& ReaderableScript() {
  static base::NoDestructor<std::u16string> script(FromUtf8(kReaderableScript));
  return *script;
}

const std::u16string& ReaderScript() {
  static base::NoDestructor<std::u16string> script(FromUtf8(kReaderScript));
  return *script;
}

PrefService* PrefsFor(content::WebContents* contents) {
  // Private windows too keep the settings of the profile.
  return profiles::BroProfileOf(contents)
      ->GetOriginalProfile()
      ->GetPrefs();
}

bool IsReadableUrl(const GURL& url) {
  return url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile();
}

// What reader.js needs: the saved settings, the Space's color, the browser's
// language and the words of its controls in it.
std::string Options(content::WebContents* contents, SkColor accent) {
  base::DictValue strings;
  strings.Set("minutes", Tr(u"$1 min de lecture"));
  strings.Set("smaller", Tr(u"Texte plus petit"));
  strings.Set("bigger", Tr(u"Texte plus grand"));
  strings.Set("toSans", Tr(u"Police sans empattements"));
  strings.Set("toSerif", Tr(u"Police à empattements"));
  strings.Set("auto", Tr(u"Comme le Mac"));
  strings.Set("light", Tr(u"Clair"));
  strings.Set("sepia", Tr(u"Sépia"));
  strings.Set("dark", Tr(u"Sombre"));
  strings.Set("listen", Tr(u"Écouter"));
  strings.Set("listenHint", Tr(u"Lire l’article à voix haute"));
  strings.Set("pause", Tr(u"Pause"));
  strings.Set("resume", Tr(u"Reprendre"));
  strings.Set("close", Tr(u"Quitter le mode lecture (Échap)"));
  strings.Set("none", Tr(u"Pas d’article à lire sur cette page"));
  base::DictValue options;
  options.Set("prefs", PrefsFor(contents)->GetDict(spaces::kReaderPref).Clone());
  options.Set("accent", base::StringPrintf("#%02x%02x%02x", SkColorGetR(accent),
                                           SkColorGetG(accent),
                                           SkColorGetB(accent)));
  options.Set("lang", IsFrench() ? "fr" : "en");
  options.Set("strings", std::move(strings));
  std::string json;
  base::JSONWriter::Write(options, &json);
  return json;
}

SkColor AccentOf(SpacesController* controller) {
  return spaces::AccentColor(controller->active_space().hue);
}

content::WebContents* ActiveContents(SpacesController* controller) {
  tabs::TabInterface* tab = controller->ActiveTab();
  return tab ? tab->GetContents() : nullptr;
}

bool IsDark(const views::View* view) {
  return view->GetColorProvider() &&
         color_utils::IsDark(view->GetColorProvider()->GetColor(
             ui::kColorWindowBackground));
}

}  // namespace

WEB_CONTENTS_USER_DATA_KEY_IMPL(ReaderMode);

// static
ReaderMode* ReaderMode::Get(content::WebContents* contents) {
  CreateForWebContents(contents);
  return FromWebContents(contents);
}

ReaderMode::ReaderMode(content::WebContents* contents)
    : content::WebContentsObserver(contents),
      content::WebContentsUserData<ReaderMode>(*contents) {
  // Attached to a page already there.
  if (!contents->IsLoading() ||
      contents->IsDocumentOnLoadCompletedInPrimaryMainFrame()) {
    Detect();
  }
}

ReaderMode::~ReaderMode() = default;

void ReaderMode::Open(SkColor accent) {
  content::WebContents* contents = web_contents();
  if (!IsReadableUrl(contents->GetLastCommittedURL())) {
    return;
  }
  const std::u16string script =
      ReaderScript() + u"\n;self.broReader.open(" +
      base::UTF8ToUTF16(Options(contents, accent)) + u");";
  contents->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      script,
      base::BindOnce(
          [](base::WeakPtr<ReaderMode> self, int page, base::Value result) {
            if (!self || page != self->page_) {
              return;
            }
            const bool opened =
                result.is_string() && result.GetString() == "opened";
            // No article after all: the book goes.
            self->SetState(opened || (self->readable_ && !result.is_string()),
                           opened);
          },
          weak_factory_.GetWeakPtr(), page_),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void ReaderMode::Close() {
  web_contents()->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      u"self.broReader ? self.broReader.close() : 'closed'",
      base::NullCallback(), ISOLATED_WORLD_ID_CHROME_INTERNAL);
  SetState(readable_, false);
}

void ReaderMode::Toggle(SkColor accent) {
  if (open_) {
    Close();
  } else {
    Open(accent);
  }
}

base::CallbackListSubscription ReaderMode::RegisterOnChanged(
    base::RepeatingClosure cb) {
  return on_changed_.Add(std::move(cb));
}

void ReaderMode::PrimaryPageChanged(content::Page& page) {
  // The reading mode went with the page before.
  ++page_;
  detect_when_shown_ = false;
  SetState(false, false);
}

void ReaderMode::DOMContentLoaded(content::RenderFrameHost* frame) {
  if (frame == web_contents()->GetPrimaryMainFrame()) {
    Detect();
  }
}

void ReaderMode::DocumentOnLoadCompletedInPrimaryMainFrame() {
  // Articles that scripts put in after the page was parsed.
  if (!readable_) {
    Detect();
  }
}

void ReaderMode::DidFinishNavigation(content::NavigationHandle* navigation) {
  if (!navigation->IsInPrimaryMainFrame() || !navigation->HasCommitted()) {
    return;
  }
  if (navigation->IsSameDocument()) {
    DetectLater();
  } else if (navigation->IsServedFromBackForwardCache()) {
    // Back to a page as it was left, its reading mode with it: no
    // DOMContentLoaded this time.
    Detect();
    web_contents()->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
        u"!!self.broReader && self.broReader.isOpen()",
        base::BindOnce(
            [](base::WeakPtr<ReaderMode> self, int page, base::Value open) {
              if (self && page == self->page_ && open.is_bool()) {
                self->SetState(self->readable_ || open.GetBool(),
                               open.GetBool());
              }
            },
            weak_factory_.GetWeakPtr(), page_),
        ISOLATED_WORLD_ID_CHROME_INTERNAL);
  }
}

void ReaderMode::OnVisibilityChanged(content::Visibility visibility) {
  if (visibility == content::Visibility::VISIBLE && detect_when_shown_) {
    Detect();
  }
}

void ReaderMode::OnDidAddMessageToConsole(
    content::RenderFrameHost* source_frame,
    blink::mojom::ConsoleMessageLevel log_level,
    const std::u16string& message,
    int32_t line_no,
    const std::u16string& source_id,
    const std::optional<std::u16string>& untrusted_stack_trace) {
  // reader.js's console.debug(). The page could write the same: what it
  // says is only ever a setting of the reading mode, checked.
  if (log_level != blink::mojom::ConsoleMessageLevel::kVerbose ||
      source_frame != web_contents()->GetPrimaryMainFrame() ||
      !message.starts_with(u"bro-reader:")) {
    return;
  }
  OnReaderMessage(
      base::UTF16ToUTF8(std::u16string_view(message).substr(
          std::size(kMessagePrefix) - 1)));
}

void ReaderMode::OnReaderMessage(const std::string& json) {
  std::optional<base::Value> value = base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  const base::DictValue* dict = value ? value->GetIfDict() : nullptr;
  const std::string* event = dict ? dict->FindString("event") : nullptr;
  if (!event) {
    return;
  }
  if (*event == "closed") {
    SetState(readable_, false);
    return;
  }
  const base::DictValue* prefs = dict->FindDict("prefs");
  if (*event != "prefs" || !prefs) {
    return;
  }
  base::DictValue saved;
  saved.Set("size", std::clamp(prefs->FindInt("size").value_or(2), 0, 6));
  const std::string* font = prefs->FindString("font");
  saved.Set("font", font && *font == "sans" ? "sans" : "serif");
  const std::string* theme = prefs->FindString("theme");
  saved.Set("theme", theme && (*theme == "light" || *theme == "sepia" ||
                               *theme == "dark")
                         ? *theme
                         : std::string("auto"));
  PrefsFor(web_contents())->SetDict(spaces::kReaderPref, std::move(saved));
}

void ReaderMode::Detect() {
  content::WebContents* contents = web_contents();
  if (!IsReadableUrl(contents->GetLastCommittedURL())) {
    detect_when_shown_ = false;
    SetState(false, false);
    return;
  }
  // Only pages being looked at: background tabs wait to be shown.
  if (contents->GetVisibility() != content::Visibility::VISIBLE) {
    detect_when_shown_ = true;
    return;
  }
  detect_when_shown_ = false;
  contents->GetPrimaryMainFrame()->ExecuteJavaScriptInIsolatedWorld(
      ReaderableScript(),
      base::BindOnce(
          [](base::WeakPtr<ReaderMode> self, int page, base::Value result) {
            if (!self || page != self->page_) {
              return;
            }
            self->SetState(result.is_bool() && result.GetBool(), self->open_);
          },
          weak_factory_.GetWeakPtr(), page_),
      ISOLATED_WORLD_ID_CHROME_INTERNAL);
}

void ReaderMode::DetectLater() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<ReaderMode> self, int page) {
            if (self && page == self->page_) {
              self->Detect();
            }
          },
          weak_factory_.GetWeakPtr(), page_),
      kSameDocumentDelay);
}

void ReaderMode::SetState(bool readable, bool open) {
  if (readable == readable_ && open == open_) {
    return;
  }
  readable_ = readable;
  open_ = open;
  on_changed_.Notify();
}

ReaderButton::ReaderButton(SpacesController* controller)
    : views::Button(base::BindRepeating(&ReaderButton::Toggle,
                                        base::Unretained(this))),
      controller_(controller) {
  controller_subscription_ = controller_->RegisterOnChanged(
      base::BindRepeating(&ReaderButton::Update, base::Unretained(this)));
  SetVisible(false);
  Update();
  StartReaderTest(controller);
}

ReaderButton::~ReaderButton() = default;

void ReaderButton::Update() {
  content::WebContents* contents = ActiveContents(controller_);
  if (contents != observed_.get()) {
    observed_ = contents ? contents->GetWeakPtr() : nullptr;
    reader_subscription_ =
        contents ? ReaderMode::Get(contents)->RegisterOnChanged(
                       base::BindRepeating(&ReaderButton::Update,
                                           base::Unretained(this)))
                 : base::CallbackListSubscription();
  }
  ReaderMode* reader = contents ? ReaderMode::Get(contents) : nullptr;
  const bool visible = reader && (reader->readable() || reader->is_open());
  open_ = reader && reader->is_open();
  const std::u16string label = shortcuts::WithShortcut(
      open_ ? Tr(u"Quitter le mode lecture") : Tr(u"Mode lecture"),
      IDC_BRO_READER);
  SetTooltipText(label);
  GetViewAccessibility().SetName(label);
  if (visible != GetVisible()) {
    SetVisible(visible);
  }
  SchedulePaint();
}

void ReaderButton::Toggle() {
  ToggleReaderMode(controller_);
}

gfx::Size ReaderButton::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  return gfx::Size(kSize, kSize);
}

void ReaderButton::OnPaintBackground(gfx::Canvas* canvas) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (open_) {
    // On: a tint of the Space's color, as the design's selected rows.
    flags.setColor(SkColorSetA(AccentOf(controller_), 0x24));
  } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
    flags.setColor(IsDark(this) ? tokens::kHoverDark : tokens::kHoverLight);
  } else {
    return;
  }
  canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 6, flags);
}

void ReaderButton::PaintButtonContents(gfx::Canvas* canvas) {
  const SkColor color =
      open_ ? AccentOf(controller_)
            : (IsDark(this) ? tokens::kTextTertiaryDark
                            : tokens::kTextTertiaryLight);
  const float inset = (kSize - kIconSize) / 2.f;
  PaintIcon(canvas, Icon::kBook,
            gfx::RectF(inset, inset, kIconSize, kIconSize), color);
}

void ReaderButton::OnThemeChanged() {
  views::Button::OnThemeChanged();
  SchedulePaint();
}

BEGIN_METADATA(ReaderButton)
END_METADATA

void ToggleReaderMode(SpacesController* controller) {
  if (content::WebContents* contents = ActiveContents(controller)) {
    ReaderMode::Get(contents)->Toggle(AccentOf(controller));
  }
}

bool CanReadActiveTab(SpacesController* controller) {
  content::WebContents* contents = ActiveContents(controller);
  return contents && IsReadableUrl(contents->GetLastCommittedURL());
}

bool IsReadingActiveTab(SpacesController* controller) {
  content::WebContents* contents = ActiveContents(controller);
  return contents && ReaderMode::Get(contents)->is_open();
}

void StartReaderTest(SpacesController* controller) {
  static bool started = false;
  const std::string script =
      base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
          "bro-reader-test");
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
            [](base::WeakPtr<SpacesController> controller,
               std::string action) {
              if (!controller) {
                return;
              }
              content::WebContents* contents =
                  ActiveContents(controller.get());
              ReaderMode* reader =
                  contents ? ReaderMode::Get(contents) : nullptr;
              if (reader && action == "open" && !reader->is_open()) {
                reader->Open(AccentOf(controller.get()));
              } else if (reader && action == "close") {
                reader->Close();
              }
              std::string prefs;
              if (contents) {
                base::JSONWriter::Write(
                    PrefsFor(contents)->GetDict(spaces::kReaderPref), &prefs);
              }
              LOG(ERROR) << "Bro reader-test: " << action << " readable="
                         << (reader && reader->readable())
                         << " open=" << (reader && reader->is_open())
                         << " prefs=" << prefs;
            },
            controller->GetWeakPtr(), parts[0]),
        base::Seconds(seconds));
  }
}

}  // namespace bro
