#include "bro/browser/ui/shortcuts_settings.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/i18n/string_search.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "bro/browser/shortcuts/shortcut_commands.h"
#include "bro/browser/shortcuts/shortcut_map.h"
#include "bro/browser/shortcuts/shortcut_service.h"
#include "bro/browser/ui/bro_icons.h"
#include "bro/browser/ui/bro_strings.h"
#include "cc/paint/paint_flags.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/vector2d_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/gfx/shadow_value.h"
#include "ui/gfx/skia_paint_util.h"
#include "ui/gfx/text_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace bro {

namespace {

using shortcuts::Command;
using shortcuts::Shortcut;
using shortcuts::ShortcutMap;
using shortcuts::ShortcutService;

// The measures of the other pages (bro_settings.cc).
constexpr int kRowSide = 14;
constexpr int kCardRadius = 10;
constexpr int kControlHeight = 24;
constexpr int kControlRadius = 6;
constexpr int kIconButton = 20;

gfx::FontList Font(int size,
                   gfx::Font::Weight weight = gfx::Font::Weight::NORMAL) {
  return gfx::FontList().DeriveWithSizeDelta(size - 13).DeriveWithWeight(
      weight);
}

enum class Tone { kText, kSecondary };

class Text : public views::Label {
  METADATA_HEADER(Text, views::Label)

 public:
  Text(const ShortcutsLook* look, std::u16string text, gfx::FontList font,
       Tone tone)
      : views::Label(std::move(text)), look_(look), tone_(tone) {
    SetFontList(font);
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetAutoColorReadabilityEnabled(false);
    SetSubpixelRenderingEnabled(false);
    Recolor();
  }

  void Recolor() {
    SetEnabledColor(tone_ == Tone::kText ? look_->text : look_->secondary);
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  const Tone tone_;
};

BEGIN_METADATA(Text)
END_METADATA

// The page's buttons: 24 px, raised, or filled with the accent.
class PlainButton : public views::Button {
  METADATA_HEADER(PlainButton, views::Button)

 public:
  PlainButton(const ShortcutsLook* look, std::u16string text, bool filled,
              PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        text_(std::move(text)),
        filled_(filled) {
    GetViewAccessibility().SetName(text_);
  }

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(gfx::GetStringWidth(text_, Font(13)) + 24,
                     kControlHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(filled_ ? look_->accent : look_->control);
    flags.setLooper(gfx::CreateShadowDrawLooper(
        {gfx::ShadowValue(gfx::Vector2d(0, 1), 1.5, look_->control_shadow)}));
    canvas->DrawRoundRect(bounds, kControlRadius, flags);
    flags.setLooper(nullptr);
    if (!filled_) {
      flags.setStyle(cc::PaintFlags::kStroke_Style);
      flags.setStrokeWidth(0.5f);
      flags.setColor(look_->control_ring);
      gfx::RectF ring = bounds;
      ring.Inset(0.25f);
      canvas->DrawRoundRect(ring, kControlRadius, flags);
      flags.setStyle(cc::PaintFlags::kFill_Style);
    }
    if (GetState() == STATE_PRESSED) {
      flags.setColor(look_->hover);
      canvas->DrawRoundRect(bounds, kControlRadius, flags);
    }
    canvas->DrawStringRectWithFlags(
        text_, Font(13), filled_ ? SK_ColorWHITE : look_->text,
        GetLocalBounds(), gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  const std::u16string text_;
  const bool filled_;
};

BEGIN_METADATA(PlainButton)
END_METADATA

// A row's small buttons: the shortcut it came with, none.
class SmallButton : public views::Button {
  METADATA_HEADER(SmallButton, views::Button)

 public:
  SmallButton(const ShortcutsLook* look, Icon icon, int icon_size,
              const std::u16string& name, PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        icon_(icon),
        icon_size_(icon_size) {
    SetPreferredSize(gfx::Size(kIconButton, kIconButton));
    SetTooltipText(name);
    GetViewAccessibility().SetName(name);
  }

  // Keeps its place when there is nothing to do, so that the shortcuts stay
  // aligned.
  void SetShown(bool shown) {
    if (shown == shown_) {
      return;
    }
    shown_ = shown;
    SetEnabled(shown);
    SetFocusBehavior(shown ? FocusBehavior::ACCESSIBLE_ONLY
                           : FocusBehavior::NEVER);
    GetViewAccessibility().SetIsIgnored(!shown);
    // No tooltip either.
    SetCanProcessEventsWithinSubtree(shown);
    SchedulePaint();
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!shown_) {
      return;
    }
    const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    if (hot) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(look_->hover);
      canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), 5, flags);
    }
    const float inset = (kIconButton - icon_size_) / 2.0f;
    PaintIcon(canvas, icon_, gfx::RectF(inset, inset, icon_size_, icon_size_),
              hot ? look_->text : look_->tertiary);
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  const Icon icon_;
  const int icon_size_;
  bool shown_ = true;
};

BEGIN_METADATA(SmallButton)
END_METADATA

// A command's shortcut: a field to click, then to type the keys in.
class KeysButton : public views::Button {
  METADATA_HEADER(KeysButton, views::Button)

