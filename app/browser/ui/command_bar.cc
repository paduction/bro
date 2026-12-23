#include "bro/browser/ui/command_bar.h"

#include <algorithm>
#include <set>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/i18n/case_conversion.h"
#include "base/i18n/time_formatting.h"
#include "base/strings/escape.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "bro/browser/ai/instant_link.h"
#include "bro/browser/focus/focus_session.h"
#include "bro/browser/profiles/space_profiles.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/spaces/archive.h"
#include "bro/browser/spaces/favorites.h"
#include "bro/browser/spaces/pinned_entries.h"
#include "bro/browser/spaces/spaces_prefs.h"
#include "bro/browser/ui/apple_ai.h"
#include "bro/browser/ui/auto_pip.h"
#include "bro/browser/ui/boost_panel.h"
#include "bro/browser/ui/bro_design_tokens.h"
#include "bro/browser/ui/bro_settings.h"
#include "bro/browser/ui/bro_strings.h"
#include "bro/browser/ui/capture.h"
#include "bro/browser/ui/forget_site.h"
#include "bro/browser/ui/layouts.h"
#include "bro/browser/ui/motion.h"
#include "bro/browser/ui/page_summary.h"
#include "bro/browser/ui/reader_mode.h"
#include "bro/browser/ui/resource_sampler.h"
#include "bro/browser/ui/search_shortcut.h"
#include "bro/browser/ui/sidebar_rows.h"
#include "bro/browser/ui/sidebar_state.h"
#include "bro/browser/ui/sidebar_view.h"
#include "bro/browser/ui/site_boost.h"
#include "bro/browser/ui/site_icon.h"
#include "bro/browser/ui/spaces_controller.h"
#include "bro/browser/ui/video_pip.h"
#include "bro/browser/ui/update_checker.h"
#include "bro/browser/ui/watch_panel.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/autocomplete/autocomplete_classifier_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/performance_controls/tab_resource_usage_tab_helper.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/history/core/browser/history_service.h"
#include "components/history/core/browser/history_types.h"
#include "components/keyed_service/core/service_access_type.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_type.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/spare_render_process_host_manager.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/page_type.h"
#include "content/public/common/referrer.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/range/range.h"
#include "ui/gfx/render_text.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/view.h"
#include "url/gurl.h"

namespace bro {

namespace {

// Narrower and lower than the design's first version (640 px, 56 px search,
// 40 px rows): the titles are short, the addresses say the rest.
constexpr int kWidth = 580;
constexpr int kSearchHeight = 48;
constexpr int kHeaderHeight = 24;
constexpr int kRowHeight = 36;
constexpr int kFooterHeight = 32;
// The palette's height at most: the rows past it are not shown.
constexpr int kMaxHeight = 500;
constexpr int kPadding = 8;
constexpr size_t kMaxTabs = 6;
constexpr size_t kMaxSites = 4;
constexpr size_t kMaxActions = 3;
constexpr int kMaxHistory = 5;

// Opaque, as in the design: the page must not show through the results.
constexpr SkColor kPaletteLight = SkColorSetRGB(0xFB, 0xFB, 0xFC);
constexpr SkColor kPaletteDark = SkColorSetRGB(0x26, 0x27, 0x2B);

// Lowercase without French accents, for matching.
std::u16string Fold(std::u16string_view text) {
  std::u16string folded = base::i18n::ToLower(text);
  for (char16_t& c : folded) {
    switch (c) {
      case u'à': case u'â': case u'ä': c = u'a'; break;
      case u'é': case u'è': case u'ê': case u'ë': c = u'e'; break;
      case u'î': case u'ï': c = u'i'; break;
      case u'ô': case u'ö': c = u'o'; break;
      case u'ù': case u'û': case u'ü': c = u'u'; break;
      case u'ç': c = u'c'; break;
      default: break;
    }
  }
  return folded;
}

// Fuzzy match: the query's characters in order. Higher is better: substring
// matches, word starts and consecutive characters score more.
std::optional<int> FuzzyScore(const std::u16string& query,
                              std::u16string_view text) {
  if (query.empty()) {
    return 0;
  }
  const std::u16string haystack = Fold(text);
  int score = 0;
  if (const size_t pos = haystack.find(query); pos != std::u16string::npos) {
    score += 100 - std::min<int>(pos, 50);
    if (pos == 0 || haystack[pos - 1] == u' ') {
      score += 40;
    }
  }
  size_t h = 0;
  bool previous_matched = false;
  for (char16_t q : query) {
    bool found = false;
    for (; h < haystack.size(); ++h) {
      if (haystack[h] == q) {
        score += previous_matched ? 5 : 1;
        if (h == 0 || haystack[h - 1] == u' ' || haystack[h - 1] == u'.') {
          score += 8;
        }
        previous_matched = true;
        found = true;
        ++h;
        break;
      }
      previous_matched = false;
    }
    if (!found) {
      return std::nullopt;
    }
  }
  // Scattered letters ("gel" in "Épingler l'onglet") are noise: require
  // runs of characters or word starts.
  if (score < 5 * static_cast<int>(query.size())) {
    return std::nullopt;
  }
  return score;
}

// What the query matched in `text`, shown in bold (design: the whole query
// where it appears as is, otherwise the letters found in order).
std::vector<gfx::Range> MatchRanges(const std::u16string& query,
                                    const std::u16string& text) {
  const std::u16string haystack = Fold(text);
  if (query.empty() || haystack.size() != text.size()) {
    return {};
  }
  if (const size_t pos = haystack.find(query); pos != std::u16string::npos) {
    return {gfx::Range(pos, pos + query.size())};
  }
  std::vector<gfx::Range> ranges;
  size_t h = 0;
  for (char16_t q : query) {
    while (h < haystack.size() && haystack[h] != q) {
      ++h;
    }
    if (h == haystack.size()) {
      return {};
    }
    if (!ranges.empty() && ranges.back().end() == h) {
      ranges.back().set_end(h + 1);
    } else {
      ranges.emplace_back(h, h + 1);
    }
    ++h;
  }
  return ranges;
}

std::u16string Host(const GURL& url) {
  std::string host = url.GetHost();
  if (base::StartsWith(host, "www.")) {
    host = host.substr(4);
  }
  return base::UTF8ToUTF16(host);
}

// The site's name: its host, and its port when the address has one
// ("localhost:3000" and "localhost:2000" are two sites).
std::u16string Site(const GURL& url) {
  std::u16string site = Host(url);
  if (url.has_port()) {
    site += u":" + base::UTF8ToUTF16(url.GetPort());
  }
  return site;
}

// "claude.ai/design": the site's name, the path without its last
// "/", no query or fragment; another scheme's whole address.
std::u16string DisplayUrl(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS()) {
    return base::UTF8ToUTF16(url.spec());
  }
  std::u16string text = Site(url);
  std::string path = base::UnescapeURLComponent(
      url.path(), base::UnescapeRule::NORMAL | base::UnescapeRule::SPACES);
  while (!path.empty() && path.back() == '/') {
    path.pop_back();
  }
  return text + base::UTF8ToUTF16(path);
}

// Lowercase letters and digits only ("Disney+" → "disney").
std::u16string Alnum(std::u16string_view text) {
  std::u16string out;
  for (char16_t c : Fold(text)) {
    if (base::IsAsciiAlpha(c) || base::IsAsciiDigit(c)) {
      out.push_back(c);
    }
  }
  return out;
}

// A page title without the site's name ("Notifications | LinkedIn" →
// "Notifications"), and only its first part when long ("Reolink RLC-810WA –
// Caméra IP 4K… | Reolink" → "Reolink RLC-810WA"): the address says the
// rest.
std::u16string ShortTitle(const std::u16string& title, const GURL& url) {
  // The site's names: its host's labels but "www" and the registry
  // ("outlook", "live" for outlook.live.com).
  std::vector<std::u16string> names;
  const std::string registry = std::string(
      net::registry_controlled_domains::GetCanonicalHostRegistry(
          url.host(),
          net::registry_controlled_domains::EXCLUDE_UNKNOWN_REGISTRIES,
          net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES)
          .value_or(""));
  std::string host(url.host());
  if (!registry.empty() && host.size() > registry.size() + 1) {
    host.resize(host.size() - registry.size() - 1);
  }
  for (const std::string& label : base::SplitString(
           host, ".", base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY)) {
    if (label != "www" && label.size() >= 3) {
      names.push_back(Alnum(base::UTF8ToUTF16(label)));
    }
  }
  auto is_site_name = [&](const std::u16string& part) {
    const std::u16string folded = Alnum(part);
    return !folded.empty() &&
           std::ranges::any_of(names, [&](const std::u16string& name) {
             return name.find(folded) != std::u16string::npos ||
                    (folded.find(name) != std::u16string::npos &&
                     folded.size() <= name.size() + 3);
           });
  };
  static constexpr std::u16string_view kSeparators[] = {
      u" | ", u" - ", u" – ", u" — ", u" · ", u" • "};
  std::vector<std::u16string> parts;
  std::u16string_view rest = title;
  while (true) {
    size_t at = std::u16string_view::npos;
    size_t length = 0;
    for (std::u16string_view separator : kSeparators) {
      const size_t found = rest.find(separator);
      if (found < at) {
        at = found;
        length = separator.size();
      }
    }
    if (at == std::u16string_view::npos) {
      parts.emplace_back(rest);
      break;
    }
    parts.emplace_back(rest.substr(0, at));
    rest = rest.substr(at + length);
  }
  std::erase_if(parts, [](const std::u16string& part) {
    return base::TrimWhitespace(part, base::TRIM_ALL).empty();
  });
  while (parts.size() > 1 && is_site_name(parts.back())) {
    parts.pop_back();
  }
  while (parts.size() > 1 && is_site_name(parts.front())) {
    parts.erase(parts.begin());
  }
  if (parts.empty()) {
    return title;
  }
  std::u16string joined = parts.front();
  for (size_t i = 1; i < parts.size(); ++i) {
    joined += u" · " + parts[i];
  }
  return joined.size() > 48 ? parts.front() : joined;
}

// "archivé il y a 3 h".
std::u16string WhenArchived(base::Time time) {
  const base::TimeDelta ago = base::Time::Now() - time;
  if (ago < base::Hours(1)) {
    return Tr(u"archivé il y a $1 min",
              {base::NumberToString16(std::max<int64_t>(1, ago.InMinutes()))});
  }
  if (ago < base::Days(1)) {
    return Tr(u"archivé il y a $1 h", {base::NumberToString16(ago.InHours())});
  }
  return Tr(u"archivé il y a $1 j", {base::NumberToString16(ago.InDays())});
}

std::u16string WhenVisited(base::Time time) {
  const base::Time today = base::Time::Now().LocalMidnight();
  if (time >= today) {
    return Tr(u"aujourd'hui");
  }
  if (time >= today - base::Days(1)) {
    return Tr(u"hier");
  }
  return Tr(u"il y a $1 j",
            {base::NumberToString16((today - time.LocalMidnight()).InDays())});
}

std::u16string SectionTitle(CommandItem::Section section) {
  switch (section) {
    case CommandItem::Section::kGo:
      return u"";
    case CommandItem::Section::kSuggestions:
      return Tr(u"Suggestions");
    case CommandItem::Section::kTabs:
      return Tr(u"Onglets ouverts");
    case CommandItem::Section::kSites:
      return Tr(u"Favoris et épinglés");
    case CommandItem::Section::kArchived:
      return Tr(u"Archivés");
    case CommandItem::Section::kHistory:
      return Tr(u"Historique");
    case CommandItem::Section::kResourceTabs:
      return Tr(u"Onglets");
    case CommandItem::Section::kResourceOthers:
      return Tr(u"Extensions et navigateur");
    case CommandItem::Section::kLayoutSave:
      return u"";
    case CommandItem::Section::kLayouts:
      return Tr(u"Dispositions enregistrées");
  }
  return u"";
}

// The mockup's icon for an action (ACTIONS' `ic`), from its title.
Icon IconForAction(std::u16string_view title) {
  static constexpr std::pair<std::u16string_view, Icon> kIcons[] = {
      {u"Nouvel onglet", Icon::kPlus},
      {u"Nouveau Space", Icon::kPlus},
      {u"Nouveau dossier", Icon::kFolder},
      {u"Geler", Icon::kMoon},
      {u"Nettoyer", Icon::kClean},
      {u"Épingler", Icon::kPin},
      {u"Ouvrir dans une nouvelle fenêtre", Icon::kNewWindow},
      {u"Envoyer vers", Icon::kMonitor},
      {u"Plein écran", Icon::kFullscreen},
      {u"Séparer", Icon::kUnsplit},
      {u"Ouvrir en split", Icon::kSplit},
      {u"Archiver", Icon::kClock},
      {u"Ne jamais archiver", Icon::kClock},
      {u"Tableau de bord des ressources", Icon::kBars},
      {u"Réglages de Bro", Icon::kSettings},
      {u"Capturer", Icon::kCapture},
      {u"Mettre à jour Bro", Icon::kDownload},
      {u"Rechercher les mises à jour", Icon::kDownload},
      {u"Désactiver le PiP", Icon::kPip},
      {u"Réactiver le PiP", Icon::kPip},
      {u"Disposition", Icon::kMonitor},
      {u"Commencer le focus", Icon::kClock},
      {u"Focus de 50 minutes", Icon::kClock},
      {u"Focus sans minuteur", Icon::kClock},
      {u"Terminer le focus", Icon::kX},
      {u"Reprendre le focus", Icon::kPlay},
      {u"Mode lecture", Icon::kBook},
      {u"Quitter le mode lecture", Icon::kBook},
  };
  // Titles are in the browser's language.
  for (const auto& [prefix, icon] : kIcons) {
    if (title.starts_with(Tr(prefix))) {
      return icon;
    }
  }
  return Icon::kChevron;
}

// One result row: icon, title, domain, then a Space dot and name or a hint.
class CommandRow : public views::View {
  METADATA_HEADER(CommandRow, views::View)

