#include "bro/browser/ui/shelf.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "bro/browser/spaces/link_rules.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/downloads_button.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/webkit/webkit_page.h"
#include "cc/paint/paint_flags.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/media_session.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "services/media_session/public/cpp/media_image_manager.h"
#include "services/media_session/public/cpp/media_metadata.h"
#include "services/media_session/public/mojom/media_session.mojom.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRRect.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

// docs/design/proposition-etagere.html: a card of 52 px (a 34 px artwork),
// 10 px inside, 26 px buttons.
constexpr int kCardHeight = 52;
constexpr int kCardInset = 6;  // Lined up with the rows (kRowInset).
constexpr int kCardPadding = 10;
constexpr int kCardRadius = 10;
constexpr int kButtonSize = CardIconButton::kSize;
constexpr int kArtSize = 34;
// How long a newly playing tab waits before its mini player shows: a video
// leaving for Picture-in-Picture never shows one.
constexpr base::TimeDelta kMediaSettle = base::Milliseconds(800);

SkColor Fg(bool dark) {
  return dark ? tokens::kTextDark : tokens::kTextLight;
}
SkColor Fg2(bool dark) {
  return dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
}
SkColor Fg3(bool dark) {
  return dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
}

void DrawText(gfx::Canvas* canvas,
              const std::u16string& text,
              const gfx::FontList& font,
              SkColor color,
              const gfx::Rect& rect) {
  canvas->DrawStringRectWithFlags(
      text, font, color, rect,
      gfx::Canvas::TEXT_ALIGN_LEFT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
}

const gfx::FontList& NameFont() {
  static const base::NoDestructor<gfx::FontList> font(
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  return *font;
}
const gfx::FontList& SmallFont() {
  static const base::NoDestructor<gfx::FontList> font(
      gfx::FontList().DeriveWithSizeDelta(-2));
  return *font;
}

// .shelf: the row color, a hairline ring and a soft shadow.
void PaintCard(const views::View* view, gfx::Canvas* canvas) {
  const bool dark = IsDarkTheme(view);
  gfx::RectF rect(view->GetLocalBounds());
  rect.Inset(gfx::InsetsF::TLBR(1, kCardInset, 2, kCardInset));
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  if (!dark) {
    flags.setColor(SkColorSetARGB(0x0F, 0x14, 0x18, 0x28));
    gfx::RectF shadow = rect;
    shadow.Offset(0, 2);
    shadow.Outset(1);
    canvas->DrawRoundRect(shadow, kCardRadius + 1, flags);
  }
  flags.setColor(dark ? tokens::kHairDark : tokens::kHairLight);
  gfx::RectF ring = rect;
  ring.Outset(1);
  canvas->DrawRoundRect(ring, kCardRadius + 1, flags);
  flags.setColor(dark ? SkColorSetRGB(0x2C, 0x2E, 0x33)
                      : SkColorSetARGB(0xFA, 0xFF, 0xFF, 0xFF));
  canvas->DrawRoundRect(rect, kCardRadius, flags);
}

// `contents`' page if macOS's engine shows it (webkit/webkit_page.h).
webkit::WebKitPage* WebKitPageOf(content::WebContents* contents) {
  auto* page = webkit::WebKitPage::FromWebContents(contents);
  return page && page->shown() ? page : nullptr;
}

bool IsAudible(content::WebContents* contents) {
  const webkit::WebKitPage* page = WebKitPageOf(contents);
  return contents->IsCurrentlyAudible() || (page && page->IsPlaying());
}

}  // namespace

// Follows the mini player's media session: playing or paused, its title,
// artist and artwork, and whether it has a next track.
class Shelf::SessionObserver
    : public media_session::mojom::MediaSessionObserver {
 public:
  SessionObserver(content::WebContents* contents, Shelf* owner)
      : contents_(contents->GetWeakPtr()), owner_(owner) {
    if (content::MediaSession* session = content::MediaSession::Get(contents)) {
      session->AddObserver(receiver_.BindNewPipeAndPassRemote());
    }
  }

  // media_session::mojom::MediaSessionObserver:
  void MediaSessionInfoChanged(
      media_session::mojom::MediaSessionInfoPtr info) override {
    controllable_ =
        info && info->state !=
                    media_session::mojom::MediaSessionInfo::SessionState::
                        kInactive;
    playing_ = info && info->playback_state ==
                           media_session::mojom::MediaPlaybackState::kPlaying;
    owner_->OnMediaInfo(controllable_, playing_, has_next_);
  }
  void MediaSessionMetadataChanged(
      const std::optional<media_session::MediaMetadata>& metadata) override {
    owner_->OnMediaMetadata(metadata ? metadata->title : std::u16string(),
                            metadata ? metadata->artist : std::u16string());
  }
  void MediaSessionActionsChanged(
      const std::vector<media_session::mojom::MediaSessionAction>& actions)
      override {
    has_next_ = std::ranges::contains(
        actions, media_session::mojom::MediaSessionAction::kNextTrack);
    owner_->OnMediaInfo(controllable_, playing_, has_next_);
  }
  void MediaSessionImagesChanged(
      const base::flat_map<media_session::mojom::MediaSessionImageType,
                           std::vector<media_session::MediaImage>>& images)
      override {
    const auto it =
        images.find(media_session::mojom::MediaSessionImageType::kArtwork);
    media_session::MediaImageManager manager(kArtSize * 2, kArtSize * 4);
    const std::optional<media_session::MediaImage> image =
        it == images.end() ? std::nullopt : manager.SelectImage(it->second);
    content::MediaSession* session =
        contents_ ? content::MediaSession::Get(contents_.get()) : nullptr;
    if (!image || !session) {
      owner_->OnArtwork(gfx::ImageSkia());
      return;
    }
    session->GetMediaImageBitmap(
        *image, kArtSize * 2, kArtSize * 4,
        base::BindOnce(
            [](base::WeakPtr<Shelf> owner, const SkBitmap& bitmap) {
              if (!owner) {
                return;
              }
              // The page's images come in any color type and an ImageSkia
              // takes only N32.
              SkBitmap n32 = bitmap;
              if (!bitmap.isNull() &&
                  bitmap.colorType() != kN32_SkColorType) {
                n32.reset();
                if (!n32.tryAllocPixels(
                        bitmap.info()
                            .makeColorType(kN32_SkColorType)
                            .makeAlphaType(kPremul_SkAlphaType)) ||
                    !bitmap.readPixels(n32.pixmap())) {
                  n32.reset();
                }
              }
              owner->OnArtwork(n32.isNull()
                                   ? gfx::ImageSkia()
                                   : gfx::ImageSkia::CreateFrom1xBitmap(n32));
            },
            owner_->weak_factory_.GetWeakPtr()));
  }
  void MediaSessionPositionChanged(
      const std::optional<media_session::MediaPosition>& position) override {}

 private:
  base::WeakPtr<content::WebContents> contents_;
  const raw_ptr<Shelf> owner_;
  bool controllable_ = false;
  bool playing_ = false;
  bool has_next_ = false;
  mojo::Receiver<media_session::mojom::MediaSessionObserver> receiver_{this};
};

// The mini player: artwork, title, "site · ● Space", pause and next.
class Shelf::MediaCard : public views::Button {
  METADATA_HEADER(MediaCard, views::Button)

 public:
  struct Content {
    std::u16string title;
    std::u16string source;
    std::u16string space;
    SkColor space_color = SK_ColorTRANSPARENT;
    gfx::ImageSkia artwork;
    ui::ImageModel favicon;
    bool playing = false;
    bool has_next = false;
  };

  MediaCard(PressedCallback show,
            PressedCallback play_pause,
            PressedCallback next)
      : views::Button(std::move(show)) {
    SetNotifyEnterExitOnChild(true);
    SetInstallFocusRingOnFocus(false);
    SetTooltipText(Tr(u"Revenir à l'onglet"));
    play_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kPause, Tr(u"Mettre en pause"), std::move(play_pause)));
    next_ = AddChildView(std::make_unique<CardIconButton>(
        Icon::kNext, Tr(u"Suivant"), std::move(next)));
  }

  void SetContent(Content content) {
    content_ = std::move(content);
    play_->SetIcon(content_.playing ? Icon::kPause : Icon::kPlay,
                   content_.playing ? Tr(u"Mettre en pause") : Tr(u"Lire"));
    next_->SetVisible(content_.has_next);
    GetViewAccessibility().SetName(content_.title);
    InvalidateLayout();
    SchedulePaint();
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(0), kCardHeight);
  }

  void Layout(PassKey) override {
    int x = width() - kCardInset - 8 - kButtonSize;
    const int y = (height() - kButtonSize) / 2;
    if (next_->GetVisible()) {
      next_->SetBounds(x, y, kButtonSize, kButtonSize);
      x -= kButtonSize + 2;
    }
    play_->SetBounds(x, y, kButtonSize, kButtonSize);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    PaintCard(this, canvas);
    const bool dark = IsDarkTheme(this);
    const int left = kCardInset + kCardPadding;
    const gfx::RectF art(left, (height() - kArtSize) / 2.0f, kArtSize,
                         kArtSize);
    {
      gfx::ScopedCanvas scoped(canvas);
      canvas->ClipPath(SkPath::RRect(SkRRect::MakeRectXY(
                           gfx::RectFToSkRect(art), 7, 7)),
                       true);
      if (!content_.artwork.isNull()) {
        const gfx::ImageSkia& image = content_.artwork;
        // object-fit: cover.
        const float scale =
            std::max(art.width() / image.width(), art.height() / image.height());
        const float w = image.width() * scale;
        const float h = image.height() * scale;
        canvas->DrawImageInt(image, 0, 0, image.width(), image.height(),
                             art.x() - (w - art.width()) / 2,
                             art.y() - (h - art.height()) / 2, w, h, true);
      } else {
        cc::PaintFlags flags;
        flags.setAntiAlias(true);
        flags.setColor(SkColorSetA(content_.space_color == SK_ColorTRANSPARENT
                                       ? Fg2(dark)
                                       : content_.space_color,
                                   0x30));
        canvas->DrawRect(art, flags);
        if (!content_.favicon.IsEmpty() && GetColorProvider()) {
          canvas->DrawImageInt(
              content_.favicon.Rasterize(GetColorProvider()), 0, 0,
              content_.favicon.Size().width(), content_.favicon.Size().height(),
              art.x() + 8, art.y() + 8, 18, 18, true);
        } else {
          PaintIcon(canvas, Icon::kMusic,
                    gfx::RectF(art.x() + 9, art.y() + 9, 16, 16), Fg2(dark));
        }
      }
    }
    const int text_x = left + kArtSize + 10;
    const int text_right = play_->x() - 6;
    const int name_h = NameFont().GetHeight();
    const int small_h = SmallFont().GetHeight();
    const int top = (height() - name_h - 2 - small_h) / 2;
    DrawText(canvas, content_.title, NameFont(), Fg(dark),
             gfx::Rect(text_x, top, std::max(0, text_right - text_x), name_h));
    // "YouTube · ● Travail"
    const int small_y = top + name_h + 2;
    std::u16string source = content_.source;
    if (!content_.space.empty()) {
      source += u" · ";
    }
    int x = text_x;
    const int source_w = std::min(gfx::GetStringWidth(source, SmallFont()),
                                  std::max(0, text_right - x));
    DrawText(canvas, source, SmallFont(), Fg3(dark),
             gfx::Rect(x, small_y, source_w, small_h));
    x += source_w;
    if (!content_.space.empty() && x + 12 < text_right) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(content_.space_color);
      canvas->DrawCircle(gfx::PointF(x + 3, small_y + small_h / 2.0f), 3,
                         flags);
      x += 10;
      DrawText(canvas, content_.space, SmallFont(), Fg3(dark),
               gfx::Rect(x, small_y, std::max(0, text_right - x), small_h));
    }
  }

 private:
  Content content_;
  raw_ptr<CardIconButton> play_ = nullptr;
  raw_ptr<CardIconButton> next_ = nullptr;
};

