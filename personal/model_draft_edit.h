// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_DRAFT_EDIT_H_
#define PERSONAL_MODEL_DRAFT_EDIT_H_

#include "personal/model_draft_mode.h"
#include "third_party/blink/renderer/core/dom/element_traversal.h"
#include "third_party/blink/renderer/core/editing/editing_utilities.h"
#include "third_party/blink/renderer/core/editing/editor.h"
#include "third_party/blink/renderer/core/editing/frame_selection.h"
#include "third_party/blink/renderer/core/editing/selection_template.h"
#include "third_party/blink/renderer/core/events/input_event.h"
#include "third_party/blink/renderer/core/frame/local_frame.h"
#include "third_party/blink/renderer/modules/accessibility/ax_object.h"
#include "third_party/blink/renderer/modules/accessibility/ax_object_cache_impl.h"
#include "ui/accessibility/ax_action_data.h"

namespace blink {

// HTML-AAM ignores aria-readonly on a contenteditable. Assistant drafting
// respects the author's restriction even when the browser permits typing.
inline bool ModelDraftRestricted(const AXObject& object) {
  const Element* editor = object.GetElement();
  return !editor || object.IsAriaAttributeTrue(html_names::kAriaReadonlyAttr) ||
         object.IsAriaAttributeTrue(html_names::kAriaDisabledAttr) ||
         editor->hasAttribute(html_names::kReadonlyAttr) ||
         editor->hasAttribute(html_names::kDisabledAttr);
}

// Empty contenteditables have no text range for Blink to replace. Dandy
// sends one root-bound insertion with a value and no range lists. This
// runs in the renderer, where we can revalidate after synchronous handlers.
inline bool InsertModelDraft(AXObject& object, const ui::AXActionData& data) {
  Document* document = object.GetDocument();
  Element* editor = object.GetElement();
  LocalFrame* frame = document ? document->GetFrame() : nullptr;
  if (!frame || !editor || data.target_node_id != object.AXObjectID() ||
      data.value.size() > 512 ||
      data.value.find_first_of("\r\n\t") != std::string::npos ||
      data.value.find('\0') != std::string::npos) {
    return false;
  }
  auto eligible = [&] {
    if (object.IsDetached() || document->GetFrame() != frame ||
        !editor->isConnected() || &editor->GetDocument() != document) {
      return false;
    }
    object.AXObjectCache().UpdateAXForAllDocuments();
    if (object.IsDetached() || object.GetElement() != editor ||
        object.RoleValue() != ax::mojom::blink::Role::kTextField ||
        object.IsIgnored() || !object.IsVisible() ||
        object.Restriction() != kRestrictionNone || ModelDraftRestricted(object) ||
        !object.HasContentEditableAttributeSet() || !object.IsRichlyEditable() ||
        !IsRootEditableElement(*editor) || !editor->textContent().empty()) {
      return false;
    }
    int budget = 32;
    for (const auto& child : ElementTraversal::DescendantsOf(*editor)) {
      if (--budget < 0 || child.hasAttribute(html_names::kContenteditableAttr) ||
          (!child.HasTagName(html_names::kDivTag) &&
           !child.HasTagName(html_names::kSpanTag) &&
           !child.HasTagName(html_names::kPTag) &&
           !child.HasTagName(html_names::kBrTag))) {
        return false;
      }
    }
    return true;
  };
  auto ready = [&] {
    if (!eligible() || document->FocusedElement() != editor) {
      return false;
    }
    const auto& selection = frame->Selection().GetSelectionInDomTree();
    return selection.IsCaret() &&
           RootEditableElement(*selection.Anchor().AnchorNode()) == editor;
  };
  if (!eligible()) {
    return false;
  }
  editor->Focus();
  if (!ready()) {
    return false;
  }
  const String text = String::FromUtf8(data.value);
  auto* event = InputEvent::CreateBeforeInput(
      InputEvent::InputType::kInsertText, text,
      InputEvent::EventIsComposing::kNotComposing, nullptr);
  if (editor->DispatchEvent(*event) != DispatchEventResult::kNotCanceled ||
      !ready()) {
    return false;
  }
  return frame->GetEditor().InsertTextWithoutSendingTextEvent(text, false,
                                                             nullptr);
}

}  // namespace blink
#endif  // PERSONAL_MODEL_DRAFT_EDIT_H_