 public:
  CommandRow(const CommandItem& item,
             const std::u16string& query,
             bool selected,
             SkColor accent,
             base::RepeatingClosure on_click)
      : bold_(MatchRanges(query, item.title)),
        icon_(item.icon),
        line_icon_(item.line_icon),
        line_icon_color_(item.line_icon_color),
        lead_dot_(item.lead_dot),
        letter_(item.letter),
        title_(item.title),
        detail_(item.detail),
        trailing_(item.trailing),
        dot_(item.dot),
        selected_(selected),
        accent_(accent),
        on_click_(std::move(on_click)) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(kWidth), kRowHeight);
  }

  bool OnMousePressed(const ui::MouseEvent& event) override {
    return event.IsOnlyLeftMouseButton();
  }

  void OnMouseReleased(const ui::MouseEvent& event) override {
    if (HitTestPoint(event.location())) {
      on_click_.Run();
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (selected_) {
      flags.setColor(SkColorSetA(accent_, dark ? 0x40 : 0x26));
      gfx::RectF rect(GetLocalBounds());
      rect.Inset(gfx::InsetsF::VH(1, kPadding));
      canvas->DrawRoundRect(rect, tokens::kRadiusRow, flags);
    }
    // Design: a 20 px icon box 10 px in, the text 12 px after it.
    const gfx::Rect icon(kPadding + 12, (height() - 16) / 2, 16, 16);
    if (!icon_.IsEmpty()) {
      canvas->DrawImageInt(icon_.Rasterize(GetColorProvider()), icon.x(),
                           icon.y());
    } else if (lead_dot_) {
      flags.setColor(*lead_dot_);
      canvas->DrawCircle(gfx::RectF(icon).CenterPoint(), 4, flags);
    } else if (line_icon_) {
      PaintIcon(canvas, *line_icon_, gfx::RectF(icon),
                line_icon_color_.value_or(dark ? tokens::kTextSecondaryDark
                                               : tokens::kTextSecondaryLight));
    } else if (!letter_.empty()) {
      flags.setColor(SkColorSetA(accent_, 0x99));
      canvas->DrawRoundRect(gfx::RectF(icon), tokens::kRadiusFavicon, flags);
      canvas->DrawStringRectWithFlags(
          letter_,
          gfx::FontList().DeriveWithSizeDelta(-3).DeriveWithWeight(
              gfx::Font::Weight::SEMIBOLD),
          SK_ColorWHITE, icon,
          gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }

    const gfx::FontList font;
    const gfx::FontList small = font.DeriveWithSizeDelta(-1);   // 12 px.
    const gfx::FontList tiny = font.DeriveWithSizeDelta(-2);    // 11 px.
    const SkColor text = dark ? tokens::kTextDark : tokens::kTextLight;
    const SkColor secondary =
        dark ? tokens::kTextSecondaryDark : tokens::kTextSecondaryLight;
    const SkColor tertiary =
        dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
    int right = width() - kPadding - 10;
    if (!trailing_.empty()) {
      // Design: a Space (7 px dot, secondary text), a shortcut (in a pill),
      // or a date (tertiary text).
      const bool shortcut =
          trailing_.find_first_of(u"⌘⌥⌃⇧") != std::u16string::npos ||
          // A function key alone ("F5").
          (trailing_.size() > 1 && trailing_.size() < 4 &&
           trailing_[0] == u'F' && base::IsAsciiDigit(trailing_[1]));
      const gfx::FontList& trailing_font = shortcut ? tiny : small;
      const int w = gfx::Canvas::GetStringWidth(trailing_, trailing_font);
      if (shortcut) {
        flags.setColor(dark ? tokens::kFieldDark : tokens::kFieldLight);
        const gfx::RectF pill(right - w - 12, height() / 2.0f - 9, w + 12, 18);
        canvas->DrawRoundRect(pill, 4, flags);
        right -= 6;
      }
      canvas->DrawStringRectWithFlags(
          trailing_, trailing_font, dot_ || shortcut ? secondary : tertiary,
          gfx::Rect(right - w, 0, w, height()),
          gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
      right -= w + (shortcut ? 6 : 0) + 6;
      if (dot_) {
        flags.setColor(*dot_);
        canvas->DrawCircle(gfx::PointF(right - 3.5f, height() / 2.0f), 3.5f,
                           flags);
        right -= 7;
      }
      right -= 12;
    }
    const int x = kPadding + 10 + 20 + 12;
    std::unique_ptr<gfx::RenderText> title = gfx::RenderText::CreateRenderText();
    title->SetFontList(font);
    title->SetText(title_);
    title->SetColor(text);
    title->set_subpixel_rendering_suppressed(true);
    title->SetVerticalAlignment(gfx::ALIGN_MIDDLE);
    for (const gfx::Range& range : bold_) {
      title->ApplyWeight(gfx::Font::Weight::SEMIBOLD, range);
    }
    // Measured whole, then elided to its room: with an address after it, at
    // most 60 % of the row, so that the address shows.
    const int room = right - x;
    const int title_width = std::min(
        title->GetStringSize().width(),
        detail_.empty() ? room : std::max(room * 3 / 5,
                                          room - gfx::GetStringWidth(
                                                     detail_, small) - 8));
    title->SetElideBehavior(gfx::ELIDE_TAIL);
    title->SetDisplayRect(gfx::Rect(x, 0, std::max(0, title_width), height()));
    title->Draw(canvas);
    if (!detail_.empty()) {
      const int dx = x + title_width + 8;
      canvas->DrawStringRectWithFlags(
          detail_, small, tertiary,
          gfx::Rect(dx, 0, std::max(0, right - dx), height()),
          gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }
  }

 private:
  std::vector<gfx::Range> bold_;
  ui::ImageModel icon_;
  std::optional<Icon> line_icon_;
  std::optional<SkColor> line_icon_color_;
  std::optional<SkColor> lead_dot_;
  std::u16string letter_;
  std::u16string title_;
  std::u16string detail_;
  std::u16string trailing_;
  std::optional<SkColor> dot_;
  bool selected_;
  SkColor accent_;
  base::RepeatingClosure on_click_;
};

BEGIN_METADATA(CommandRow)
END_METADATA

// A section title or the footer: one line of tertiary text, left and right.
class TextLine : public views::View {
  METADATA_HEADER(TextLine, views::View)

 public:
  // `bold`: a section title (design: 11 px, semibold).
  TextLine(std::u16string left,
           std::u16string right,
           int height,
           bool bold = false)
      : left_(std::move(left)),
        right_(std::move(right)),
        height_(height),
        bold_(bold) {}

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(available_size.width().value_or(kWidth), height_);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const SkColor color = IsDarkTheme(this) ? tokens::kTextTertiaryDark
                                            : tokens::kTextTertiaryLight;
    const gfx::FontList font =
        bold_ ? gfx::FontList().DeriveWithSizeDelta(-2).DeriveWithWeight(
                    gfx::Font::Weight::SEMIBOLD)
              : gfx::FontList().DeriveWithSizeDelta(-2);
    const gfx::Rect area(kPadding + 10, 0, width() - 2 * (kPadding + 10),
                         height());
    canvas->DrawStringRectWithFlags(left_, font, color, area,
                                    gfx::Canvas::NO_SUBPIXEL_RENDERING);
    canvas->DrawStringRectWithFlags(
        right_, font, color, area,
        gfx::Canvas::TEXT_ALIGN_RIGHT | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  std::u16string left_;
  std::u16string right_;
  int height_;
  bool bold_;
};

BEGIN_METADATA(TextLine)
END_METADATA

}  // namespace

CommandItem::CommandItem() = default;
CommandItem::CommandItem(CommandItem&&) = default;
CommandItem& CommandItem::operator=(CommandItem&&) = default;
CommandItem::~CommandItem() = default;

// The search field: ⇥ is its own (CommandBar::HandleKeyEvent: a site's
// name completed, history's Spaces), never a move to another view, the
// palette having none.
class SearchField : public views::Textfield {
  METADATA_HEADER(SearchField, views::Textfield)

 public:
  bool SkipDefaultKeyEventProcessing(const ui::KeyEvent& event) override {
    if (event.key_code() == ui::VKEY_TAB && !event.IsControlDown() &&
        !event.IsCommandDown()) {
      return true;
    }
    return views::Textfield::SkipDefaultKeyEventProcessing(event);
  }
};

BEGIN_METADATA(SearchField)
END_METADATA

// Search field, results and footer, on the palette's rounded background.
class CommandBar::ContentsView : public views::View {
  METADATA_HEADER(ContentsView, views::View)

 public:
  static gfx::FontList FieldFont() {
    return gfx::FontList().DeriveWithSizeDelta(3);  // 16 px.
  }

  explicit ContentsView(CommandBar* bar) {
    search_ = AddChildView(std::make_unique<SearchField>());
    search_->set_controller(bar);
    search_->SetBorder(nullptr);
    search_->SetBackgroundEnabled(false);
    search_->SetFontList(FieldFont());
    search_->SetPlaceholderText(Tr(u"Onglets, historique, favoris, actions…"));
    search_->GetViewAccessibility().SetName(Tr(u"Barre de commande"));
    results_ = AddChildView(std::make_unique<views::View>());
  }

  views::Textfield* search() { return search_; }
  views::View* results() { return results_; }

  // The site ↵ goes to ("disney" → disney.com): its favicon instead of the
  // magnifier. Empty: the magnifier.
  void SetLeadIcon(ui::ImageModel icon) {
    lead_icon_ = std::move(icon);
    SchedulePaint();
  }

  // The site's name completed in the field, as its row shows it: the text
  // typed in semibold, the rest after it in regular. nullopt: none.
  void SetCompletion(std::optional<std::u16string> rest) {
    if (rest == completion_) {
      return;
    }
    completion_ = std::move(rest);
    search_->SetFontList(completion_ ? FieldFont().DeriveWithWeight(
                                           gfx::Font::Weight::SEMIBOLD)
                                     : FieldFont());
    SchedulePaint();
  }

  void SetFooter(std::u16string left, std::u16string right) {
    if (footer_) {
      RemoveChildViewT(footer_.ExtractAsDangling());
    }
    footer_ = AddChildView(std::make_unique<TextLine>(
        std::move(left), std::move(right), kFooterHeight));
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    int height = kSearchHeight + 1 + kPadding + kFooterHeight;
    for (const views::View* child : results_->children()) {
      height += child->GetPreferredSize().height();
    }
    return gfx::Size(kWidth, height);
  }

  void Layout(PassKey) override {
    search_->SetBounds(kPadding + 36, 0, width() - 2 * kPadding - 36 - 44,
                       kSearchHeight);
    int y = kSearchHeight + 1 + kPadding / 2;
    for (views::View* child : results_->children()) {
      const int h = child->GetPreferredSize().height();
      child->SetBounds(0, y - kSearchHeight - 1, width(), h);
      y += h;
    }
    results_->SetBounds(0, kSearchHeight + 1, width(),
                        y - kSearchHeight - 1);
    if (footer_) {
      footer_->SetBounds(0, height() - kFooterHeight, width(), kFooterHeight);
    }
  }

  void OnPaint(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(dark ? kPaletteDark : kPaletteLight);
    canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), tokens::kRadiusPopover,
                          flags);
    const SkColor hair = dark ? tokens::kHairDark : tokens::kHairLight;
    canvas->FillRect(gfx::Rect(0, kSearchHeight, width(), 1), hair);
    canvas->FillRect(gfx::Rect(0, height() - kFooterHeight, width(), 1), hair);

    // Magnifier: a ring and a handle; or the favicon of the site ↵ opens.
    const SkColor tertiary =
        dark ? tokens::kTextTertiaryDark : tokens::kTextTertiaryLight;
    if (!lead_icon_.IsEmpty()) {
      canvas->DrawImageInt(lead_icon_.Rasterize(GetColorProvider()),
                           kPadding + 12, kSearchHeight / 2 - 8);
    } else {
      flags.setColor(tertiary);
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(1.5f);
      const gfx::PointF c(kPadding + 18, kSearchHeight / 2.0f - 1);
      canvas->DrawCircle(c, 6, flags);
      canvas->DrawLine(gfx::PointF(c.x() + 4.5f, c.y() + 4.5f),
                       gfx::PointF(c.x() + 8.5f, c.y() + 8.5f), flags);
    }

    // The rest of the site's name, right after the text typed.
    if (completion_ && !completion_->empty()) {
      const gfx::FontList bold =
          FieldFont().DeriveWithWeight(gfx::Font::Weight::SEMIBOLD);
      const int x = search_->x() +
                    gfx::Canvas::GetStringWidth(search_->GetText(), bold);
      canvas->DrawStringRectWithFlags(
          *completion_, FieldFont(), dark ? tokens::kTextDark : tokens::kTextLight,
          gfx::Rect(x, search_->y(), std::max(0, search_->bounds().right() - x),
                    search_->height()),
          gfx::Canvas::NO_SUBPIXEL_RENDERING);
    }

    // "esc" key cap.
    const gfx::FontList font = gfx::FontList().DeriveWithSizeDelta(-3);
    const gfx::RectF cap(width() - kPadding - 36, kSearchHeight / 2.0f - 9, 30,
                         18);
    flags.setStyle(cc::PaintFlags::kFill_Style);
    flags.setColor(dark ? tokens::kHoverStrongDark : tokens::kHoverStrongLight);
    canvas->DrawRoundRect(cap, 4, flags);
    canvas->DrawStringRectWithFlags(
        u"esc", font, tertiary, gfx::ToEnclosingRect(cap),
        gfx::Canvas::TEXT_ALIGN_CENTER | gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  raw_ptr<views::Textfield> search_ = nullptr;
  raw_ptr<views::View> results_ = nullptr;
  raw_ptr<views::View> footer_ = nullptr;
  ui::ImageModel lead_icon_;
  std::optional<std::u16string> completion_;
};

BEGIN_METADATA(CommandBar, ContentsView)
END_METADATA

namespace {

// A pill: optional dot, then the name.
class HistoryChip : public views::Button {
  METADATA_HEADER(HistoryChip, views::Button)

 public:
  HistoryChip(PressedCallback callback,
       std::u16string text,
       std::optional<SkColor> dot,
       SkColor accent,
       bool selected)
      : views::Button(std::move(callback)),
        text_(std::move(text)),
        dot_(dot),
        accent_(accent),
        selected_(selected) {
    GetViewAccessibility().SetName(text_);
    SetTooltipText(text_);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        12 + (dot_ ? 14 : 0) + gfx::GetStringWidth(text_, Font()) + 12, 26);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const bool dark = IsDarkTheme(this);
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    const gfx::RectF pill(GetLocalBounds());
    if (selected_) {
      flags.setColor(SkColorSetA(accent_, 0x29));
      canvas->DrawRoundRect(pill, 13, flags);
    } else if (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED) {
      flags.setColor(dark ? tokens::kHoverStrongDark
                          : tokens::kHoverStrongLight);
      canvas->DrawRoundRect(pill, 13, flags);
    }
    int x = 12;
    if (dot_) {
      flags.setColor(*dot_);
      canvas->DrawCircle(gfx::PointF(x + 4, height() / 2.0f), 4, flags);
      x += 14;
    }
    const SkColor text = selected_ ? accent_
                         : dark    ? tokens::kTextSecondaryDark
                                   : tokens::kTextSecondaryLight;
    canvas->DrawStringRectWithFlags(text_, Font(), text,
                                    gfx::Rect(x, 0, width() - x, height()),
                                    gfx::Canvas::NO_SUBPIXEL_RENDERING);
  }

 private:
  gfx::FontList Font() const {
    return gfx::FontList().DeriveWithSizeDelta(-1).DeriveWithWeight(
        selected_ ? gfx::Font::Weight::SEMIBOLD : gfx::Font::Weight::NORMAL);
  }

  const std::u16string text_;
  const std::optional<SkColor> dot_;
  const SkColor accent_;
  const bool selected_;
};

BEGIN_METADATA(HistoryChip)
END_METADATA

}  // namespace

// History: "Tous" and one chip per Space (its dot and name) under the search
// field; the chosen one tinted with its accent.
class CommandBar::SpaceChips : public views::View {
  METADATA_HEADER(SpaceChips, views::View)

 public:
  static constexpr int kHeight = 40;

  SpaceChips(CommandBar* bar, const SpacesController& controller) {
    auto add = [&](std::u16string text, std::optional<std::string> space_id,
                   SkColor accent, std::optional<SkColor> dot) {
      AddChildView(std::make_unique<HistoryChip>(
          base::BindRepeating(&CommandBar::SetHistorySpace,
                              base::Unretained(bar), space_id),
          std::move(text), dot, accent, bar->history_space_ == space_id));
    };
    add(Tr(u"Tous"), std::nullopt,
        spaces::AccentColor(controller.active_space().hue), std::nullopt);
    for (const spaces::Space& space : controller.spaces()) {
      const SkColor accent = spaces::AccentColor(space.hue);
      add(base::UTF8ToUTF16(space.name), space.id, accent, accent);
    }
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(kWidth, kHeight);
  }

  void Layout(PassKey) override {
    int x = kPadding + 8;
    for (views::View* chip : children()) {
      const int w = chip->GetPreferredSize().width();
      chip->SetBounds(x, (kHeight - 26) / 2, w, 26);
      x += w + 6;
    }
  }

};

BEGIN_METADATA(CommandBar, SpaceChips)
END_METADATA

CommandBar::CommandBar(BrowserView* browser_view, SpacesController* controller)
    : browser_view_(browser_view), controller_(controller) {}

CommandBar::~CommandBar() {
  Close();
}

void CommandBar::Show(bool current_page) {
  ShowOver(current_page, std::nullopt);
}

void CommandBar::ShowAt(views::View* field) {
  centered_ = IsAddressOverlay(field);
  ShowOver(/*current_page=*/true, field->GetBoundsInScreen());
}

void CommandBar::ShowOver(bool current_page, std::optional<gfx::Rect> field) {
  if (widget_) {
    widget_->Activate();
    return;
  }
  replace_current_ = current_page;
  field_ = field;
  page_url_.clear();
  typed_before_.clear();
  complete_ = false;
  // Favicons stored since are looked up again.
  icons_.clear();
  // A new tab is likely: start its renderer now (Bro keeps no spare renderer
  // around, see bro_startup_defaults.cc).
  content::SpareRenderProcessHostManager::Get().WarmupSpare(
      controller_->profile());

  views::Widget::InitParams params(
      views::Widget::InitParams::CLIENT_OWNS_WIDGET,
      views::Widget::InitParams::TYPE_POPUP);
  params.parent = browser_view_->GetWidget()->GetNativeView();
  params.opacity = views::Widget::InitParams::WindowOpacity::kTranslucent;
  params.shadow_type = views::Widget::InitParams::ShadowType::kDrop;
  params.rounded_corners = gfx::RoundedCornersF(tokens::kRadiusPopover);
  params.activatable = views::Widget::InitParams::Activatable::kYes;
  params.bounds = BoundsFor(kSearchHeight + kFooterHeight);
  params.name = "BroCommandBar";
  widget_ = std::make_unique<views::Widget>();
  widget_->Init(std::move(params));
  contents_ = widget_->SetContentsView(std::make_unique<ContentsView>(this));
  widget_observation_.Observe(widget_.get());

  if (current_page) {
    if (content::WebContents* contents =
            browser_view_->browser()->GetTabStripModel()->GetActiveWebContents()) {
      page_url_ = base::UTF8ToUTF16(contents->GetVisibleURL().spec());
      contents_->search()->SetText(page_url_);
      typed_before_ = page_url_;
      contents_->search()->SelectAll(false);
    }
  }
  UpdateResults();
  widget_->Show();
  contents_->search()->RequestFocus();
  // Quick: it opens with the keyboard, many times a day.
  motion::Grow(contents_, gfx::PointF(contents_->width() / 2.0f, 0),
               base::Milliseconds(130));
}

void CommandBar::ShowHistory() {
  history_mode_ = true;
  layouts_mode_ = false;
  forget_url_ = GURL();
  sampler_.reset();
  if (widget_ && contents_) {
    contents_->search()->SetText(u"");
    contents_->search()->SetPlaceholderText(
        Tr(u"Rechercher dans l'historique…"));
    UpdateResults();
    widget_->Activate();
    return;
  }
  Show(/*current_page=*/false);
  contents_->search()->SetPlaceholderText(Tr(u"Rechercher dans l'historique…"));
}

void CommandBar::ShowLayouts() {
  history_mode_ = false;
  layouts_mode_ = true;
  forget_url_ = GURL();
  sampler_.reset();
  const std::u16string placeholder =
      Tr(u"Nommer la disposition actuelle, ou en choisir une…");
  if (widget_ && contents_) {
    contents_->search()->SetText(u"");
    contents_->search()->SetPlaceholderText(placeholder);
    UpdateResults();
    widget_->Activate();
    return;
  }
  Show(/*current_page=*/false);
  contents_->search()->SetPlaceholderText(placeholder);
}

void CommandBar::ShowForgetSite(const GURL& url) {
  const std::u16string domain = base::UTF8ToUTF16(ForgetSiteDomain(url));
  if (domain.empty()) {
    return;
  }
  history_mode_ = false;
  layouts_mode_ = false;
  sampler_.reset();
  if (!widget_ || !contents_) {
    Show(/*current_page=*/false);
  }
  forget_url_ = url;
  contents_->search()->SetText(u"");
  contents_->search()->SetPlaceholderText(Tr(u"Oublier $1 ?", {domain}));
  UpdateResults();
  widget_->Activate();
}

void CommandBar::UpdateForgetResults() {
  // Nothing else than the question: no history coming in late.
  history_tracker_.TryCancelAll();
  items_.clear();
  history_items_.clear();
  const std::u16string domain =
      base::UTF8ToUTF16(ForgetSiteDomain(forget_url_));
  CommandItem forget;
  forget.section = CommandItem::Section::kGo;
  forget.line_icon = Icon::kForget;
  forget.title = Tr(u"Oublier $1", {domain});
  forget.detail = Tr(u"Ses onglets se ferment ; cookies, données, cache et "
                     u"historique effacés, dans tous les Spaces");
  forget.trailing = u"↵";
  forget.run = base::BindOnce(
      [](base::WeakPtr<SpacesController> controller, GURL url) {
        if (controller) {
          controller->ForgetSite(url);
        }
      },
      controller_->GetWeakPtr(), forget_url_);
  items_.push_back(std::move(forget));
  CommandItem cancel;
  cancel.section = CommandItem::Section::kGo;
  cancel.line_icon = Icon::kX;
  cancel.title = Tr(u"Annuler");
  cancel.trailing = u"esc";
  cancel.run = base::DoNothing();
  items_.push_back(std::move(cancel));
  selected_ = 0;
  first_line_ = 0;
  Rebuild();
}

void CommandBar::UpdateLayoutResults(const std::u16string& query) {
  items_.clear();
  history_items_.clear();
  Profile* profile = controller_->profile();
  const std::vector<spaces::Layout> layouts =
      spaces::LoadLayouts(profile->GetPrefs());
  const spaces::Layout current = CaptureLayout(profile);
  const std::string name = query.empty()
                               ? DefaultLayoutName(profile, current)
                               : base::UTF16ToUTF8(query);
  const bool exists = std::ranges::contains(layouts, name, &spaces::Layout::name);
  CommandItem save;
  save.section = CommandItem::Section::kLayoutSave;
  save.line_icon = Icon::kPlus;
  save.title = exists ? Tr(u"Remplacer « $1 »", {base::UTF8ToUTF16(name)})
               : query.empty()
                   ? Tr(u"Enregistrer la disposition actuelle")
                   : Tr(u"Enregistrer « $1 »", {query});
  save.detail = query.empty() && !exists
                    ? base::UTF8ToUTF16(name) + u" · " + DescribeLayout(current)
                    : DescribeLayout(current);
  save.run = base::BindOnce(
      [](base::WeakPtr<CommandBar> bar, std::u16string name) {
        if (bar) {
          bar->SaveLayoutNamed(name);
        }
      },
      weak_factory_.GetWeakPtr(), base::UTF8ToUTF16(name));
  if (!current.windows.empty()) {
    items_.push_back(std::move(save));
  }
  const std::u16string folded = Fold(query);
  for (size_t i = 0; i < layouts.size(); ++i) {
    const std::u16string title = base::UTF8ToUTF16(layouts[i].name);
    if (!FuzzyScore(folded, title)) {
      continue;
    }
    CommandItem item;
    item.section = CommandItem::Section::kLayouts;
    item.line_icon = Icon::kMonitor;
    item.title = title;
    item.detail = DescribeLayout(layouts[i]);
    item.trailing =
        i < 9 ? shortcuts::ShortcutLabel(IDC_BRO_LAYOUT_1 +
                                         static_cast<int>(i))
              : u"";
    item.layout_id = layouts[i].id;
    item.run = base::BindOnce(
        [](base::WeakPtr<SpacesController> controller, spaces::Layout layout) {
          if (controller) {
            RestoreLayout(controller.get(), layout);
          }
        },
        controller_->GetWeakPtr(), layouts[i]);
    items_.push_back(std::move(item));
  }
  // Typing a saved layout's name selects it rather than "Remplacer".
  selected_ = !query.empty() && items_.size() > 1 ? 1 : 0;
  Rebuild();
}

void CommandBar::SaveLayoutNamed(const std::u16string& name) {
  SaveLayout(controller_->profile(), base::UTF16ToUTF8(name));
}

void CommandBar::DeleteSelectedLayout() {
  if (selected_ < 0 || static_cast<size_t>(selected_) >= items_.size() ||
      items_[selected_].layout_id.empty()) {
    return;
  }
  spaces::RemoveLayout(controller_->profile()->GetPrefs(),
                       items_[selected_].layout_id);
  const int keep = selected_;
  UpdateResults();
  Select(std::min<int>(keep, static_cast<int>(items_.size()) - 1));
}

void CommandBar::SetHistorySpace(std::optional<std::string> space_id) {
  history_space_ = std::move(space_id);
  UpdateResults();
  if (contents_) {
    contents_->search()->RequestFocus();
  }
}

void CommandBar::CycleHistorySpace(bool back) {
  // "Tous", then the Spaces in their order.
  std::vector<std::optional<std::string>> choices = {std::nullopt};
  for (const spaces::Space& space : controller_->spaces()) {
    choices.push_back(space.id);
  }
  auto it = std::ranges::find(choices, history_space_);
  size_t index = it == choices.end() ? 0 : it - choices.begin();
  index = (index + (back ? choices.size() - 1 : 1)) % choices.size();
  SetHistorySpace(choices[index]);
}

void CommandBar::ShowResources() {
  history_mode_ = false;
  layouts_mode_ = false;
  forget_url_ = GURL();
  // Measured while it shows: the task manager refreshes every 2 s.
  sampler_ = std::make_unique<ResourceSampler>(base::BindRepeating(
      &CommandBar::UpdateResults, base::Unretained(this)));
  resources_query_.clear();
  if (widget_ && contents_) {
    contents_->search()->SetText(u"");
    contents_->search()->SetPlaceholderText(Tr(u"Filtrer les onglets…"));
    UpdateResults();
    widget_->Activate();
    return;
  }
  Show(/*current_page=*/false);
  contents_->search()->SetPlaceholderText(Tr(u"Filtrer les onglets…"));
}

void CommandBar::SetQuery(const std::u16string& query) {
  if (contents_) {
    contents_->search()->SetText(query);
    typed_before_ = query;
    complete_ = true;
    UpdateResults();
  }
}

void CommandBar::Close() {
  if (!widget_) {
    return;
  }
  history_tracker_.TryCancelAll();
  sampler_.reset();
  history_mode_ = false;
  history_space_.reset();
  layouts_mode_ = false;
  forget_url_ = GURL();
  widget_observation_.Reset();
  contents_ = nullptr;
  motion::FadeOut(std::move(widget_));
}

void CommandBar::ContentsChanged(views::Textfield* sender,
                                 const std::u16string& new_contents) {
  complete_ = new_contents.size() > typed_before_.size() &&
              base::StartsWith(new_contents, typed_before_);
  typed_before_ = new_contents;
  UpdateResults();
}

bool CommandBar::HandleKeyEvent(views::Textfield* sender,
                                const ui::KeyEvent& key_event) {
  if (key_event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  // The site completed in the field: → (⇥, fin) takes its name, ⌫ (⌦)
  // removes the rest only, ← (début) leaves it, its row listed again.
  if (const std::optional<std::u16string> rest = Completion(/*selected=*/true);
      rest && !rest->empty() && !key_event.IsCommandDown() &&
      !key_event.IsAltDown() && !key_event.IsControlDown()) {
    switch (key_event.key_code()) {
      case ui::VKEY_RIGHT:
      case ui::VKEY_END:
      case ui::VKEY_TAB:
        if (key_event.IsShiftDown()) {
          break;
        }
        typed_before_ = std::u16string(sender->GetText()) + *rest;
        sender->SetText(typed_before_);
        UpdateResults();
        return true;
      case ui::VKEY_BACK:
      case ui::VKEY_DELETE:
        complete_ = false;
        Rebuild();
        return true;
      case ui::VKEY_LEFT:
      case ui::VKEY_HOME:
        complete_ = false;
        Rebuild();
        return false;
      default:
        break;
    }
  }
  switch (key_event.key_code()) {
    case ui::VKEY_DOWN:
      Select(selected_ + 1);
      return true;
    case ui::VKEY_UP:
      Select(selected_ - 1);
      return true;
    case ui::VKEY_RETURN:
      // Posted: the text field is still handling this key. ⌘↵ opens the
      // result in a split with the current page (unless it says otherwise).
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&CommandBar::RunSelected, weak_factory_.GetWeakPtr(),
                         key_event.IsCommandDown(), key_event.IsShiftDown()));
      return true;
    case ui::VKEY_ESCAPE:
      base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(&CommandBar::Close, weak_factory_.GetWeakPtr()));
      return true;
    case ui::VKEY_BACK:
      // Layouts: ⌘⌫ deletes the selected one.
      if (!layouts_mode_ || !key_event.IsCommandDown()) {
        return false;
      }
      DeleteSelectedLayout();
      return true;
    case ui::VKEY_TAB:
      // History: the next Space (⇧: the previous one).
      if (!history_mode_) {
        return false;
      }
      CycleHistorySpace(key_event.IsShiftDown());
      return true;
    default:
      return false;
  }
}