 public:
  KeysButton(const ShortcutsLook* look, PressedCallback pressed,
             base::RepeatingClosure blurred)
      : views::Button(std::move(pressed)),
        look_(look),
        blurred_(std::move(blurred)) {
    SetFocusBehavior(FocusBehavior::ALWAYS);
    SetInstallFocusRingOnFocus(false);
    GetViewAccessibility().SetName(Tr(u"Raccourci"));
  }

  void Set(std::u16string keys, bool recording) {
    keys_ = std::move(keys);
    recording_ = recording;
    PreferredSizeChanged();
    SchedulePaint();
  }

  // views::Button:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(
        std::max(84, gfx::GetStringWidth(Shown(), Font(13)) + 20),
        kControlHeight);
  }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(look_->field);
    canvas->DrawRoundRect(bounds, kControlRadius, flags);
    if (!recording_ &&
        (GetState() == STATE_HOVERED || GetState() == STATE_PRESSED)) {
      flags.setColor(look_->hover);
      canvas->DrawRoundRect(bounds, kControlRadius, flags);
    }
    // Waiting for keys, or reached with the keyboard: the accent around it.
    const float stroke = recording_ || HasFocus() ? 2 : 1;
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(stroke);
    flags.setColor(stroke > 1 ? look_->accent : look_->field_ring);
    bounds.Inset(stroke / 2);
    canvas->DrawRoundRect(bounds, kControlRadius - stroke / 2, flags);
    canvas->DrawStringRectWithFlags(
        Shown(), Font(13),
        recording_ || keys_.empty() ? look_->tertiary : look_->text,
        GetLocalBounds(), gfx::Canvas::TEXT_ALIGN_CENTER);
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }

  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
    blurred_.Run();
  }

 private:
  std::u16string Shown() const {
    return recording_      ? Tr(u"Tapez les touches…")
           : keys_.empty() ? Tr(u"Ajouter")
                           : keys_;
  }

  const raw_ptr<const ShortcutsLook> look_;
  const base::RepeatingClosure blurred_;
  std::u16string keys_;
  bool recording_ = false;
};

BEGIN_METADATA(KeysButton)
END_METADATA

// A line of a card, a hairline above it unless it is the first shown.
class CardLine : public views::BoxLayoutView {
  METADATA_HEADER(CardLine, views::BoxLayoutView)

 public:
  explicit CardLine(const ShortcutsLook* look) : look_(look) {}

  void SetFirst(bool first) {
    first_ = first;
    SchedulePaint();
  }

  void OnPaint(gfx::Canvas* canvas) override {
    if (!first_) {
      canvas->FillRect(
          gfx::Rect(kRowSide, 0, width() - 2 * kRowSide, 1), look_->hair);
    }
  }

 protected:
  const ShortcutsLook& look() const { return *look_; }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  bool first_ = false;
};

BEGIN_METADATA(CardLine)
END_METADATA

class Row;

class RowDelegate {
 public:
  virtual ~RowDelegate() = default;
  virtual void OnRecord(Row* row) = 0;
  virtual void OnLeft(Row* row) = 0;  // The keyboard went elsewhere.
  virtual void OnRemove(Row* row) = 0;
  virtual void OnReset(Row* row) = 0;
  virtual void OnTakeOver(Row* row) = 0;
  virtual void OnDismiss(Row* row) = 0;
};

// A command: its name, its shortcut, what to know about it underneath.
class Row : public CardLine {
  METADATA_HEADER(Row, CardLine)