BEGIN_METADATA(Shelf, MediaCard)
END_METADATA

// Shelf -----------------------------------------------------------------------

Shelf::Shelf(BrowserView* browser_view, SpacesController* controller)
    : browser_view_(browser_view), controller_(controller) {
  media_card_ = AddChildView(std::make_unique<MediaCard>(
      base::BindRepeating(&Shelf::ShowMediaTab, base::Unretained(this)),
      base::BindRepeating(&Shelf::PlayPause, base::Unretained(this)),
      base::BindRepeating(&Shelf::NextTrack, base::Unretained(this))));
  media_card_->SetVisible(false);
  browser_view_->browser()->GetTabStripModel()->AddObserver(this);
  UpdateMedia(/*settled=*/true);

  // Development aid: --bro-shelf-test=ACTION:S;... after S seconds: "pause"
  // and "next" press the mini player's buttons, "show" the mini player
  // itself.
  for (std::string_view step : base::SplitStringPiece(
           base::CommandLine::ForCurrentProcess()->GetSwitchValueASCII(
               "bro-shelf-test"),
           ";", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    const std::vector<std::string> parts = base::SplitString(
        step, ":", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
    int seconds = 0;
    if (parts.size() != 2 || !base::StringToInt(parts[1], &seconds)) {
      continue;
    }
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<Shelf> shelf, std::string action) {
              if (!shelf) {
                return;
              }
              LOG(ERROR) << "Bro shelf-test: " << action << " lecteur="
                         << shelf->media_card_->GetVisible();
              if (action == "pause") {
                shelf->PlayPause();
              } else if (action == "next") {
                shelf->NextTrack();
              } else if (action == "show") {
                shelf->ShowMediaTab();
              }
            },
            weak_factory_.GetWeakPtr(), parts[0]),
        base::Seconds(seconds));
  }
}