void CommandBar::OnWidgetActivationChanged(views::Widget* widget,
                                           bool active) {
  // Clicking elsewhere closes the palette, like a menu.
  if (!active && !keep_open_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&CommandBar::Close, weak_factory_.GetWeakPtr()));
  }
}

void CommandBar::OnWidgetDestroying(views::Widget* widget) {
  widget_observation_.Reset();
  contents_ = nullptr;
  sampler_.reset();
}

void CommandBar::UpdateResults() {
  if (!contents_) {
    return;
  }
  const std::u16string raw(contents_->search()->GetText());
  const std::u16string query =
      Fold(base::TrimWhitespace(raw, base::TRIM_ALL));
  if (sampler_) {
    UpdateResourceResults(query);
    return;
  }
  if (history_mode_) {
    UpdateHistoryResults(std::u16string(
        base::TrimWhitespace(raw, base::TRIM_ALL)));
    return;
  }
  if (layouts_mode_) {
    UpdateLayoutResults(std::u16string(
        base::TrimWhitespace(raw, base::TRIM_ALL)));
    return;
  }
  if (forget_url_.is_valid()) {
    UpdateForgetResults();
    return;
  }
  items_.clear();
  SpacesController* controller = controller_;

  // ↵ with text: go to it, or search it with the default engine. A single
  // word may be a site ("disney"): a known one starting with it, first, the
  // search under it; else the search first, then disney.com, which may not
  // exist.
  site_word_.clear();
  if (!query.empty()) {
    const std::u16string typed(base::TrimWhitespace(raw, base::TRIM_ALL));
    AutocompleteMatch match;
    if (AutocompleteClassifier* classifier =
            AutocompleteClassifierFactory::GetForProfile(
                controller->profile())) {
      classifier->Classify(raw, false, false,
                           metrics::OmniboxEventProto::OTHER, &match, nullptr);
    }
    const bool search = !match.destination_url.is_valid() ||
                        AutocompleteMatch::IsSearchType(match.type);
    GURL site;
    bool guessed = false;
    if (!search) {
      site = match.destination_url;
      // A known site's whole name ("linkedin.com", or completed with ⇥):
      // that site, with its favicon (its https address, its www).
      if (site.SchemeIsHTTPOrHTTPS() && site.GetPath() == "/" &&
          !site.has_query()) {
        if (const GURL known = KnownSiteFor(Site(site));
            known.is_valid() && Site(known) == Site(site)) {
          site = known;
        }
      }
    } else if (typed.size() >= 2 && typed.size() <= 30 &&
               base::IsAsciiAlpha(typed[0]) &&
               std::ranges::all_of(typed, [](char16_t c) {
                 return base::IsAsciiAlpha(c) || base::IsAsciiDigit(c) ||
                        c == u'-';
               })) {
      site_word_ = base::ToLowerASCII(typed);
      site = KnownSiteFor(site_word_);
      if (!site.is_valid()) {
        site = GURL("https://" + base::UTF16ToUTF8(site_word_) + ".com/");
        guessed = true;
      }
    }
    // A favorite's site (the prototype): ↵ groups it into the favorite,
    // ⌘↵ opens a new tab, ⇧↵ a window without sidebar.
    const spaces::Favorite* favorite = nullptr;
    if (site.is_valid() && !guessed) {
      for (const spaces::Favorite& f : controller->favorites()) {
        const GURL favorite_url(f.url);
        if (favorite_url.IntPort() == site.IntPort() &&
            net::registry_controlled_domains::SameDomainOrHost(
                favorite_url, site,
                net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES)) {
          favorite = &f;
          break;
        }
      }
    }
    if (favorite) {
      const std::u16string host = Site(site);
      const size_t count = controller->SharedTabsForFavorite(favorite->id).size();
      const GURL url = site;
      CommandItem group;
      group.section = CommandItem::Section::kGo;
      group.title =
          Tr(u"Regrouper dans $1", {base::UTF8ToUTF16(favorite->title)});
      group.detail =
          count == 0 ? Tr(u"pas encore ouvert")
          : count > 1
              ? Tr(u"$1 pages", {base::NumberToString16(count)})
              : Tr(u"1 page");
      group.trailing = u"↵";
      group.line_icon = Icon::kTileSmall;
      group.icon_url = GURL(favorite->url);
      group.score = 1'000'002;
      group.run = base::BindOnce(&SpacesController::OpenInFavorite,
                                 controller->GetWeakPtr(), favorite->id, url);
      group.run_command = base::BindOnce(&CommandBar::Open,
                                         weak_factory_.GetWeakPtr(), url);
      group.run_shift = base::BindOnce(&CommandBar::OpenInSeparateWindow,
                                       weak_factory_.GetWeakPtr(), url);
      items_.push_back(std::move(group));
      CommandItem tab;
      tab.section = CommandItem::Section::kGo;
      tab.title = Tr(u"Ouvrir $1 dans un nouvel onglet", {host});
      tab.detail = Tr(u"Aujourd’hui");
      tab.trailing = u"⌘↵";
      tab.line_icon = Icon::kPlus;
      tab.score = 1'000'001;
      tab.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                               url);
      items_.push_back(std::move(tab));
      CommandItem window;
      window.section = CommandItem::Section::kGo;
      window.title = Tr(u"Ouvrir $1 dans une fenêtre indépendante", {host});
      window.detail = Tr(u"sans barre latérale");
      window.trailing = u"⇧↵";
      window.line_icon = Icon::kMonitor;
      window.score = 1'000'000;
      window.run = base::BindOnce(&CommandBar::OpenInSeparateWindow,
                                  weak_factory_.GetWeakPtr(), url);
      items_.push_back(std::move(window));
    } else if (site.is_valid() && !guessed) {
      items_.push_back(SiteItem(site, /*guessed=*/false));
    }
    // "ouvre …": what to open, empty for another text.
    const std::u16string wanted =
        controller->profile()->GetPrefs()->GetBoolean(spaces::kInstantLinksPref)
            ? ai::InstantLinkQuery(typed)
            : std::u16string();
    // Straight to the first result, by DuckDuckGo's own way there: above the
    // usual search (↵ opens the first row).
    if (search && !wanted.empty()) {
      CommandItem first;
      first.section = CommandItem::Section::kGo;
      first.title = Tr(u"Ouvrir le premier résultat pour « $1 »", {wanted});
      first.detail = Tr(u"Trouvé par DuckDuckGo");
      first.trailing = site.is_valid() && !guessed ? u"" : u"↵";
      first.line_icon = Icon::kArrowRight;
      first.score = 1'000'000;
      first.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                                 ai::InstantLinkUrl(wanted));
      items_.push_back(std::move(first));
    }
    if (search) {
      CommandItem go;
      go.section = CommandItem::Section::kGo;
      // With Bro's engine, named (a Space's menu › Recherche).
      GURL destination = match.destination_url;
      std::u16string engine;
      if (const GURL url = controller->SearchUrl(raw); url.is_valid()) {
        destination = url;
        engine = controller->SearchEngine()->short_name();
      }
      if (!destination.is_valid()) {
        destination = controller->SearchUrl(raw);
      }
      std::u16string terms = typed;
      // "w chats": with the engine of that shortcut.
      if (std::optional<ShortcutSearch> own =
              FindShortcutSearch(controller->profile(), typed)) {
        destination = own->url;
        engine = std::move(own->engine);
        terms = std::move(own->terms);
      }
      go.title = engine.empty()
                     ? Tr(u"Rechercher « $1 »", {terms})
                     : Tr(u"Rechercher « $1 » sur $2", {terms, engine});
      go.trailing =
          (site.is_valid() && !guessed) || !wanted.empty() ? u"" : u"↵";
      go.line_icon = Icon::kSearch;
      go.score = 999'999;
      if (destination.is_valid()) {
        go.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                                destination);
        items_.push_back(std::move(go));
      }
    }
    // A question, with a page open: Apple's model can answer it from the
    // page, under the search.
    if (search && !replace_current_ && ai::IsSupported() &&
        LooksLikeQuestion(typed)) {
      if (tabs::TabInterface* active = controller->ActiveTab();
          active && active->GetContents()
                        ->GetLastCommittedURL()
                        .SchemeIsHTTPOrHTTPS()) {
        CommandItem ask;
        ask.section = CommandItem::Section::kGo;
        ask.title = Tr(u"Demander à cette page : « $1 »", {typed});
        ask.detail = Tr(u"Avec Apple Intelligence, sur ce Mac");
        ask.line_icon = Icon::kSparkle;
        ask.score = 999'998;
        ask.run = base::BindOnce(
            [](base::WeakPtr<SpacesController> controller,
               std::u16string question) {
              if (controller) {
                AskActivePage(controller.get(), std::move(question));
              }
            },
            controller->GetWeakPtr(), typed);
        items_.push_back(std::move(ask));
      }
    }
    if (site.is_valid() && guessed) {
      items_.push_back(SiteItem(site, /*guessed=*/true));
    }
    // The page's address, still as it was: one click copies it.
    if (replace_current_ && !page_url_.empty() && raw == page_url_) {
      CommandItem copy;
      copy.section = CommandItem::Section::kGo;
      copy.title = Tr(u"Copier l’adresse");
      copy.line_icon = Icon::kLink;
      copy.run = base::BindOnce(
          [](std::u16string url) {
            ui::ScopedClipboardWriter(ui::ClipboardBuffer::kCopyPaste)
                .WriteText(url);
          },
          page_url_);
      items_.push_back(std::move(copy));
    }
  }

  // Actions.
  struct Action {
    std::u16string title;
    std::u16string hint;
    base::OnceClosure run;
    std::u16string shortcut = u"";
    // Default: chosen from the title (IconForAction).
    std::optional<Icon> icon = std::nullopt;
    std::optional<SkColor> icon_color = std::nullopt;
    std::optional<SkColor> dot = std::nullopt;
  };
  std::vector<Action> actions;
  auto unretained = base::Unretained(controller);
  // Its own icon: "New empty tab" does not start with "New tab".
  actions.push_back({Tr(u"Nouvel onglet vide"), u"",
                     base::BindOnce(&SpacesController::NewTab, unretained),
                     u"", Icon::kPlus});
  actions.push_back({Tr(u"Nouveau Space"), u"",
                     base::BindOnce(&SpacesController::AddSpace, unretained),
                     shortcuts::ShortcutLabel(IDC_BRO_NEW_SPACE)});
  actions.push_back(
      {Tr(u"Ouvrir la Bibliothèque"),
       Tr(u"Téléchargements, images, archives, Boosts, Spaces"),
       base::BindOnce(
           [](BrowserView* view) {
             if (SidebarView* sidebar = SidebarView::ForWindow(view->browser());
                 sidebar && !sidebar->IsLibraryOpen()) {
               sidebar->ToggleLibrary();
             }
           },
           browser_view_.get()),
       u"", Icon::kLibrary});
  actions.push_back(
      {Tr(u"Geler les onglets inactifs"), u"",
       base::BindOnce(&SpacesController::SleepBackgroundTabs, unretained),
       shortcuts::ShortcutLabel(IDC_BRO_SLEEP_BACKGROUND_TABS)});
  // Apple's on-device model (apple_ai.h), on macOS 26.
  if (ai::IsSupported()) {
    if (tabs::TabInterface* active = controller->ActiveTab();
        active &&
        active->GetContents()->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      actions.push_back(
          {Tr(u"Résumer la page"), Tr(u"Avec Apple Intelligence, sur ce Mac"),
           base::BindOnce(&SummarizeActivePage, unretained), u"",
           Icon::kSparkle});
    }
    actions.push_back({Tr(u"Ranger les onglets du jour"),
                       Tr(u"Apple Intelligence propose des groupes"),
                       base::BindOnce(&TidyTodayTabs, unretained), u"",
                       Icon::kSparkle});
  }
  if (tabs::TabInterface* active = controller->ActiveTab();
      active && CanWatchPage(controller, active->GetContents())) {
    actions.push_back(
        {Tr(u"Me prévenir si la page change"),
         Tr(u"Le prix, la disponibilité, ou toute la page"),
         base::BindOnce(
             [](base::WeakPtr<SpacesController> controller) {
               tabs::TabInterface* tab =
                   controller ? controller->ActiveTab() : nullptr;
               if (tab) {
                 ShowWatchPanel(BrowserView::GetBrowserViewForBrowser(
                                    tab->GetBrowserWindowInterface()),
                                controller.get(), tab->GetContents());
               }
             },
             controller->GetWeakPtr()),
         u"", Icon::kEye});
  }
  // "Oublier ce site" asks first (ShowForgetSite()).
  if (tabs::TabInterface* active = controller->ActiveTab()) {
    const GURL url = active->GetContents()->GetLastCommittedURL();
    if (const std::string domain = ForgetSiteDomain(url); !domain.empty()) {
      actions.push_back(
          {Tr(u"Oublier ce site"),
           Tr(u"Cookies, données, cache et historique de $1",
              {base::UTF8ToUTF16(domain)}),
           base::BindOnce(&CommandBar::ShowForgetSite,
                          weak_factory_.GetWeakPtr(), url),
           u"", Icon::kForget});
    }
  }
  actions.push_back({Tr(u"Nettoyer les onglets du jour"), u"",
                     base::BindOnce(&SpacesController::CleanToday, unretained),
                     shortcuts::ShortcutLabel(IDC_BRO_CLEAN_TODAY)});
  // Updates (update_checker.h).
  const std::optional<UpdateChecker::Update>& update =
      UpdateChecker::Get().update();
  if (update && update->ready) {
    actions.push_back(
        {Tr(u"Redémarrer pour mettre à jour Bro ($1)",
            {base::UTF8ToUTF16(update->label)}),
         Tr(u"Bro revient avec ses fenêtres"),
         base::BindOnce([] { UpdateChecker::Get().InstallNow(); })});
  } else if (update && !UpdateChecker::Get().installs()) {
    actions.push_back(
        {Tr(u"Mettre à jour Bro ($1)", {base::UTF8ToUTF16(update->label)}),
         Tr(u"Ouvrir la page de la nouvelle version"),
         base::BindOnce(
             [](base::WeakPtr<CommandBar> bar, GURL page) {
               if (bar) {
                 bar->Open(page);
               }
             },
             weak_factory_.GetWeakPtr(), update->page)});
  }
  if (UpdateChecker::IsConfigured()) {
    actions.push_back({Tr(u"Rechercher les mises à jour"), u"",
                       base::BindOnce([] { UpdateChecker::Get().CheckByHand(); })});
  }
  actions.push_back(
      {Tr(u"Capturer la page"), Tr(u"Une zone, ou toute la page"),
       base::BindOnce(&StartCapture, browser_view_.get()),
       shortcuts::ShortcutLabel(IDC_BRO_CAPTURE)});
  actions.push_back(
      {Tr(u"Historique"), Tr(u"Tous les Spaces, ou un seul"),
       base::BindOnce(&CommandBar::ShowHistory, weak_factory_.GetWeakPtr()),
       shortcuts::ShortcutLabel(IDC_SHOW_HISTORY), Icon::kClock});
  actions.push_back(
      {Tr(u"Réglages de Bro"),
       Tr(u"Mises à jour, importer depuis Arc ou un autre navigateur"),
       base::BindOnce(&ShowBroSettings, unretained),
       shortcuts::ShortcutLabel(IDC_BRO_SETTINGS)});
  actions.push_back(
      {Tr(u"Importer depuis Arc"), Tr(u"Spaces, favoris et onglets épinglés"),
       base::BindOnce(&ShowBroSettingsAt, unretained, SettingsPage::kImport),
       u"", Icon::kImport});
  actions.push_back({Tr(u"Quoi de neuf dans Bro"),
                     Tr(u"Les nouveautés et les mini tutos"),
                     base::BindOnce(
                         [](base::WeakPtr<CommandBar> self) {
                           if (self) {
                             chrome::ExecuteCommand(
                                 self->browser_view_->browser(), IDC_BRO_NEWS);
                           }
                         },
                         weak_factory_.GetWeakPtr())});
  // The focus mode (focus_session.h).
  {
    using focus::Phase;
    using focus::Session;
    const Phase phase = Session::Get().phase();
    PrefService* prefs = controller->profile()->GetPrefs();
    if (phase == Phase::kOff) {
      const int minutes = prefs->GetInteger(focus::kMinutesPref);
      actions.push_back(
          {Tr(u"Commencer le focus"),
           minutes > 0 ? Tr(u"$1 min, puis une pause ; rien que la page",
                            {base::NumberToString16(minutes)})
                       : Tr(u"Rien que la page, sans minuteur"),
           base::BindOnce([](int minutes) { Session::Get().Start(minutes); },
                          minutes),
           shortcuts::ShortcutLabel(IDC_BRO_FOCUS)});
      if (minutes != 50) {
        actions.push_back(
            {Tr(u"Focus de 50 minutes"), Tr(u"Puis une pause de 10 min"),
             base::BindOnce([] { Session::Get().Start(50); })});
      }
      if (minutes != 0) {
        actions.push_back({Tr(u"Focus sans minuteur"), u"",
                           base::BindOnce([] { Session::Get().Start(0); })});
      }
    } else {
      if (phase != Phase::kFocus) {
        actions.push_back({Tr(u"Reprendre le focus"), u"",
                           base::BindOnce([] { Session::Get().SkipBreak(); })});
      }
      actions.push_back({Tr(u"Terminer le focus"), u"",
                         base::BindOnce([] { Session::Get().Stop(); }),
                         shortcuts::ShortcutLabel(IDC_BRO_FOCUS)});
    }
  }
  // The reading mode (reader_mode.h), on web pages.
  if (IsReadingActiveTab(controller)) {
    actions.push_back({Tr(u"Quitter le mode lecture"), u"",
                       base::BindOnce(&ToggleReaderMode, unretained),
                       shortcuts::ShortcutLabel(IDC_BRO_READER)});
  } else if (CanReadActiveTab(controller)) {
    actions.push_back({Tr(u"Mode lecture"),
                       Tr(u"Rien que l’article, à votre taille, ou lu à voix haute"),
                       base::BindOnce(&ToggleReaderMode, unretained),
                       shortcuts::ShortcutLabel(IDC_BRO_READER)});
  }
  actions.push_back(
      {Tr(u"Dispositions"), Tr(u"Enregistrer ou rappeler vos fenêtres et écrans"),
       base::BindOnce(&CommandBar::ShowLayouts, weak_factory_.GetWeakPtr()),
       shortcuts::ShortcutLabel(IDC_BRO_LAYOUTS)});
  {
    const std::vector<spaces::Layout> layouts =
        spaces::LoadLayouts(controller->profile()->GetPrefs());
    for (size_t i = 0; i < layouts.size(); ++i) {
      actions.push_back(
          {Tr(u"Disposition « $1 »", {base::UTF8ToUTF16(layouts[i].name)}),
           DescribeLayout(layouts[i]),
           base::BindOnce(
               [](base::WeakPtr<SpacesController> controller,
                  spaces::Layout layout) {
                 if (controller) {
                   RestoreLayout(controller.get(), layout);
                 }
               },
               controller->GetWeakPtr(), layouts[i]),
           i < 9 ? shortcuts::ShortcutLabel(IDC_BRO_LAYOUT_1 +
                                            static_cast<int>(i))
                 : u""});
    }
  }
  actions.push_back(
      {Tr(u"Tableau de bord des ressources"), Tr(u"Mémoire et CPU par onglet"),
       base::BindOnce(&CommandBar::ShowResources, weak_factory_.GetWeakPtr()),
       shortcuts::ShortcutLabel(IDC_BRO_RESOURCES)});
  // Archive delay: the other choices, found by searching "archiv..." (not
  // for one or two letters: they would crowd every search).
  const int archive_hours = controller->ArchiveAfterHours();
  for (int hours : spaces::kArchiveAfterChoices) {
    if (hours != archive_hours && query.size() >= 3) {
      actions.push_back(
          {hours ? Tr(u"Archiver Aujourd'hui après $1",
                      {spaces::ArchiveAfterLabel(hours)})
                 : Tr(u"Ne jamais archiver Aujourd'hui"),
           Tr(u"Actuellement : $1",
              {spaces::ArchiveAfterLabel(archive_hours)}),
           base::BindOnce(&SpacesController::SetArchiveAfterHours, unretained,
                          hours)});
    }
  }
  actions.push_back({Tr(u"Épingler l'onglet"), u"",
                     base::BindOnce(&SpacesController::PinActiveTab, unretained),
                     shortcuts::ShortcutLabel(IDC_BOOKMARK_THIS_TAB)});
  actions.push_back({Tr(u"Nouveau dossier"), u"",
                     base::BindOnce(&SpacesController::NewFolder, unretained,
                                    std::string())});
  // On the current page (with its split).
  if (tabs::TabInterface* active = controller->ActiveTab()) {
    const tabs::TabHandle page = active->GetHandle();
    auto on_page = [&](void (*action)(SpacesController*, tabs::TabInterface*,
                                      size_t),
                       size_t arg) {
      return base::BindOnce(
          [](void (*action)(SpacesController*, tabs::TabInterface*, size_t),
             base::WeakPtr<SpacesController> c, tabs::TabHandle page,
             size_t arg) {
            if (c && page.Get()) {
              action(c.get(), page.Get(), arg);
            }
          },
          action, controller->GetWeakPtr(), page, arg);
    };
    if (controller->CanMoveToNewWindow(active)) {
      actions.push_back(
          {Tr(u"Ouvrir dans une nouvelle fenêtre"), u"",
           on_page([](SpacesController* c, tabs::TabInterface* t, size_t) {
                     c->MoveToNewWindow(t);
                   },
                   0),
           shortcuts::ShortcutLabel(IDC_BRO_MOVE_TO_NEW_WINDOW)});
    }
    const size_t screens = SpacesController::Screens().size();
    const size_t current = controller->CurrentScreen();
    for (size_t i = 0; screens > 1 && i < screens; ++i) {
      if (i != current) {
        actions.push_back(
            {Tr(u"Envoyer vers l'écran $1", {base::NumberToString16(i + 1)}),
             u"",
             on_page([](SpacesController* c, tabs::TabInterface* t,
                        size_t screen) { c->SendToScreen(t, screen); },
                     i),
             i < 9 ? shortcuts::ShortcutLabel(IDC_BRO_SEND_TO_SCREEN_1 +
                                              static_cast<int>(i))
                   : u""});
        actions.push_back(
            {Tr(u"Plein écran sur l'écran $1", {base::NumberToString16(i + 1)}),
             u"",
             on_page([](SpacesController* c, tabs::TabInterface* t,
                        size_t screen) { c->SendToScreenFullscreen(t, screen); },
                     i),
             i < 9 ? shortcuts::ShortcutLabel(IDC_BRO_FULLSCREEN_ON_SCREEN_1 +
                                              static_cast<int>(i))
                   : u""});
      }
    }
    // Its video in the mini player, or back (video_pip.h).
    if (VideoPip* video = VideoPip::For(active->GetContents());
        video->IsAvailable()) {
      actions.push_back(
          {video->IsInMiniPlayer() ? Tr(u"Remettre la vidéo dans la page")
                                   : Tr(u"Mini lecteur"),
           u"",
           base::BindOnce(
               [](base::WeakPtr<content::WebContents> contents) {
                 if (contents) {
                   VideoPip::For(contents.get())->Toggle();
                 }
               },
               active->GetContents()->GetWeakPtr()),
           shortcuts::ShortcutLabel(IDC_BRO_MINI_PLAYER)});
    }
    // Sites excluded from the automatic PiP (auto_pip.h).
    if (const GURL url = active->GetContents()->GetLastCommittedURL();
        url.SchemeIsHTTPOrHTTPS()) {
      Profile* profile = profiles::BroProfileOf(active->GetContents());
      const bool excluded = IsAutoPipExcluded(profile, url);
      actions.push_back(
          {excluded ? Tr(u"Réactiver le PiP automatique sur ce site")
                    : Tr(u"Désactiver le PiP automatique sur ce site"),
           Host(url),
           base::BindOnce(
               [](base::WeakPtr<Profile> profile, const GURL& url,
                  bool excluded) {
                 if (profile) {
                   SetAutoPipExcluded(profile.get(), url, excluded);
                 }
               },
               profile->GetWeakPtr(), url, !excluded)});
    }
    // The site's Boost (boost_panel.h).
    if (const std::string site =
            SiteBoost::EditableSite(active->GetContents());
        !site.empty()) {
      // Once the bar is gone and the window has the focus again: the panel
      // closes when it loses it.
      auto on_window = [&](void (*action)(BrowserView*, SpacesController*)) {
        return base::BindOnce(
            [](base::OnceClosure action) {
              base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, std::move(action));
            },
            base::BindOnce(
                [](void (*action)(BrowserView*, SpacesController*),
                   BrowserView* browser_view,
                   base::WeakPtr<SpacesController> c) {
                  // The controller goes before its window.
                  if (c) {
                    action(browser_view, c.get());
                  }
                },
                action, browser_view_.get(), controller->GetWeakPtr()));
      };
      actions.push_back(
          {Tr(u"Boost : changer l’apparence du site"),
           Tr(u"Couleurs, police et taille du texte de $1",
              {base::UTF8ToUTF16(site)}),
           on_window(&BoostPanel::Show), u"", Icon::kBrush});
      actions.push_back({Tr(u"Masquer des éléments du site"),
                         base::UTF8ToUTF16(site),
                         on_window(&BoostPanel::HideElements), u"",
                         Icon::kBrush});
    }
    // ⌥⌘S toggles: separate the split, or split with the last tab used.
    actions.push_back(
        {active->IsSplit() ? Tr(u"Séparer le split") : Tr(u"Ouvrir en split"),
         u"",
         base::BindOnce(&SpacesController::ToggleSplitWithRecent,
                        controller->GetWeakPtr()),
         shortcuts::ShortcutLabel(IDC_BRO_TOGGLE_SPLIT)});
  }
  int space_command = IDC_BRO_SPACE_1;
  for (const spaces::Space& space : controller->spaces()) {
    const int command = space_command++;
    if (space.id != controller->active_space().id) {
      const std::optional<Icon> icon = SpaceIconFromName(space.icon);
      const SkColor accent = spaces::AccentColor(space.hue);
      actions.push_back(
          {Tr(u"Aller au Space $1", {base::UTF8ToUTF16(space.name)}), u"",
           base::BindOnce(&SpacesController::ActivateSpace, unretained,
                          space.id),
           command <= IDC_BRO_SPACE_9 ? shortcuts::ShortcutLabel(command)
                                      : u"",
           icon, accent,
           icon ? std::nullopt : std::optional<SkColor>(accent)});
    }
  }
  // With an empty query (design): new Space, freeze, split.
  const std::vector<std::u16string> suggested = {
      Tr(u"Nouveau Space"), Tr(u"Geler les onglets inactifs"),
      Tr(u"Ouvrir en split"), Tr(u"Séparer le split")};
  std::vector<CommandItem> action_items;
  for (size_t i = 0; i < actions.size(); ++i) {
    std::optional<int> score = FuzzyScore(query, actions[i].title);
    if (!score ||
        (query.empty() && !std::ranges::contains(suggested, actions[i].title))) {
      continue;
    }
    CommandItem item;
    item.section = CommandItem::Section::kSuggestions;
    item.title = actions[i].title;
    item.detail = actions[i].hint;
    item.trailing = actions[i].shortcut;
    if (actions[i].dot) {
      item.lead_dot = actions[i].dot;
    } else {
      item.line_icon = actions[i].icon ? actions[i].icon
                                       : IconForAction(actions[i].title);
      item.line_icon_color = actions[i].icon_color;
    }
    item.score = *score;
    item.run = std::move(actions[i].run);
    action_items.push_back(std::move(item));
  }

  // Tabs of every Space.
  std::vector<CommandItem> tab_items;
  for (const auto& [tab, space] : controller->AllTabs()) {
    TabUIHelper* helper = TabUIHelper::From(tab);
    const std::u16string title = controller->TitleOf(tab);
    const GURL url = tab->GetContents()->GetVisibleURL();
    std::optional<int> score =
        FuzzyScore(query, title + u" " + DisplayUrl(url));
    if (!score) {
      continue;
    }
    CommandItem item;
    item.section = CommandItem::Section::kTabs;
    // A sleeping tab has no favicon of its own: the favicon database's.
    auto* driver =
        favicon::ContentFaviconDriver::FromWebContents(tab->GetContents());
    if (driver && driver->FaviconIsValid()) {
      item.icon = helper->GetFavicon();
    } else {
      item.icon_url = url;
      item.letter = Host(url).substr(0, 1);
    }
    item.title = ShortTitle(title, url);
    item.detail = DisplayUrl(url);
    // Another Space's: said plainly, since going to it switches Space.
    item.other_space = space->id != controller->active_space().id;
    item.trailing =
        item.other_space
            ? Tr(u"Aller dans $1", {base::UTF8ToUTF16(space->name)})
            : base::UTF8ToUTF16(space->name);
    item.dot = spaces::AccentColor(space->hue);
    item.score = *score;
    item.run = base::BindOnce(
        [](SpacesController* c, tabs::TabHandle handle) {
          if (tabs::TabInterface* t = handle.Get()) {
            c->ActivateTab(t);  // Switches Space when needed.
          }
        },
        unretained, tab->GetHandle());
    tab_items.push_back(std::move(item));
  }

  // Favorites and the active Space's pinned sites, when searching.
  std::vector<CommandItem> site_items;
  if (!query.empty()) {
    for (const spaces::Favorite& favorite : controller->favorites()) {
      std::optional<int> score =
          FuzzyScore(query, base::UTF8ToUTF16(favorite.title) + u" " +
                                DisplayUrl(GURL(favorite.url)));
      if (!score) {
        continue;
      }
      CommandItem item;
      item.section = CommandItem::Section::kSites;
      item.title = base::UTF8ToUTF16(favorite.title);
      item.detail = DisplayUrl(GURL(favorite.url));
      item.icon_url = GURL(favorite.url);
      item.trailing = Tr(u"Favori");
      item.letter = item.title.substr(0, 1);
      item.score = *score;
      // Its shown tab (not the next one, as a click on the shown tile).
      item.run = base::BindOnce(
          [](SpacesController* c, std::string id) {
            if (tabs::TabInterface* tab = c->SharedTabForFavorite(id)) {
              c->ActivateTab(tab);
            } else {
              c->OpenFavorite(id);
            }
          },
          unretained, favorite.id);
      site_items.push_back(std::move(item));
    }
    auto add_pinned = [&](const spaces::PinnedEntry& entry) {
      std::optional<int> score =
          FuzzyScore(query, base::UTF8ToUTF16(entry.title) + u" " +
                                DisplayUrl(GURL(entry.url)));
      if (!score) {
        return;
      }
      CommandItem item;
      item.section = CommandItem::Section::kSites;
      item.title = ShortTitle(base::UTF8ToUTF16(entry.title), GURL(entry.url));
      item.detail = DisplayUrl(GURL(entry.url));
      item.icon_url = GURL(entry.url);
      item.trailing = Tr(u"Épinglé");
      item.letter = item.title.substr(0, 1);
      item.score = *score;
      item.run = base::BindOnce(&SpacesController::OpenEntry, unretained,
                                entry.id);
      site_items.push_back(std::move(item));
    };
    for (const spaces::PinnedEntry& entry : controller->active_space().pinned) {
      if (entry.is_folder()) {
        std::ranges::for_each(entry.children, add_pinned);
      } else {
        add_pinned(entry);
      }
    }
  }

  auto take_best = [&](std::vector<CommandItem>& from, size_t max) {
    if (!query.empty()) {
      std::ranges::stable_sort(from, std::greater<>(), &CommandItem::score);
    }
    for (size_t i = 0; i < from.size() && i < max; ++i) {
      items_.push_back(std::move(from[i]));
    }
  };
  take_best(action_items, kMaxActions);
  take_best(tab_items, query.empty() ? 5 : kMaxTabs);
  take_best(site_items, kMaxSites);

  // Archived today tabs (closed for being unused), when searching: they
  // reopen in their Space.
  std::vector<CommandItem> archived_items;
  if (!query.empty()) {
    for (const spaces::ArchivedTab& tab : controller->ArchivedTabs()) {
      const GURL url(tab.url);
      std::optional<int> score =
          FuzzyScore(query, base::UTF8ToUTF16(tab.title) + u" " +
                                DisplayUrl(url));
      if (!score) {
        continue;
      }
      CommandItem item;
      item.section = CommandItem::Section::kArchived;
      item.title = ShortTitle(base::UTF8ToUTF16(tab.title), url);
      item.detail = DisplayUrl(url);
      item.icon_url = url;
      item.trailing = WhenArchived(tab.archived);
      for (const spaces::Space& space : controller->spaces()) {
        if (space.id == tab.space_id) {
          item.dot = spaces::AccentColor(space.hue);
        }
      }
      item.letter = item.title.substr(0, 1);
      item.score = *score;
      item.run = base::BindOnce(
          [](base::WeakPtr<SpacesController> controller,
             spaces::ArchivedTab tab) {
            if (controller) {
              controller->RestoreArchived(tab);
            }
          },
          controller->GetWeakPtr(), tab);
      archived_items.push_back(std::move(item));
    }
  }
  take_best(archived_items, kMaxSites);

  // History comes back asynchronously; keep the previous results meanwhile.
  history_tracker_.TryCancelAll();
  if (history::HistoryService* history = HistoryServiceFactory::GetForProfile(
          controller->active_profile(), ServiceAccessType::EXPLICIT_ACCESS)) {
    history::QueryOptions options;
    options.max_count = query.empty() ? 3 : kMaxHistory;
    history->QueryHistory(
        query, options,
        base::BindOnce(&CommandBar::OnHistory, weak_factory_.GetWeakPtr(),
                       query),
        &history_tracker_);
  }

  // A strong match (the query at the start of a word) is preselected over
  // "Rechercher …": ↵ then runs it directly. A favorite's site keeps
  // "Regrouper dans …" first, as the prototype.
  selected_ = 0;
  first_line_ = 0;
  int best_score = 0;
  // A known site first ("apple.com": typed, or open, a favorite...) stays
  // chosen, its favicon in the field; one only guessed ("disney.com") gives
  // way to a strong match.
  const bool site_first =
      !items_.empty() && items_[0].section == CommandItem::Section::kGo &&
      items_[0].icon_url.is_valid() && !items_[0].guessed_site;
  for (size_t i = 0; i < items_.size() && !items_[0].run_command && !site_first;
       ++i) {
    if (items_[i].section != CommandItem::Section::kGo &&
        !items_[i].other_space && items_[i].score >= 140 &&
        items_[i].score > best_score) {
      best_score = items_[i].score;
      selected_ = static_cast<int>(i);
    }
  }
  first_line_ = 0;
  FetchIcons();
  Rebuild();
}

