// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_import.h"

#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/constrained_window/constrained_window_views.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "ui/base/interaction/element_identifier.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/simple_combobox_model.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/widget/widget.h"

namespace personal::migration {
namespace {
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kSourcePicker);
DEFINE_LOCAL_ELEMENT_IDENTIFIER_VALUE(kImportOption);
using Owner = base::WeakPtr<BrowserWindowInterface>;
using Items = std::vector<ui::SimpleComboboxModel::Item>;

bool Alive(const Owner& owner) {
  return owner && !owner->IsDeleteScheduled() && owner->GetWindow() &&
         owner->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         owner->GetProfile()->IsRegularProfile() &&
         !owner->GetProfile()->ShutdownStarted();
}

bool Active(const Owner& owner) {
  return Alive(owner) && owner->GetWindow()->IsVisible();
}

// Async results belong only to the originating window. A Space switch,
// another dialog or a drag can briefly make it unavailable. Never bring that
// window forward or send the preview to a different profile.
void Present(Owner owner, std::unique_ptr<ui::DialogModel> model) {
  if (!Alive(owner))
    return;
  if (!owner->IsActive() || !Active(owner) || NativeWindowIsBusy(owner.get())) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, base::BindOnce(&Present, owner, std::move(model)),
        base::Seconds(1));
    return;
  }
  gfx::NativeWindow window = owner->GetWindow()->GetNativeWindow();
  auto* parent = views::Widget::GetWidgetForNativeWindow(window);
  if (!parent || parent->IsClosed())
    return;
  auto host = views::BubbleDialogModelHost::CreateModal(
      std::move(model), ui::mojom::ModalType::kWindow);
  host->set_fixed_width(440);
  // The browser host positions the dialog relative to this window and
  // tracks moves. A bare widget can straddle the desktop origin on Windows.
  constrained_window::CreateBrowserModalDialogViews(std::move(host), window)
      ->Show();
}

class Prompt {
 public:
  Prompt(std::u16string title, std::u16string detail, std::u16string action)
      : action_(std::move(action)) {
    builder_.SetTitle(std::move(title))
        .AddParagraph(ui::DialogModelLabel(detail));
  }

  void Pick(Items items, std::u16string name) {
    builder_.AddCombobox(
        kSourcePicker, std::move(name),
        std::make_unique<ui::SimpleComboboxModel>(std::move(items)));
  }
  void Option(std::u16string label) {
    builder_.AddCheckbox(kImportOption, ui::DialogModelLabel(label));
  }
  ui::DialogModel* model() { return builder_.model(); }
  void Show(const Owner& owner, base::OnceClosure accept = {}) {
    if (accept)
      builder_.AddCancelButton(base::DoNothing());
    else
      accept = base::DoNothing();
    builder_.AddOkButton(
        std::move(accept),
        ui::DialogModel::Button::Params().SetLabel(std::move(action_)));
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&Present, owner, builder_.Build()));
  }

 private:
  std::u16string action_;
  ui::DialogModel::Builder builder_;
};

void Finished(Owner owner, std::string id) {
  if (id.empty()) {
    Prompt(u"Import failed",
           u"No Spaces were added. Your original browser is unchanged.", u"OK")
        .Show(owner);
    return;
  }
  Prompt(u"Your Spaces are ready",
         u"Find them at the bottom of the sidebar. Sign in again on each site.",
         u"Open first Space")
      .Show(owner,
            base::BindOnce(
                [](Owner owner, std::string id) {
                  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                      FROM_HERE, base::BindOnce(
                                     [](Owner owner, std::string id) {
                                       if (Active(owner))
                                         WorkspaceController::Get().Select(id);
                                     },
                                     owner, std::move(id)));
                },
                owner, std::move(id)));
}

