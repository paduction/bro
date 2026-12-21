#ifndef BRO_BROWSER_UI_DOWNLOAD_TOAST_H_
#define BRO_BROWSER_UI_DOWNLOAD_TOAST_H_

#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace bro {

// "Téléchargement terminé" (the handoff "Notification de fin de
// téléchargement", SPEC.md): a card over the downloads button when a download
// of this window ends. The file (its extension in its color, a green check),
// "Téléchargement terminé", its name and size; "Ouvrir" and "Afficher dans le
// Finder"; × to close. A bar at its foot runs out in 6 s, then it closes by
// itself; the pointer over it holds it, and it closes 2.5 s after it leaves.
// A failed download: the same card, "Échec du téléchargement", "Réessayer".
class DownloadToast : public views::View {
  METADATA_HEADER(DownloadToast, views::View)

 public:
  static constexpr int kWidth = 288;
  static constexpr int kRadius = 14;

  struct Content {
    std::u16string name;       // "Billets-Coliseu-Lisboa.pdf"
    std::u16string extension;  // "PDF"
    SkColor file_color = SK_ColorGRAY;
    std::u16string meta;  // "2,4 Mo · Téléchargements"
    bool failed = false;
  };
  struct Callbacks {
    base::RepeatingClosure primary;    // Ouvrir, or Réessayer.
    base::RepeatingClosure secondary;  // Afficher dans le Finder.
    // Closed by the user (×, a button) or by itself (`by_user` false).
    base::RepeatingCallback<void(bool by_user)> closed;
  };

  DownloadToast(Content content, Callbacks callbacks);
  DownloadToast(const DownloadToast&) = delete;
  DownloadToast& operator=(const DownloadToast&) = delete;
  ~DownloadToast() override;

  // Its closing (× or a button); after it the owner removes the card.
  void Close(bool by_user);

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void Layout(PassKey) override;
  void OnPaint(gfx::Canvas* canvas) override;
  void OnMouseEntered(const ui::MouseEvent& event) override;
  void OnMouseExited(const ui::MouseEvent& event) override;
  void OnThemeChanged() override;

 private:
  class ActionButton;

  void Tick();
  // The bar's length (1 to 0).
  float Remaining() const;

  const Content content_;
  Callbacks callbacks_;
  raw_ptr<ActionButton> primary_ = nullptr;
  raw_ptr<ActionButton> secondary_ = nullptr;
  raw_ptr<views::View> close_ = nullptr;
  const base::TimeTicks shown_;
  // The countdown: from `from_` (of the bar) at `start_`, over `span_`.
  base::TimeTicks start_;
  base::TimeDelta span_;
  float from_ = 1;
  bool held_ = false;
  bool closed_ = false;
  base::RepeatingTimer tick_;
};

}  // namespace bro

#endif  // BRO_BROWSER_UI_DOWNLOAD_TOAST_H_