void CommandBar::UpdateResourceResults(const std::u16string& query) {
  // The selected row, found again after the rows are sorted again.
  std::optional<tabs::TabHandle> selected_tab;
  std::u16string selected_title;
  if (selected_ >= 0 && static_cast<size_t>(selected_) < items_.size()) {
    selected_tab = items_[selected_].tab;
    selected_title = items_[selected_].title;
  }
  items_.clear();
  history_items_.clear();
  SpacesController* controller = controller_;
  auto metrics = [](int64_t bytes, std::optional<double> cpu) {
    std::u16string text = FormatMemory(bytes);
    if (cpu) {
      text += u" · " + base::NumberToString16(std::lround(*cpu)) + u" %";
    }
    return text;
  };

  // First: freeze what is not shown.
  const std::u16string freeze = Tr(u"Geler les onglets inactifs");
  if (FuzzyScore(query, freeze)) {
    const int64_t freeable = controller->InactiveTabsMemory();
    CommandItem item;
    item.section = CommandItem::Section::kGo;
    item.title = freeze;
    item.detail = freeable > 0 ? Tr(u"libère ≈ $1", {FormatMemory(freeable)})
                               : Tr(u"rien à libérer");
    item.line_icon = Icon::kMoon;
    item.run = base::BindOnce(&SpacesController::SleepInactiveTabs,
                              controller->GetWeakPtr());
    items_.push_back(std::move(item));
  }

  // Every tab (favorites too), heaviest first; sleeping ones at the end.
  std::vector<std::pair<tabs::TabInterface*, const spaces::Space*>> tabs =
      controller->AllTabs();
  for (const spaces::Favorite& favorite : controller->favorites()) {
    if (tabs::TabInterface* tab = controller->SharedTabForFavorite(favorite.id)) {
      tabs.emplace_back(tab, nullptr);
    }
  }
  std::vector<CommandItem> tab_items;
  for (const auto& [tab, space] : tabs) {
    TabUIHelper* helper = TabUIHelper::From(tab);
    const GURL url = tab->GetContents()->GetVisibleURL();
    if (!FuzzyScore(query, helper->GetTitle() + u" " + Host(url))) {
      continue;
    }
    const SpacesController::TabState state = controller->StateOf(tab);
    int64_t bytes = 0;
    if (auto* usage = TabResourceUsageTabHelper::From(tab)) {
      bytes = static_cast<int64_t>(usage->GetMemoryUsage().InBytes());
    }
    CommandItem item;
    item.section = CommandItem::Section::kResourceTabs;
    item.icon = helper->GetFavicon();
    item.title = helper->GetTitle();
    item.detail = Host(url);
    if (space) {
      item.dot = spaces::AccentColor(space->hue);
    }
    if (state.sleeping) {
      item.trailing = Tr(u"En veille");
      bytes = 0;  // Its memory is freed.
    } else if (state.frozen) {
      item.trailing = Tr(u"Gelé · $1", {FormatMemory(bytes)});
    } else {
      item.trailing = metrics(bytes, sampler_->ready()
                                         ? sampler_->TabCpu(tab->GetContents())
                                         : std::nullopt);
    }
    // Sorted on the memory; sleeping tabs last.
    item.score = state.sleeping ? -1
                                : static_cast<int>(std::min<int64_t>(
                                      bytes / 1000, 2'000'000'000));
    item.run = base::BindOnce(
        [](base::WeakPtr<SpacesController> c, tabs::TabHandle handle) {
          if (c && handle.Get()) {
            c->ActivateTab(handle.Get());  // Switches Space when needed.
          }
        },
        controller->GetWeakPtr(), tab->GetHandle());
    item.tab = tab->GetHandle();
    tab_items.push_back(std::move(item));
  }
  std::ranges::stable_sort(tab_items, std::greater<>(), &CommandItem::score);
  std::ranges::move(tab_items, std::back_inserter(items_));

  // Extensions and the browser itself (not filtered: they are few).
  if (sampler_->ready()) {
    for (const ResourceSampler::Usage& extension : sampler_->extensions()) {
      CommandItem item;
      item.section = CommandItem::Section::kResourceOthers;
      item.icon = ui::ImageModel::FromImageSkia(extension.icon);
      item.title = extension.title;
      item.trailing = metrics(extension.bytes, extension.cpu);
      items_.push_back(std::move(item));
    }
    CommandItem browser;
    browser.section = CommandItem::Section::kResourceOthers;
    browser.line_icon = Icon::kBars;
    browser.title = sampler_->browser().title;
    browser.trailing =
        metrics(sampler_->browser().bytes, sampler_->browser().cpu);
    items_.push_back(std::move(browser));
  }

  // A refresh keeps the selected row; a new query starts from the top.
  if (query != resources_query_) {
    resources_query_ = query;
    selected_ = 0;
    first_line_ = 0;
  } else {
    auto it = std::ranges::find_if(items_, [&](const CommandItem& item) {
      return selected_tab ? item.tab == selected_tab
                          : item.title == selected_title;
    });
    if (it != items_.end()) {
      selected_ = static_cast<int>(it - items_.begin());
    }
  }
  Rebuild();
}

void CommandBar::UpdateHistoryResults(const std::u16string& query) {
  items_.clear();
  history_tracker_.TryCancelAll();
  // A Space's history is in its profile.
  Profile* profile = controller_->active_profile();
  if (history_space_) {
    profile = profiles::Get(
        controller_->profile(),
        spaces::ProfileOfTab(controller_->profile()->GetPrefs(),
                             *history_space_, std::string()));
  }
  if (history::HistoryService* history = HistoryServiceFactory::GetForProfile(
          profile, ServiceAccessType::EXPLICIT_ACCESS)) {
    history::QueryOptions options;
    options.max_count = 60;
    if (history_space_) {
      options.app_id = spaces::kHistoryTagPrefix + *history_space_;
    }
    history->QueryHistory(
        query, options,
        base::BindOnce(&CommandBar::OnHistoryPage, weak_factory_.GetWeakPtr()),
        &history_tracker_);
  }
  selected_ = 0;
  first_line_ = 0;
  Rebuild();
}

void CommandBar::OnHistoryPage(history::QueryResults results) {
  history_items_.clear();
  for (size_t i = 0; i < results.size(); ++i) {
    const history::URLResult& result = results[i];
    CommandItem item;
    item.section = CommandItem::Section::kHistory;
    item.title = result.title().empty()
                     ? DisplayUrl(result.url())
                     : ShortTitle(result.title(), result.url());
    item.detail = result.title().empty() ? u"" : DisplayUrl(result.url());
    item.icon_url = result.url();
    item.trailing = WhenVisited(result.visit_time()) + u" " +
                    base::TimeFormatTimeOfDay(result.visit_time());
    // The Space it was visited in.
    const std::string& tag = result.app_id().value_or("");
    if (tag.starts_with(spaces::kHistoryTagPrefix)) {
      const std::string space_id =
          tag.substr(std::size(spaces::kHistoryTagPrefix) - 1);
      for (const spaces::Space& space : controller_->spaces()) {
        if (space.id == space_id) {
          item.dot = spaces::AccentColor(space.hue);
        }
      }
    }
    item.letter = Host(result.url()).substr(0, 1);
    item.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                              result.url());
    history_items_.push_back(std::move(item));
  }
  // Chromium's page: every visit, its deletion.
  CommandItem all;
  all.section = CommandItem::Section::kGo;
  all.title = Tr(u"Ouvrir tout l'historique");
  all.detail = u"chrome://history";
  all.line_icon = Icon::kClock;
  all.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                           GURL("chrome://history"));
  history_items_.push_back(std::move(all));
  FetchIcons();
  Rebuild();
}