void Review(Owner owner, Plan plan) {
  if (!plan.error.empty() || plan.spaces.empty()) {
    Prompt(u"Couldn’t prepare this import",
           plan.error.empty() ? u"No Spaces found."
                              : base::UTF8ToUTF16(plan.error),
           u"OK")
        .Show(owner);
    return;
  }
  size_t links = 0;
  bool github = false;
  for (const auto& space : plan.spaces) {
    github |= space.had_github_folder;
    for (const auto& node : space.model.snapshot())
      links += node.kind == Node::Kind::kTab;
  }
  auto summary = base::NumberToString16(plan.spaces.size()) + u" Spaces · " +
                 base::NumberToString16(links) + u" saved tabs · " +
                 base::NumberToString16(plan.bookmark_count) + u" bookmarks\n" +
                 base::NumberToString16(plan.history.size()) +
                 u" history URLs · " +
                 base::NumberToString16(plan.settings.size()) +
                 u" preferences · " + base::NumberToString16(plan.skipped) +
                 u" skipped\n\n"
                 u"Creates a new profile. Its Spaces share sign-ins. Tabs "
                 u"become saved links. "
                 u"Passwords, sign-ins, autofill and permissions stay behind. "
                 u"Extensions appear as store links only.";
  for (const auto& warning : plan.warnings)
    summary += u"\n\n" + base::UTF8ToUTF16(warning);
  Prompt review(u"Import " + base::UTF8ToUTF16(plan.name), summary, u"Import");
  if (github)
    review.Option(u"Check open pull requests on GitHub");
  // Only the exact reviewed snapshot can be committed. Closing drops it.
  review.Show(
      owner,
      base::BindOnce(
          [](Owner owner, Plan plan, bool github, ui::DialogModel* model) {
            if (!Active(owner))
              return;
            plan.enable_live_github =
                github &&
                model->GetCheckboxByUniqueId(kImportOption)->is_checked();
            Commit(std::move(plan), base::BindOnce(&Finished, owner));
          },
          owner, std::move(plan), github, base::Unretained(review.model())));
}

void Choose(Owner owner, std::vector<Candidate> candidates) {
  if (candidates.empty()) {
    Prompt(u"No local profiles found",
           u"Open the source browser once, quit it and try again. Only "
           u"standard local profile locations are supported.",
           u"OK")
        .Show(owner);
    return;
  }
  Prompt prompt(u"Choose a profile",
                u"Quit the source browser before previewing. Dandy reads the "
                u"data locally.",
                u"Preview");
  Items items;
  for (const auto& candidate : candidates) {
    auto label = candidate.name + " (" + candidate.directory + ")";
    if (!candidate.space_names.empty())
      label = candidate.space_names + " — " + label;
    items.emplace_back(base::UTF8ToUTF16(label));
  }
  prompt.Pick(std::move(items), u"Browser profile");
  prompt.Option(u"Include history from the last 90 days");
  prompt.Show(
      owner,
      base::BindOnce(
          [](Owner owner, std::vector<Candidate> candidates,
             ui::DialogModel* model) {
            auto index =
                model->GetComboboxByUniqueId(kSourcePicker)->selected_index();
            if (!Active(owner) || index >= candidates.size())
              return;
            base::ThreadPool::PostTaskAndReplyWithResult(
                FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
                base::BindOnce(
                    &Prepare, std::move(candidates[index]),
                    model->GetCheckboxByUniqueId(kImportOption)->is_checked()),
                base::BindOnce(&Review, owner));
          },
          owner, std::move(candidates), base::Unretained(prompt.model())));
}
}  // namespace

void ShowProfilePicker(BrowserWindowInterface* browser, Source source) {
  auto owner = browser->GetWeakPtr();
  if (!Active(owner))
    return;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(&DiscoverLocalProfiles, source),
      base::BindOnce(&Choose, owner));
}

void ShowImport(BrowserWindowInterface* browser) {
  Prompt prompt(
      u"Bring your browser into Dandy",
      u"Review one profile at a time. Dandy leaves the original unchanged.",
      u"Next");
  prompt.Pick({ui::SimpleComboboxModel::Item(u"Google Chrome"),
               ui::SimpleComboboxModel::Item(u"Arc")},
              u"Source browser");
  auto owner = browser->GetWeakPtr();
  prompt.Show(
      owner,
      base::BindOnce(
          [](Owner owner, ui::DialogModel* model) {
            const auto index =
                model->GetComboboxByUniqueId(kSourcePicker)->selected_index();
            if (Active(owner) && index <= 1)
              ShowProfilePicker(owner.get(),
                                index == 0 ? Source::kChrome : Source::kArc);
          },
          owner, base::Unretained(prompt.model())));
}
}  // namespace personal::migration