 public:
  Row(const ShortcutsLook* look, const Command* command, int width,
      base::WeakPtr<RowDelegate> delegate)
      : CardLine(look), command_(command), delegate_(std::move(delegate)) {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetInsideBorderInsets(gfx::Insets::TLBR(8, kRowSide, 8, 8));
    SetBetweenChildSpacing(4);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    SetNotifyEnterExitOnChild(true);

    auto* line = AddChildView(std::make_unique<views::BoxLayoutView>());
    line->SetBetweenChildSpacing(4);
    line->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* title = line->AddChildView(
        std::make_unique<Text>(look, command->Title(), Font(13), Tone::kText));
    title->SetElideBehavior(gfx::ELIDE_TAIL);
    line->SetFlexForView(title, 1);
    reset_ = line->AddChildView(std::make_unique<SmallButton>(
        look, Icon::kReload, 12, Tr(u"Remettre le raccourci d’origine"),
        Call(&RowDelegate::OnReset)));
    keys_ = line->AddChildView(std::make_unique<KeysButton>(
        look, Call(&RowDelegate::OnRecord), Call(&RowDelegate::OnLeft)));
    remove_ = line->AddChildView(std::make_unique<SmallButton>(
        look, Icon::kX, 10, Tr(u"Retirer le raccourci"),
        Call(&RowDelegate::OnRemove)));

    note_ = AddChildView(std::make_unique<Text>(look, std::u16string(),
                                                Font(12), Tone::kSecondary));
    note_->SetMultiLine(true);
    note_->SetLineHeight(16);
    note_->SetMaximumWidth(width - kRowSide - 8);
    ask_ = AddChildView(std::make_unique<views::BoxLayoutView>());
    ask_->SetBetweenChildSpacing(8);
    ask_->SetInsideBorderInsets(gfx::Insets::TLBR(2, 0, 2, 0));
    ask_->AddChildView(std::make_unique<PlainButton>(
        look, Tr(u"Reprendre"), /*filled=*/true,
        Call(&RowDelegate::OnTakeOver)));
    ask_->AddChildView(std::make_unique<PlainButton>(
        look, Tr(u"Annuler"), /*filled=*/false,
        Call(&RowDelegate::OnDismiss)));
    Update();
  }

  const Command& command() const { return *command_; }
  KeysButton* keys() { return keys_; }

  // Waiting for keys.
  void SetRecording(bool recording) {
    recording_ = recording;
    Update();
  }
  // `message` under the name (empty: none); `ask`: with "Reprendre" and
  // "Annuler".
  void SetMessage(std::u16string message, bool ask) {
    message_ = std::move(message);
    asking_ = ask;
    Update();
  }

  // As the shortcuts are now.
  void Update() {
    const ShortcutMap& map = ShortcutService::Get().map();
    const std::vector<Shortcut>& all = map.For(command_->id);
    changed_ = map.IsChanged(command_->id);
    const std::u16string label = shortcuts::ShortcutLabel(command_->id);
    keys_->Set(label, recording_);
    reset_->SetShown(changed_ && !recording_ && !asking_);
    UpdateRemove();

    std::u16string note = message_;
    if (note.empty() && recording_) {
      note = Tr(u"Échap pour annuler, ⌫ pour retirer le raccourci.");
    } else if (note.empty() && all.size() > 1) {
      std::vector<std::u16string> others;
      for (size_t i = 1; i < all.size(); ++i) {
        others.push_back(shortcuts::ShortcutText(
            all[i], shortcuts::CurrentKeyboardLayout()));
      }
      note = Tr(u"Aussi : $1", {base::JoinString(others, u", ")});
    }
    note_->SetText(note);
    note_->SetVisible(!note.empty());
    ask_->SetVisible(asking_);

    // "Nouvel onglet, ⌘T, modifié".
    std::vector<std::u16string> name = {command_->Title(),
                                        label.empty() ? Tr(u"Aucun raccourci")
                                                      : label};
    if (changed_) {
      name.push_back(Tr(u"modifié"));
    }
    keys_->GetViewAccessibility().SetName(base::JoinString(name, u", "));
    PreferredSizeChanged();
    SchedulePaint();
  }