void CommandBar::OnHistory(std::u16string query,
                           history::QueryResults results) {
  history_items_.clear();
  // Shown once: an address (claude.ai and claude.ai/design both are) is
  // listed by its latest visit, not when a tab above shows it.
  std::set<std::u16string> listed;
  for (const CommandItem& item : items_) {
    if (item.section == CommandItem::Section::kTabs) {
      listed.insert(item.detail);
    }
  }
  // A site of the history for the word typed, in place of the one guessed:
  // it exists, so it goes first, before the search.
  GURL site;
  for (size_t i = 0; i < results.size(); ++i) {
    const history::URLResult& result = results[i];
    const GURL& url = result.url();
    if (!site_word_.empty() && url.SchemeIsHTTPOrHTTPS() &&
        base::StartsWith(Site(url), site_word_)) {
      const GURL root = url.GetWithEmptyPath();
      if (!site.is_valid() || Site(root).size() < Site(site).size()) {
        site = root;
      }
    }
    if (!listed.insert(DisplayUrl(url)).second) {
      continue;
    }
    CommandItem item;
    item.section = CommandItem::Section::kHistory;
    item.title = result.title().empty() ? DisplayUrl(url)
                                        : ShortTitle(result.title(), url);
    item.detail = result.title().empty() ? u"" : DisplayUrl(url);
    item.icon_url = url;
    item.trailing = WhenVisited(result.visit_time());
    const std::string& tag = result.app_id().value_or("");
    if (tag.starts_with(spaces::kHistoryTagPrefix)) {
      const std::string space_id =
          tag.substr(std::size(spaces::kHistoryTagPrefix) - 1);
      for (const spaces::Space& space : controller_->spaces()) {
        if (space.id == space_id) {
          item.dot = spaces::AccentColor(space.hue);
        }
      }
    }
    item.letter = Host(url).substr(0, 1);
    item.run = base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(),
                              url);
    history_items_.push_back(std::move(item));
  }
  if (site.is_valid()) {
    const auto guess = std::ranges::find(items_, true,
                                         &CommandItem::guessed_site);
    if (guess != items_.end()) {
      const int at = static_cast<int>(guess - items_.begin());
      items_.erase(guess);
      items_.insert(items_.begin(), SiteItem(site, /*guessed=*/false));
      // The row chosen with the arrows stays chosen.
      if (selected_ == at) {
        selected_ = 0;
      } else if (selected_ > 0 && selected_ < at) {
        ++selected_;
      }
      // ↵ is the first row's.
      for (size_t i = 1; i < items_.size(); ++i) {
        if (items_[i].section == CommandItem::Section::kGo &&
            items_[i].trailing == u"↵") {
          items_[i].trailing.clear();
        }
      }
    }
  }
  FetchIcons();
  Rebuild();
}