Shelf::~Shelf() {
  controller_->SetMediaTab(std::nullopt);
  session_observer_.reset();
  media_card_ = nullptr;
  RemoveAllChildViews();
}

void Shelf::SetCompact(bool compact) {
  if (compact == compact_) {
    return;
  }
  compact_ = compact;
  UpdateMedia(/*settled=*/true);
}

bool Shelf::HasContent() const {
  return media_card_->GetVisible();
}

gfx::Size Shelf::CalculatePreferredSize(
    const views::SizeBounds& available_size) const {
  int height = 0;
  for (const views::View* child : children()) {
    if (!child->GetVisible()) {
      continue;
    }
    height += child->GetPreferredSize(available_size).height();
    height += kGap;
  }
  return gfx::Size(available_size.width().value_or(0), height);
}

void Shelf::Layout(PassKey) {
  int y = 0;
  for (views::View* child : children()) {
    if (!child->GetVisible()) {
      continue;
    }
    const int h = child->GetPreferredSize(views::SizeBounds(width(), {}))
                      .height();
    child->SetBounds(0, y, width(), h);
    y += h;
    y += kGap;
  }
}

void Shelf::OnTabStripModelChanged(TabStripModel* model,
                                   const TabStripModelChange& change,
                                   const TabStripSelectionChange& selection) {
  UpdateMedia(/*settled=*/false);
}