  // Whether the page lists it, and `query` finds it.
  bool Matches(const std::u16string& query) const {
    if (command_->unlisted && !changed_) {
      return false;
    }
    if (query.empty()) {
      return true;
    }
    auto has = [&query](const std::u16string& text) {
      return base::i18n::StringSearchIgnoringCaseAndAccents(query, text,
                                                            nullptr, nullptr);
    };
    if (has(command_->Title())) {
      return true;
    }
    const std::vector<Shortcut>& all =
        ShortcutService::Get().map().For(command_->id);
    return std::ranges::any_of(all, [&](const Shortcut& shortcut) {
      // "⌘T": the symbols as they are written.
      return base::ToUpperASCII(
                 shortcuts::ShortcutText(shortcut,
                                         shortcuts::CurrentKeyboardLayout()))
                 .find(base::ToUpperASCII(query)) != std::u16string::npos;
    });
  }

  // views::View:
  void OnPaint(gfx::Canvas* canvas) override {
    CardLine::OnPaint(canvas);
    if (changed_) {
      // The user's: a dot in the accent before the name.
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(look().accent);
      canvas->DrawCircle(gfx::PointF(7, 8 + kControlHeight / 2.0f), 2.5f,
                         flags);
    }
  }
  void OnMouseEntered(const ui::MouseEvent& event) override { UpdateRemove(); }
  void OnMouseExited(const ui::MouseEvent& event) override { UpdateRemove(); }

 private:
  // The delegate's method, with this row (its own buttons call it).
  base::RepeatingClosure Call(void (RowDelegate::*method)(Row*)) {
    return base::BindRepeating(method, delegate_, base::Unretained(this));
  }

  // × on the row under the mouse only: one on each would be a lot.
  void UpdateRemove() {
    remove_->SetShown(IsMouseHovered() && !recording_ && !asking_ &&
                      !shortcuts::ShortcutLabel(command_->id).empty());
  }

  const raw_ptr<const Command> command_;
  const base::WeakPtr<RowDelegate> delegate_;
  raw_ptr<SmallButton> reset_ = nullptr;
  raw_ptr<KeysButton> keys_ = nullptr;
  raw_ptr<SmallButton> remove_ = nullptr;
  raw_ptr<Text> note_ = nullptr;
  raw_ptr<views::BoxLayoutView> ask_ = nullptr;
  std::u16string message_;
  bool recording_ = false;
  bool asking_ = false;
  bool changed_ = false;
};

BEGIN_METADATA(Row)
END_METADATA

// "Aller au Space 1 à 9   ⌃1 … ⌃9": a series, folded until clicked.
class SeriesButton : public views::Button {
  METADATA_HEADER(SeriesButton, views::Button)

 public:
  SeriesButton(const ShortcutsLook* look, std::u16string title,
               PressedCallback pressed)
      : views::Button(std::move(pressed)),
        look_(look),
        title_(std::move(title)) {
    SetInstallFocusRingOnFocus(false);
    SetPreferredSize(gfx::Size(0, 40));
    GetViewAccessibility().SetName(title_);
    GetViewAccessibility().SetIsCollapsed();
  }

  void Set(std::u16string range, bool changed, bool open) {
    range_ = std::move(range);
    changed_ = changed;
    open_ = open;
    if (open) {
      GetViewAccessibility().SetIsExpanded();
    } else {
      GetViewAccessibility().SetIsCollapsed();
    }
    SchedulePaint();
  }
  bool open() const { return open_; }
  void SetFirst(bool first) {
    first_ = first;
    SchedulePaint();
  }

  // views::Button:
  void PaintButtonContents(gfx::Canvas* canvas) override {
    if (!first_) {
      canvas->FillRect(
          gfx::Rect(kRowSide, 0, width() - 2 * kRowSide, 1), look_->hair);
    }
    if (changed_) {
      cc::PaintFlags flags;
      flags.setAntiAlias(true);
      flags.setColor(look_->accent);
      canvas->DrawCircle(gfx::PointF(7, height() / 2.0f), 2.5f, flags);
    }
    // The chevron, under the other rows' ×.
    const gfx::PointF center(width() - 8 - kIconButton / 2.0f,
                             height() / 2.0f);
    {
      gfx::ScopedCanvas scoped(canvas);
      canvas->Translate(gfx::ToRoundedVector2d(center.OffsetFromOrigin()));
      if (open_) {
        canvas->sk_canvas()->rotate(90);
      }
      PaintIcon(canvas, Icon::kChevron, gfx::RectF(-6, -6, 12, 12),
                GetState() == STATE_NORMAL && !HasFocus() ? look_->tertiary
                                                          : look_->text);
    }
    const int right = width() - 8 - kIconButton - 8;
    const int range_width = gfx::GetStringWidth(range_, Font(13));
    canvas->DrawStringRect(
        range_, Font(13), look_->secondary,
        gfx::Rect(right - range_width, 0, range_width, height()));
    canvas->DrawStringRect(
        title_, Font(13), look_->text,
        gfx::Rect(kRowSide, 0, right - range_width - 8 - kRowSide, height()));
  }