CommandItem CommandBar::SiteItem(const GURL& url, bool guessed) {
  CommandItem item;
  item.section = CommandItem::Section::kGo;
  item.title = DisplayUrl(url);
  item.trailing = guessed ? u"" : u"↵";
  item.line_icon = Icon::kGlobe;
  item.icon_url = url;
  item.guessed_site = guessed;
  item.site = true;
  item.score = guessed ? 999'998 : 1'000'001;
  item.run =
      base::BindOnce(&CommandBar::Open, weak_factory_.GetWeakPtr(), url);
  return item;
}

GURL CommandBar::KnownSiteFor(const std::u16string& word) const {
  GURL best;
  auto consider = [&](const GURL& url) {
    if (!url.SchemeIsHTTPOrHTTPS() || !base::StartsWith(Site(url), word)) {
      return;
    }
    const GURL root = url.GetWithEmptyPath();
    // "disney.com" before "disneyplus.com": the shortest.
    if (!best.is_valid() || Site(root).size() < Site(best).size()) {
      best = root;
    }
  };
  for (const auto& [tab, space] : controller_->AllTabs()) {
    // Not one that failed to load (a guess that does not exist).
    content::NavigationEntry* entry =
        tab->GetContents()->GetController().GetVisibleEntry();
    if (!entry || entry->GetPageType() != content::PAGE_TYPE_ERROR) {
      consider(tab->GetContents()->GetVisibleURL());
    }
  }
  for (const spaces::Favorite& favorite : controller_->favorites()) {
    consider(GURL(favorite.url));
  }
  for (const spaces::PinnedEntry& entry : controller_->active_space().pinned) {
    consider(GURL(entry.url));
    for (const spaces::PinnedEntry& child : entry.children) {
      consider(GURL(child.url));
    }
  }
  for (const spaces::ArchivedTab& tab : controller_->ArchivedTabs()) {
    consider(GURL(tab.url));
  }
  return best;
}