void Shelf::OnTabChangedAt(tabs::TabInterface* tab, TabChangeType change_type) {
  UpdateMedia(/*settled=*/false);
}

void Shelf::ShowMediaTab() {
  if (tabs::TabInterface* tab = media_tab_ ? media_tab_->Get() : nullptr) {
    controller_->ActivateTab(tab);
  }
}

webkit::WebKitPage* Shelf::MediaPage() const {
  tabs::TabInterface* tab = media_tab_ ? media_tab_->Get() : nullptr;
  return tab ? WebKitPageOf(tab->GetContents()) : nullptr;
}

void Shelf::OnPageMedia() {
  const webkit::WebKitPage* page = MediaPage();
  const webkit::WebKitPage::Media media =
      page ? page->media() : webkit::WebKitPage::Media();
  OnMediaInfo(media.present, media.playing, media.has_next);
  OnMediaMetadata(media.title, media.artist);
  OnArtwork(page ? page->media_artwork() : gfx::ImageSkia());
}

void Shelf::PlayPause() {
  if (webkit::WebKitPage* page = MediaPage()) {
    page->PlayMedia(!media_playing_);
    return;
  }
  tabs::TabInterface* tab = media_tab_ ? media_tab_->Get() : nullptr;
  content::MediaSession* session =
      tab ? content::MediaSession::Get(tab->GetContents()) : nullptr;
  if (!session) {
    return;
  }
  if (media_playing_) {
    session->Suspend(content::MediaSession::SuspendType::kUI);
  } else {
    session->Resume(content::MediaSession::SuspendType::kUI);
  }
}

void Shelf::NextTrack() {
  if (webkit::WebKitPage* page = MediaPage()) {
    page->NextMedia();
    return;
  }
  tabs::TabInterface* tab = media_tab_ ? media_tab_->Get() : nullptr;
  if (content::MediaSession* session =
          tab ? content::MediaSession::Get(tab->GetContents()) : nullptr) {
    session->NextTrack();
  }
}