  void OnFocus() override {
    views::Button::OnFocus();
    SchedulePaint();
  }
  void OnBlur() override {
    views::Button::OnBlur();
    SchedulePaint();
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  const std::u16string title_;
  std::u16string range_;
  bool changed_ = false;
  bool open_ = false;
  bool first_ = false;
};

BEGIN_METADATA(SeriesButton)
END_METADATA

// The rounded card around a group's rows.
class RowsCard : public views::BoxLayoutView {
  METADATA_HEADER(RowsCard, views::BoxLayoutView)

 public:
  explicit RowsCard(const ShortcutsLook* look) : look_(look) {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(look_->card);
    canvas->DrawRoundRect(bounds, kCardRadius, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(look_->card_ring);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, kCardRadius - 0.5f, flags);
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
};

BEGIN_METADATA(RowsCard)
END_METADATA

// The search field: the others' of Réglages de Bro, a lens before it.
class SearchBox : public views::View {
  METADATA_HEADER(SearchBox, views::View)

 public:
  SearchBox(const ShortcutsLook* look, views::TextfieldController* controller)
      : look_(look) {
    SetLayoutManager(std::make_unique<views::FillLayout>());
    SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(0, 28, 0, 8)));
    field_ = AddChildView(std::make_unique<views::Textfield>());
    field_->SetBorder(nullptr);
    field_->SetBackgroundEnabled(false);
    field_->SetFontList(Font(13));
    field_->SetPlaceholderText(Tr(u"Rechercher un raccourci"));
    field_->GetViewAccessibility().SetName(Tr(u"Rechercher un raccourci"));
    field_->set_controller(controller);
  }

  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override {
    return gfx::Size(200, 28);
  }

  void OnPaint(gfx::Canvas* canvas) override {
    gfx::RectF bounds(GetLocalBounds());
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(look_->field);
    canvas->DrawRoundRect(bounds, kControlRadius, flags);
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1);
    flags.setColor(look_->field_ring);
    bounds.Inset(0.5f);
    canvas->DrawRoundRect(bounds, kControlRadius - 0.5f, flags);
    PaintIcon(canvas, Icon::kSearch,
              gfx::RectF(8, (height() - 14) / 2.0f, 14, 14), look_->tertiary);
  }

 private:
  const raw_ptr<const ShortcutsLook> look_;
  raw_ptr<views::Textfield> field_ = nullptr;
};

BEGIN_METADATA(SearchBox)
END_METADATA