void CommandBar::FetchIcons() {
  for (std::vector<CommandItem>* list : {&items_, &history_items_}) {
    for (CommandItem& item : *list) {
      if (!item.icon.IsEmpty() || !item.icon_url.is_valid()) {
        continue;
      }
      auto [it, added] = icons_.try_emplace(item.icon_url);
      if (!added) {
        item.icon = it->second;  // Found before (or not there).
        continue;
      }
      FetchSiteIcon(controller_->active_profile(), item.icon_url,
                    base::BindOnce(&CommandBar::OnIcon,
                                   weak_factory_.GetWeakPtr(), item.icon_url),
                    &icon_tracker_);
    }
  }
}

void CommandBar::OnIcon(GURL url, ui::ImageModel icon) {
  if (icon.IsEmpty()) {
    return;
  }
  icons_[url] = icon;
  bool shown = false;
  for (std::vector<CommandItem>* list : {&items_, &history_items_}) {
    for (CommandItem& item : *list) {
      if (item.icon.IsEmpty() && item.icon_url == url) {
        item.icon = icon;
        shown = true;
      }
    }
  }
  if (shown) {
    Rebuild();
  }
}

void CommandBar::Rebuild() {
  if (!contents_) {
    return;
  }
  views::View* results = contents_->results();
  results->RemoveAllChildViews();
  const SkColor accent = spaces::AccentColor(controller_->active_space().hue);
  const std::u16string query = Fold(
      base::TrimWhitespace(contents_->search()->GetText(), base::TRIM_ALL));

  int room = kMaxHeight - kSearchHeight - 1 - kPadding - kFooterHeight;
  if (history_mode_) {
    room -= results->AddChildView(
                       std::make_unique<SpaceChips>(this, *controller_))
                ->GetPreferredSize()
                .height();
  }
  // Visible rows: items_ then history_items_, with a title per section.
  std::vector<CommandItem*> rows;
  for (CommandItem& item : items_) {
    rows.push_back(&item);
  }
  for (CommandItem& item : history_items_) {
    rows.push_back(&item);
  }
  selected_ = std::clamp(selected_, 0, std::max(0, int(rows.size()) - 1));
  // The site completed in the field: not listed (↑ from the next row
  // selects it again).
  const bool completed = Completion(/*selected=*/false).has_value();
  // The lines: a section's title (row -1), then its rows.
  struct Line {
    int row;
    CommandItem::Section section;
  };
  std::vector<Line> lines;
  std::optional<CommandItem::Section> section;
  int selected_line = 0;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (completed && i == 0) {
      continue;
    }
    if (rows[i]->section != section) {
      section = rows[i]->section;
      if (!SectionTitle(*section).empty()) {
        lines.push_back({-1, *section});
      }
    }
    if (static_cast<int>(i) == selected_) {
      selected_line = static_cast<int>(lines.size());
    }
    lines.push_back({static_cast<int>(i), *section});
  }
  auto line_height = [](const Line& line) {
    return line.row < 0 ? kHeaderHeight : kRowHeight;
  };
  // Scrolled so that the selected row shows, with its section's title when
  // it is the section's first.
  int first = std::clamp(first_line_, 0, std::max(0, int(lines.size()) - 1));
  if (selected_line < first) {
    first = selected_line;
  }
  if (first > 0 && first == selected_line && lines[first - 1].row < 0) {
    --first;
  }
  auto height_between = [&](int from, int to) {
    int height = 0;
    for (int i = from; i <= to; ++i) {
      height += line_height(lines[i]);
    }
    return height;
  };
  while (first < selected_line && height_between(first, selected_line) > room) {
    ++first;
  }
  first_line_ = first;
  int used = 0;
  for (int l = first; l < static_cast<int>(lines.size()); ++l) {
    used += line_height(lines[l]);
    if (used > room) {
      break;
    }
    if (lines[l].row < 0) {
      results->AddChildView(std::make_unique<TextLine>(
          SectionTitle(lines[l].section), u"", kHeaderHeight, /*bold=*/true));
      continue;
    }
    const size_t i = static_cast<size_t>(lines[l].row);
    results->AddChildView(std::make_unique<CommandRow>(
        *rows[i], query, static_cast<int>(i) == selected_, accent,
        base::BindRepeating(
            [](base::WeakPtr<CommandBar> bar, size_t index) {
              // Posted: this row is deleted when the palette closes.
              base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                  FROM_HERE, base::BindOnce(&CommandBar::Run, bar, index,
                                            /*split=*/false));
            },
            weak_factory_.GetWeakPtr(), i)));
  }
  if (history_mode_) {
    std::u16string shown = Tr(u"Tous les Spaces");
    for (const spaces::Space& space : controller_->spaces()) {
      if (history_space_ == space.id) {
        shown = Tr(u"Visites dans « $1 »", {base::UTF8ToUTF16(space.name)});
      }
    }
    contents_->SetFooter(
        Tr(u"↑↓ Naviguer      ↵ Ouvrir      ⇥ Filtrer par Space"), shown);
  } else if (layouts_mode_) {
    const size_t saved =
        spaces::LoadLayouts(controller_->profile()->GetPrefs()).size();
    contents_->SetFooter(
        Tr(u"↑↓ Naviguer      ↵ Choisir      ⌘⌫ Supprimer"),
        saved == 1 ? Tr(u"1 disposition")
                   : Tr(u"$1 dispositions", {base::NumberToString16(saved)}));
  } else if (sampler_) {
    contents_->SetFooter(
        Tr(u"↑↓ Naviguer      ↵ Afficher"),
        sampler_->ready()
            ? Tr(u"Total : $1 · $2 % CPU",
                 {FormatMemory(sampler_->total().bytes),
                  base::NumberToString16(std::lround(sampler_->total().cpu))})
            : Tr(u"Mesure…"));
  } else {
    const size_t spaces = controller_->spaces().size();
    contents_->SetFooter(
        Tr(u"↑↓ Naviguer      ↵ Ouvrir      ⌘↵ Ouvrir en split"),
        Tr(spaces > 1 ? u"Recherche dans $1 Spaces"
                      : u"Recherche dans $1 Space",
           {base::NumberToString16(spaces)}));
  }

  // The site ↵ goes to ("disney" → disney.com): its favicon in the field.
  ui::ImageModel lead;
  if (selected_ < static_cast<int>(rows.size()) &&
      rows[selected_]->section == CommandItem::Section::kGo &&
      rows[selected_]->icon_url.is_valid()) {
    lead = rows[selected_]->icon;
  }
  contents_->SetLeadIcon(std::move(lead));
  contents_->SetCompletion(Completion(/*selected=*/true));

  const int height =
      std::min(contents_->GetPreferredSize().height(), kMaxHeight);
  widget_->SetBounds(BoundsFor(height));
  contents_->InvalidateLayout();
  contents_->SchedulePaint();
}