tabs::TabInterface* Shelf::FindMediaTab() const {
  auto usable = [this](tabs::TabInterface* tab) {
    content::WebContents* contents = tab->GetContents();
    const webkit::WebKitPage* page = WebKitPageOf(contents);
    return !controller_->IsShown(tab) &&
           !contents->HasPictureInPictureVideo() &&
           !contents->HasPictureInPictureDocument() &&
           !(page && page->floating());
  };
  // The one already in the player, while it plays or can play again.
  if (tabs::TabInterface* tab = media_tab_ ? media_tab_->Get() : nullptr) {
    if (usable(tab) && (IsAudible(tab->GetContents()) || media_controllable_)) {
      return tab;
    }
  }
  TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (usable(tab) && IsAudible(tab->GetContents())) {
      return tab;
    }
  }
  return nullptr;
}

void Shelf::UpdateMedia(bool settled) {
  tabs::TabInterface* tab = compact_ ? nullptr : FindMediaTab();
  tabs::TabInterface* current = media_tab_ ? media_tab_->Get() : nullptr;
  if (tab && tab != current && !settled) {
    // A tab just left while playing: give a video a moment to go into
    // Picture-in-Picture.
    if (!media_timer_.IsRunning()) {
      media_timer_.Start(FROM_HERE, kMediaSettle,
                         base::BindOnce(&Shelf::UpdateMedia,
                                        weak_factory_.GetWeakPtr(), true));
    }
    tab = nullptr;
  }
  if (tab != current) {
    session_observer_.reset();
    page_media_ = {};
    media_controllable_ = false;
    media_title_.clear();
    media_artist_.clear();
    media_artwork_ = gfx::ImageSkia();
    media_has_next_ = false;
    media_playing_ = tab != nullptr;
    media_tab_ = tab ? std::optional(tab->GetHandle()) : std::nullopt;
    controller_->SetMediaTab(media_tab_);
    if (webkit::WebKitPage* page = MediaPage()) {
      page_media_ = page->RegisterOnMedia(
          base::BindRepeating(&Shelf::OnPageMedia, base::Unretained(this)));
      OnPageMedia();
    } else if (tab) {
      session_observer_ =
          std::make_unique<SessionObserver>(tab->GetContents(), this);
    }
  }
  const bool was_visible = media_card_->GetVisible();
  media_card_->SetVisible(tab != nullptr);
  if (tab) {
    MediaCard::Content content;
    TabUIHelper* helper = TabUIHelper::From(tab);
    content.title = media_title_.empty() ? helper->GetTitle() : media_title_;
    content.source =
        media_artist_.empty()
            ? base::UTF8ToUTF16(spaces::SiteOf(tab->GetContents()->GetLastCommittedURL()))
            : media_artist_;
    for (const auto& [other, space] : controller_->AllTabs()) {
      if (other == tab && space) {
        content.space = base::UTF8ToUTF16(space->name);
        content.space_color = spaces::AccentColor(space->hue);
      }
    }
    content.artwork = media_artwork_;
    content.favicon = helper->GetFavicon();
    content.playing = media_playing_;
    content.has_next = media_has_next_;
    media_card_->SetContent(std::move(content));
  }
  if (was_visible != media_card_->GetVisible()) {
    Changed();
  }
}

// From the session observer's calls: the update, which may delete it, comes
// after.
void Shelf::OnMediaInfo(bool controllable, bool playing, bool has_next) {
  media_controllable_ = controllable;
  media_playing_ = playing;
  media_has_next_ = has_next;
  PostMediaUpdate();
}

void Shelf::OnMediaMetadata(std::u16string title, std::u16string artist) {
  media_title_ = std::move(title);
  media_artist_ = std::move(artist);
  PostMediaUpdate();
}

void Shelf::OnArtwork(const gfx::ImageSkia& image) {
  media_artwork_ = image;
  PostMediaUpdate();
}

void Shelf::PostMediaUpdate() {
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&Shelf::UpdateMedia, weak_factory_.GetWeakPtr(),
                                /*settled=*/true));
}

void Shelf::Changed() {
  PreferredSizeChanged();
  SchedulePaint();
}

BEGIN_METADATA(Shelf)
END_METADATA

}  // namespace bro