class PaneView : public views::BoxLayoutView,
                 public views::TextfieldController,
                 public RowDelegate {
  METADATA_HEADER(PaneView, views::BoxLayoutView)

 public:
  PaneView(base::RepeatingCallback<PrefService*()> prefs,
           base::RepeatingCallback<ShortcutsLook()> look,
           int width)
      : prefs_(std::move(prefs)),
        get_look_(std::move(look)),
        look_(get_look_.Run()) {
    SetOrientation(views::BoxLayout::Orientation::kVertical);
    SetBetweenChildSpacing(24);
    SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);

    auto* top = AddChildView(std::make_unique<views::BoxLayoutView>());
    top->SetBetweenChildSpacing(8);
    top->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    auto* search = top->AddChildView(std::make_unique<SearchBox>(&look_, this));
    top->SetFlexForView(search, 1);
    reset_all_ = top->AddChildView(std::make_unique<PlainButton>(
        &look_, Tr(u"Tout remettre"), /*filled=*/false,
        base::BindRepeating(&PaneView::OnResetAll, base::Unretained(this))));
    reset_all_->SetTooltipText(Tr(u"Remettre tous les raccourcis d’origine"));

    for (shortcuts::Group group : shortcuts::kGroups) {
      AddGroup(group, width);
    }
    nothing_ = AddChildView(std::make_unique<Text>(
        &look_, Tr(u"Aucun raccourci trouvé."), Font(13), Tone::kSecondary));
    auto* foot = AddChildView(std::make_unique<Text>(
        &look_,
        Tr(u"Un point de couleur marque les raccourcis que vous avez changés. "
           u"Les raccourcis des extensions passent avant ceux de Bro."),
        Font(12), Tone::kSecondary));
    foot->SetMultiLine(true);
    foot->SetLineHeight(16);
    foot->SetMaximumWidth(width - 4);
    foot->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(0, 2, 0, 2)));

    changed_ = ShortcutService::Get().RegisterOnChanged(base::BindRepeating(
        &PaneView::OnShortcutsChanged, base::Unretained(this)));
    UpdateRows();
  }

  ~PaneView() override {
    recorder_.reset();
    changed_ = {};
    ShortcutService::Get().SetRecording(false);
  }

  void RefreshLook() {
    look_ = get_look_.Run();
    Recolor(this);
  }

  base::WeakPtr<PaneView> GetWeakPtr() { return weak_factory_.GetWeakPtr(); }

  // views::TextfieldController:
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override {
    query_ = std::u16string(
        base::TrimWhitespace(new_contents, base::TRIM_ALL));
    Filter();
  }

  // RowDelegate:
  void OnRecord(Row* row) override {
    // Clicked again: as it was.
    const bool again = recorder_ && row == active_;
    Close();
    if (again || !GetWidget()) {
      return;
    }
    row->keys()->RequestFocus();
    active_ = row;
    row->SetRecording(true);
    recorder_ = KeyRecorder::Start(
        GetWidget(), base::BindRepeating(&PaneView::OnKeys,
                                         weak_factory_.GetWeakPtr()));
    ShortcutService::Get().SetRecording(true);
  }

  void OnLeft(Row* row) override {
    if (recorder_ && row == active_) {
      Close();
    }
  }

  void OnRemove(Row* row) override {
    Close();
    ShortcutMap map = ShortcutService::Get().map();
    map.Remove(row->command().id);
    Save(std::move(map));
  }

  void OnReset(Row* row) override {
    Close();
    ShortcutMap map = ShortcutService::Get().map();
    if (const std::optional<int> owner =
            map.ResetConflict(row->command().id)) {
      active_ = row;
      pending_ = std::nullopt;
      const Command* own = shortcuts::FindCommand(*owner);
      row->SetMessage(Tr(u"Son raccourci sert maintenant à « $1 ».",
                         {own->Title()}),
                      /*ask=*/true);
      return;
    }
    map.Reset(row->command().id);
    Save(std::move(map));
  }

  void OnTakeOver(Row* row) override {
    ShortcutMap map = ShortcutService::Get().map();
    if (pending_) {
      map.Set(row->command().id, pending_->front(), *pending_);
    } else {
      map.Reset(row->command().id);
    }
    Close();
    Save(std::move(map));
  }

  void OnDismiss(Row* row) override { Close(); }

 private:
  // The commands "1" to "9" of a series, under one line.
  struct Series {
    raw_ptr<SeriesButton> button;
    std::vector<raw_ptr<Row>> rows;
  };
  struct GroupViews {
    raw_ptr<views::View> view;
    // In order: a row, or the series whose line comes here.
    struct Line {
      raw_ptr<Row> row = nullptr;
      std::optional<size_t> series;
    };
    std::vector<Line> lines;
  };

  void AddGroup(shortcuts::Group group, int width) {
    auto* view = AddChildView(std::make_unique<views::BoxLayoutView>());
    view->SetOrientation(views::BoxLayout::Orientation::kVertical);
    view->SetBetweenChildSpacing(8);
    view->SetCrossAxisAlignment(
        views::BoxLayout::CrossAxisAlignment::kStretch);
    auto* header = view->AddChildView(std::make_unique<Text>(
        &look_, shortcuts::GroupTitle(group),
        Font(13, gfx::Font::Weight::SEMIBOLD), Tone::kText));
    header->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 2)));
    auto* card = view->AddChildView(std::make_unique<RowsCard>(&look_));
    GroupViews& lines = groups_.emplace_back();
    lines.view = view;
    for (const Command& command : shortcuts::Commands()) {
      if (command.group != group) {
        continue;
      }
      if (command.number == 1) {
        int last = 1;
        for (const Command& other : shortcuts::Commands()) {
          if (other.title == command.title) {
            last = std::max(last, other.number);
          }
        }
        const size_t index = series_.size();
        Series& series = series_.emplace_back();
        series.button = card->AddChildView(std::make_unique<SeriesButton>(
            &look_,
            Tr(command.title, {Tr(u"1 à $1", {base::NumberToString16(last)})}),
            base::BindRepeating(&PaneView::OnSeries, base::Unretained(this),
                                index)));
        lines.lines.push_back({.series = index});
      }
      Row* row = card->AddChildView(
          std::make_unique<Row>(
          &look_, &command, width, weak_factory_.GetWeakPtr()));
      rows_.push_back(row);
      if (command.number > 0) {
        series_.back().rows.push_back(row);
      } else {
        lines.lines.push_back({.row = row});
      }
    }
  }

  void OnSeries(size_t index) {
    SeriesButton* button = series_[index].button;
    open_series_ = button->open() ? std::nullopt : std::optional(index);
    Close();
    UpdateRows();
  }

  void OnResetAll() {
    Close();
    ShortcutMap map = ShortcutService::Get().map();
    map.ResetAll();
    Save(std::move(map));
  }

  void OnKeys(const shortcuts::KeyPress& press) {
    Row* row = active_;
    if (!row || !recorder_) {
      return;
    }
    const std::vector<Shortcut> keys =
        shortcuts::Candidates(press, shortcuts::CurrentKeyboardLayout());
    if (keys.empty()) {
      return;
    }
    if (press.modifiers == shortcuts::kNoModifier) {
      if (keys.front().key == "escape") {
        Close();
        return;
      }
      if (keys.front().key == "backspace" || keys.front().key == "delete") {
        OnRemove(row);
        return;
      }
    }
    const std::u16string text = shortcuts::ShortcutText(
        keys.front(), shortcuts::CurrentKeyboardLayout());
    for (const Shortcut& one : keys) {
      const shortcuts::Check check = shortcuts::CheckShortcut(one);
      if (check.problem == shortcuts::Problem::kReserved) {
        row->SetMessage(Tr(u"$1 est réservé : $2. Essayez d’autres touches.",
                           {text, check.use}),
                        /*ask=*/false);
        return;
      }
    }
    if (shortcuts::CheckShortcut(keys.front()).problem ==
        shortcuts::Problem::kNeedsModifier) {
      row->SetMessage(Tr(u"Ajoutez ⌘, ⌃ ou ⌥ : seule, cette touche sert à "
                         u"écrire."),
                      /*ask=*/false);
      return;
    }
    if (IsAnExtensions(keys)) {
      row->SetMessage(Tr(u"$1 sert à une extension, qui passe avant Bro. "
                         u"Essayez d’autres touches.",
                         {text}),
                      /*ask=*/false);
      return;
    }
    ShortcutMap map = ShortcutService::Get().map();
    const int command = row->command().id;
    if (const auto found = map.Find(keys, command)) {
      StopRecording();
      pending_ = keys;
      row->SetRecording(false);
      row->SetMessage(
          Tr(u"$1 sert déjà à « $2 ».",
             {text, shortcuts::FindCommand(found->command)->Title()}),
          /*ask=*/true);
      return;
    }
    const std::vector<Shortcut>& now = map.For(command);
    const bool same = !now.empty() && now.front() == keys.front();
    Close();
    if (!same) {
      map.Set(command, keys.front(), keys);
      Save(std::move(map));
    }
  }

  // An extension's shortcuts come before everything (Chromium's
  // prePerformKeyEquivalent): ours would never run.
  bool IsAnExtensions(const std::vector<Shortcut>& keys) const {
    PrefService* prefs = prefs_.Run();
    if (!prefs || !prefs->FindPreference(prefs::kExtensionCommands)) {
      return false;
    }
    for (const auto [name, command] :
         prefs->GetDict(prefs::kExtensionCommands)) {
      const std::optional<Shortcut> theirs =
          shortcuts::ParseExtensionShortcut(name);
      if (theirs && std::ranges::find(keys, *theirs) != keys.end()) {
        return true;
      }
    }
    return false;
  }

  void StopRecording() {
    recorder_.reset();
    ShortcutService::Get().SetRecording(false);
  }

  // No keys awaited, no question asked.
  void Close() {
    StopRecording();
    pending_ = std::nullopt;
    if (Row* row = std::exchange(active_, nullptr)) {
      row->SetRecording(false);
      row->SetMessage(std::u16string(), /*ask=*/false);
    }
  }

  void Save(ShortcutMap map) {
    if (PrefService* prefs = prefs_.Run()) {
      ShortcutService::Get().Change(prefs, std::move(map));
    }
  }

  void OnShortcutsChanged() {
    // Recording starts and ends this way too: the rows are right already.
    if (!ShortcutService::Get().recording()) {
      UpdateRows();
    }
  }

  void UpdateRows() {
    for (Row* row : rows_) {
      row->Update();
    }
    const ShortcutMap& map = ShortcutService::Get().map();
    for (size_t i = 0; i < series_.size(); ++i) {
      const Series& series = series_[i];
      const int first = series.rows.front()->command().id;
      const int last = series.rows.back()->command().id;
      const bool changed = std::ranges::any_of(
          series.rows,
          [&map](Row* row) { return map.IsChanged(row->command().id); });
      series.button->Set(
          changed ? Tr(u"Modifiés")
                  : base::StrCat({shortcuts::ShortcutLabel(first), u" … ",
                                  shortcuts::ShortcutLabel(last)}),
          changed, open_series_ == i);
    }
    reset_all_->SetVisible(map.HasChanges());
    Filter();
  }

  // Shows what `query_` finds; without one, the series folded.
  void Filter() {
    bool any = false;
    for (const GroupViews& group : groups_) {
      bool first = true;
      for (const GroupViews::Line& line : group.lines) {
        if (line.row) {
          ShowRow(line.row, line.row->Matches(query_), first);
          continue;
        }
        const Series& series = series_[*line.series];
        series.button->SetVisible(query_.empty());
        if (query_.empty()) {
          series.button->SetFirst(first);
          first = false;
        }
        for (Row* row : series.rows) {
          ShowRow(row,
                  query_.empty() ? open_series_ == line.series
                                 : row->Matches(query_),
                  first);
        }
      }
      group.view->SetVisible(!first);
      any = any || !first;
    }
    nothing_->SetVisible(!any);
    PreferredSizeChanged();
  }

  void ShowRow(Row* row, bool show, bool& first) {
    row->SetVisible(show || row == active_);
    if (row->GetVisible()) {
      row->SetFirst(first);
      first = false;
    }
  }

  static void Recolor(views::View* view) {
    if (auto* text = views::AsViewClass<Text>(view)) {
      text->Recolor();
    }
    view->SchedulePaint();
    for (views::View* child : view->children()) {
      Recolor(child);
    }
  }

  const base::RepeatingCallback<PrefService*()> prefs_;
  const base::RepeatingCallback<ShortcutsLook()> get_look_;
  ShortcutsLook look_;
  raw_ptr<PlainButton> reset_all_ = nullptr;
  raw_ptr<Text> nothing_ = nullptr;
  std::vector<GroupViews> groups_;
  std::vector<Series> series_;
  std::vector<raw_ptr<Row>> rows_;
  std::optional<size_t> open_series_;
  std::u16string query_;
  // The row waiting for keys (`recorder_`) or for an answer; what it would
  // take (std::nullopt: the shortcuts it came with).
  raw_ptr<Row> active_ = nullptr;
  std::optional<std::vector<Shortcut>> pending_;
  std::unique_ptr<KeyRecorder> recorder_;
  base::CallbackListSubscription changed_;
  base::WeakPtrFactory<PaneView> weak_factory_{this};
};

BEGIN_METADATA(PaneView)
END_METADATA

}  // namespace

ShortcutsPane MakeShortcutsPane(
    base::RepeatingCallback<PrefService*()> prefs,
    base::RepeatingCallback<ShortcutsLook()> look,
    int width) {
  auto pane =
      std::make_unique<PaneView>(std::move(prefs), std::move(look), width);
  base::RepeatingClosure refresh =
      base::BindRepeating(&PaneView::RefreshLook, pane->GetWeakPtr());
  return {std::move(pane), std::move(refresh)};
}

}  // namespace bro