std::optional<std::u16string> CommandBar::Completion(bool selected) const {
  if (!contents_ || !complete_ || history_mode_ || layouts_mode_ || sampler_ ||
      forget_url_.is_valid() || items_.empty() || !items_[0].site ||
      items_[0].guessed_site || (selected && selected_ != 0)) {
    return std::nullopt;
  }
  const views::Textfield* search = contents_->search();
  const std::u16string text(search->GetText());
  const std::u16string& name = items_[0].title;
  if (text.empty() || text.size() > name.size() ||
      !base::StartsWith(name, text, base::CompareCase::INSENSITIVE_ASCII) ||
      search->HasSelection() || search->GetCursorPosition() != text.size()) {
    return std::nullopt;
  }
  return name.substr(text.size());
}

void CommandBar::Select(int index) {
  const int count = static_cast<int>(items_.size() + history_items_.size());
  if (count == 0) {
    return;
  }
  selected_ = (index + count) % count;
  Rebuild();
}

void CommandBar::RunSelected(bool command, bool shift) {
  const size_t index = static_cast<size_t>(selected_);
  if (layouts_mode_) {
    Run(index, /*split=*/false);
    return;
  }
  if (index < items_.size() && (command || shift)) {
    base::OnceClosure& other =
        command ? items_[index].run_command : items_[index].run_shift;
    if (other) {
      base::OnceClosure run = std::move(other);
      Close();
      std::move(run).Run();
      return;
    }
  }
  Run(index, command);
}

void CommandBar::Run(size_t index, bool split) {
  // Saving a layout keeps the palette, which then lists it.
  if (layouts_mode_ && index < items_.size() &&
      items_[index].section == CommandItem::Section::kLayoutSave) {
    base::OnceClosure save = std::move(items_[index].run);
    if (save) {
      std::move(save).Run();
    }
    if (contents_) {
      contents_->search()->SetText(u"");
    }
    UpdateResults();
    return;
  }
  base::OnceClosure run;
  if (index < items_.size()) {
    run = std::move(items_[index].run);
  } else if (index - items_.size() < history_items_.size()) {
    run = std::move(history_items_[index - items_.size()].run);
  }
  if (split) {
    // The result opens in a new tab (or goes to its tab), which then joins
    // the page that was showing.
    replace_current_ = false;
  }
  tabs::TabInterface* before = controller_->ActiveTab();
  const std::optional<tabs::TabHandle> before_handle =
      before ? std::make_optional(before->GetHandle()) : std::nullopt;
  SpacesController* controller = controller_;
  Close();
  if (run) {
    std::move(run).Run();
  }
  // The result joins the page (or split) that was showing, on its right.
  if (split && before_handle && before_handle->Get()) {
    tabs::TabInterface* opened = controller->ActiveTab();
    if (opened && opened != before_handle->Get()) {
      controller->ActivateTab(before_handle->Get());
      controller->OpenInSplit(opened, /*below=*/false);
    }
  }
}

void CommandBar::Open(const GURL& url) {
  TabStripModel* model = browser_view_->browser()->GetTabStripModel();
  if (replace_current_ && model->GetActiveWebContents()) {
    model->GetActiveWebContents()->GetController().LoadURL(
        url, content::Referrer(), ui::PAGE_TRANSITION_TYPED, std::string());
    return;
  }
  chrome::AddSelectedTabWithURL(browser_view_->browser(), url,
                                ui::PAGE_TRANSITION_TYPED);
}

void CommandBar::OpenInSeparateWindow(const GURL& url) {
  NavigateParams params(browser_view_->browser(), url,
                        ui::PAGE_TRANSITION_TYPED);
  params.disposition = WindowOpenDisposition::kNewPopup;
  Navigate(&params);
}

gfx::Rect CommandBar::BoundsFor(int height) const {
  // Over the address field it opens from, its search row on the field, as
  // wide as the window leaves room for.
  if (field_) {
    const gfx::Rect window =
        browser_view_->GetWidget()->GetWindowBoundsInScreen();
    if (centered_) {
      // Centered on it, over the page, as wide as anywhere else.
      const int width = std::min(kWidth, window.width() - 40);
      const int x = std::clamp(field_->CenterPoint().x() - width / 2,
                               window.x() + 8,
                               std::max(window.x() + 8,
                                        window.right() - 8 - width));
      return gfx::Rect(x, field_->CenterPoint().y() - kSearchHeight / 2,
                       width, height);
    }
    const int x = field_->x() - kPadding;
    const int width =
        std::max(field_->width(), std::min(kWidth, window.right() - 8 - x));
    return gfx::Rect(x, field_->CenterPoint().y() - kSearchHeight / 2, width,
                     height);
  }
  // Centered on the web zone, a little above its middle.
  const gfx::Rect zone = browser_view_->multi_contents_view()->GetBoundsInScreen();
  const int width = std::min(kWidth, zone.width() - 40);
  return gfx::Rect(zone.x() + (zone.width() - width) / 2,
                   zone.y() + std::max(40, zone.height() / 8), width, height);
}

}  // namespace bro
