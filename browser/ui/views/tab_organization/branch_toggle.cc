// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/views/tab_organization/branch_toggle.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "base/memory/stack_allocated.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/grit/generated_resources.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/border.h"
#include "ui/views/layout/proposed_layout.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/ui/views/tab_organization/chat_mark.h"
#include "uw/browser/ui/views/tab_organization/kept_mark.h"
#include "uw/browser/ui/views/tab_organization/key_hint.h"
#include "uw/browser/ui/views/tab_organization/split_mark.h"
#include "uw/browser/ui/views/tab_organization/tint_style.h"

namespace uw {
namespace {

constexpr int kIconSize = 16;
constexpr int kPadding = 2;
constexpr int kCountGap = 6;
constexpr SkAlpha kChevronAlpha = 0xBF;
constexpr SkAlpha kCountAlpha = 0x8C;

SkColor TextColor(const views::View* view) {
  return view->GetColorProvider()->GetColor(
      kColorTabForegroundInactiveFrameActive);
}

// What AddBranchControls() added to a row.
struct RowControls {
  STACK_ALLOCATED();

 public:
  BranchToggle* toggle = nullptr;
  HiddenCount* count = nullptr;
  ChatMark* mark = nullptr;
  KeptMark* kept = nullptr;
  SplitMark* split = nullptr;
  KeyHint* hint = nullptr;
};

// Sets `found` to `view` if that is what it is. Nothing derives from a row's
// controls, so this skips ChildOfClass()'s walk up from the class of `view`.
template <typename T>
void Take(views::View* view, T*& found) {
  if (view->GetClassMetaData() == T::MetaData()) {
    found = static_cast<T*>(view);
  }
}

// Every row looks for its controls each time it is laid out, so it finds them
// in one pass.
RowControls ControlsOf(views::View* row) {
  RowControls found;
  for (views::View* child : row->children()) {
    Take(child, found.toggle);
    Take(child, found.count);
    Take(child, found.mark);
    Take(child, found.kept);
    Take(child, found.split);
    Take(child, found.hint);
  }
  return found;
}

}  // namespace

BranchToggle::BranchToggle(tabs::TabHandle tab)
    : ImageButton(
          base::BindRepeating(&BranchToggle::Toggle, base::Unretained(this))),
      tab_(tab) {
  SetBorder(views::CreateEmptyBorder(gfx::Insets(kPadding)));
  SetImageHorizontalAlignment(ALIGN_CENTER);
  SetImageVerticalAlignment(ALIGN_MIDDLE);
  SetVisible(false);
}

BranchToggle::~BranchToggle() = default;

void BranchToggle::AddedToWidget() {
  ImageButton::AddedToWidget();
  if (TabOrganizationController* controller = Controller()) {
    changed_ = controller->Observe(
        base::BindRepeating(&BranchToggle::Refresh, base::Unretained(this)));
  }
  Refresh();
}

void BranchToggle::RemovedFromWidget() {
  changed_ = {};
  ImageButton::RemovedFromWidget();
}

void BranchToggle::OnThemeChanged() {
  ImageButton::OnThemeChanged();
  UpdateImage();
}

TabOrganizationController* BranchToggle::Controller() const {
  return ControllerOf(tab_.Get());
}

void BranchToggle::Refresh() {
  const TabOrganizationController* controller = Controller();
  const std::optional<PageId> id =
      controller ? controller->IdFor(tab_.Get()) : std::nullopt;
  const int descendants =
      id ? static_cast<int>(controller->tree().BranchOf(*id).size()) - 1 : 0;
  const bool collapsed = id && controller->IsCollapsed(*id);
  if (descendants == descendants_ && collapsed == collapsed_) {
    return;
  }
  descendants_ = descendants;
  collapsed_ = collapsed;
  const std::u16string action = l10n_util::GetStringUTF16(
      collapsed_ ? IDS_UW_EXPAND_BRANCH : IDS_UW_COLLAPSE_BRANCH);
  SetTooltipText(action);
  GetViewAccessibility().SetName(action);
  if (GetColorProvider()) {
    UpdateImage();
  }
  if (HiddenCount* count = ChildOfClass<HiddenCount>(parent())) {
    count->SetCount(descendants_);
  }
  parent()->InvalidateLayout();
}

void BranchToggle::UpdateImage() {
  const gfx::VectorIcon& chevron =
      collapsed_ ? vector_icons::kKeyboardArrowRightFlippableIcon
                 : vector_icons::kKeyboardArrowDownIcon;
  const SkColor color = TextColor(this);
  SetImageModel(STATE_NORMAL,
                ui::ImageModel::FromVectorIcon(
                    chevron, SkColorSetA(color, kChevronAlpha), kIconSize));
  const ui::ImageModel hot =
      ui::ImageModel::FromVectorIcon(chevron, color, kIconSize);
  SetImageModel(STATE_HOVERED, hot);
  SetImageModel(STATE_PRESSED, hot);
}

void BranchToggle::Toggle() {
  TabOrganizationController* controller = Controller();
  const std::optional<PageId> id =
      controller ? controller->IdFor(tab_.Get()) : std::nullopt;
  if (id) {
    controller->ToggleBranches({*id});
  }
}

BEGIN_METADATA(BranchToggle)
END_METADATA

HiddenCount::HiddenCount() {
  SetFontList(font_list().DeriveWithSizeDelta(-2));
  SetSubpixelRenderingEnabled(false);
  SetAutoColorReadabilityEnabled(false);
  SetVisible(false);
}

HiddenCount::~HiddenCount() = default;

void HiddenCount::SetCount(int count) {
  SetText(base::NumberToString16(count));
  const std::u16string hint =
      l10n_util::GetPluralStringFUTF16(IDS_UW_HIDDEN_TABS, count);
  SetTooltipText(hint);
  GetViewAccessibility().SetName(hint);
}

void HiddenCount::SetWarning(bool warning) {
  if (warning == warning_) {
    return;
  }
  warning_ = warning;
  SetFontList(font_list().DeriveWithWeight(
      warning_ ? gfx::Font::Weight::SEMIBOLD : gfx::Font::Weight::NORMAL));
  if (GetWidget()) {
    OnThemeChanged();
  }
}

void HiddenCount::OnThemeChanged() {
  Label::OnThemeChanged();
  SetEnabledColor(warning_ ? CloseHintColor(this)
                           : SkColorSetA(TextColor(this), kCountAlpha));
}

BEGIN_METADATA(HiddenCount)
END_METADATA

void AddBranchControls(views::View* row,
                       tabs::TabHandle tab,
                       views::Button* close,
                       base::RepeatingClosure update_colors) {
  row->AddChildView(std::make_unique<HiddenCount>());
  row->AddChildView(std::make_unique<BranchToggle>(tab));
  row->AddChildView(std::make_unique<ChatMark>(tab));
  row->AddChildView(std::make_unique<KeptMark>(tab));
  row->AddChildView(std::make_unique<SplitMark>(tab));
  // Last, so its tint covers the row.
  row->AddChildView(
      std::make_unique<KeyHint>(tab, close, std::move(update_colors)));
}

void LayOutBranchControls(views::View* icon,
                          views::View* title,
                          bool hovered,
                          views::ProposedLayout& layout) {
  const RowControls controls = ControlsOf(icon->parent());
  if (!controls.toggle || !controls.count || !controls.mark || !controls.kept ||
      !controls.split || !controls.hint) {
    return;
  }
  views::ChildLayout* icon_layout = layout.GetLayoutFor(icon);
  views::ChildLayout* title_layout = layout.GetLayoutFor(title);
  const bool titled = icon_layout && icon_layout->visible && title_layout &&
                      title_layout->visible;
  const bool branch = titled && controls.toggle->descendants() > 0;

  gfx::Rect toggle_bounds;
  const bool show_toggle = branch && hovered;
  if (show_toggle) {
    toggle_bounds.set_size(controls.toggle->GetPreferredSize());
    toggle_bounds.set_origin(icon_layout->bounds.CenterPoint() -
                             toggle_bounds.CenterPoint().OffsetFromOrigin());
    icon_layout->visible = false;
  }

  // Gives `view` the end of the title's room, and `gap` before it. A hidden
  // view needs no bounds, and measuring it takes time.
  const auto end_of_title = [&](const views::View* view, bool show, int gap) {
    gfx::Rect bounds;
    if (show) {
      gfx::Rect& text = title_layout->bounds;
      bounds.set_size(view->GetPreferredSize());
      bounds.set_origin({text.right() - bounds.width(),
                         text.CenterPoint().y() - bounds.height() / 2});
      text.set_width(std::max(0, text.width() - bounds.width() - gap));
    }
    return bounds;
  };

  // A kept tab's anchor ends its row. Before it come the split icon of a
  // side-by-side pair's top row, a chat's state, and the hidden count.
  const bool show_kept = titled && controls.kept->kept();
  const gfx::Rect kept_bounds = end_of_title(controls.kept, show_kept, 0);
  const bool show_split = titled && controls.split->ShownOnRow(hovered);
  const gfx::Rect split_bounds = end_of_title(controls.split, show_split, 0);
  const bool show_mark = titled && controls.mark->shown();
  const gfx::Rect mark_bounds =
      end_of_title(controls.mark, show_mark, kCountGap);
  const bool show_count = branch && controls.toggle->collapsed();
  const gfx::Rect count_bounds =
      end_of_title(controls.count, show_count, kCountGap);

  // Appending can move the layouts that `icon_layout` and `title_layout`
  // point to, so it comes last.
  layout.child_layouts.insert(
      layout.child_layouts.end(),
      {{controls.toggle, show_toggle, toggle_bounds},
       {controls.count, show_count, count_bounds},
       {controls.mark, show_mark, mark_bounds},
       {controls.kept, show_kept, kept_bounds},
       {controls.split, show_split, split_bounds},
       {controls.hint, true, gfx::Rect(layout.host_size)}});
}

}  // namespace uw
