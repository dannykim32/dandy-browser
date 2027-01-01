// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_page_tools.h"

#include <algorithm>
#include <set>
#include <vector>

#include "base/i18n/case_conversion.h"
#include "base/json/json_writer.h"
#include "base/memory/raw_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "content/public/browser/browser_accessibility_state.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/page.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/scoped_accessibility_mode.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/page_type.h"
#include "personal/model_citation.h"
#include "personal/model_frame_snapshot.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/accessibility/ax_enum_util.h"
#include "ui/accessibility/ax_node.h"
#include "ui/accessibility/ax_role_properties.h"
#include "ui/accessibility/ax_tree.h"

namespace personal {
namespace {
using Role = ax::mojom::Role;
using Node = ui::AXNode;
constexpr int kNodeLimit = kModelPageNodeLimit;
constexpr int kPageSize = 24;
std::string Clip(std::string_view text, size_t bytes) {
  return std::string(base::TruncateUTF8ToByteSize(text, bytes));
}
bool Section(Role r) {
  return r == Role::kHeading || ui::IsLandmark(r) ||
         (ui::IsTableLike(r) && r != Role::kLayoutTable) || r == Role::kForm ||
         r == Role::kRegion || r == Role::kArticle || ui::IsDialog(r);
}
bool CanActivate(const Node& n) {
  return (ui::IsLink(n.GetRole()) || ui::IsButton(n.GetRole())) &&
         n.data().GetRestriction() != ax::mojom::Restriction::kDisabled &&
         !n.HasState(ax::mojom::State::kEditable);
}
// Empty rich textboxes may contain a line break and formatting wrappers.
// Never descend into another editor or treat arbitrary controls as drafts.
bool EmptyDraft(const Node& node, int& budget) {
  for (const Node* child : node.GetAllChildren()) {
    if (--budget < 0 || child->data().IsInvisible() ||
        child->HasState(ax::mojom::State::kProtected) ||
        child->data().IsTextField() ||
        (child->GetRole() != Role::kGenericContainer &&
         child->GetRole() != Role::kParagraph &&
         child->GetRole() != Role::kLineBreak &&
         child->GetRole() != Role::kNone) ||
        !EmptyDraft(*child, budget)) {
      return false;
    }
  }
  return true;
}
bool CanFill(const Node& node) {
  const auto& type =
      node.GetStringAttribute(ax::mojom::StringAttribute::kInputType);
  if (!node.data().IsTextField() ||
      !node.HasState(ax::mojom::State::kEditable) ||
      node.HasState(ax::mojom::State::kProtected) ||
      node.data().GetRestriction() != ax::mojom::Restriction::kNone) {
    return false;
  }
  if (!type.empty()) {
    return type == "text" || type == "search";
  }
  int budget = 32;
  return node.GetRole() == Role::kTextField &&
         node.data().IsNonAtomicTextField() &&
         node.HasState(ax::mojom::State::kRichlyEditable) &&
         node.HasState(ax::mojom::State::kFocusable) &&
         node.GetNameFrom() != ax::mojom::NameFrom::kContents &&
         !node.GetStringAttribute(ax::mojom::StringAttribute::kName).empty() &&
         EmptyDraft(node, budget);
}
std::string Fold(std::string_view s) {
  return base::UTF16ToUTF8(base::i18n::ToLower(base::UTF8ToUTF16(s)));
}
bool Match(std::string_view name, const std::string& query) {
  if (query.empty()) {
    return true;
  }
  auto folded = Fold(name);
  if (folded.contains(query)) {
    return true;
  }
  for (auto alias : {"login", "log in", "sign in", "sign-in", "signin"}) {
    if (alias == query) {
      return folded == "login" || folded == "log in" || folded == "sign in" ||
             folded == "sign-in" || folded == "signin";
    }
  }
  return false;
}
bool PrivateSubtree(const Node& n) {
  return n.HasState(ax::mojom::State::kEditable) || n.data().IsTextField() ||
         n.HasState(ax::mojom::State::kProtected);
}
// A native top-layer dialog can have inert ancestors. On macOS Blink can
// also prune everything outside a focused aria-modal, including its parents.
// Look only for an exposed modal root in this frame. Never unhide surrounding
// content or re-enter an editor. Ambiguous sibling modals require focus.
Node* InspectionRoot(ui::AXTree& tree, const ui::AXTreeUpdate& snapshot) {
  Node* modal = nullptr;
  bool ambiguous = false;
  const auto* focus = tree.GetFromId(snapshot.tree_data.focus_id);
  for (const auto& data : snapshot.nodes) {
    if (!ui::IsDialog(data.role) ||
        !data.GetBoolAttribute(ax::mojom::BoolAttribute::kModal)) {
      continue;
    }
    auto* candidate = tree.GetFromId(data.id);
    if (!candidate || candidate->IsInvisibleOrIgnored()) {
      continue;
    }
    int depth = 0;
    for (auto* p = candidate; p; p = p->GetParent()) {
      if (++depth > 100 || PrivateSubtree(*p)) {
        return nullptr;
      }
    }
    if (!modal || candidate->IsDescendantOf(modal)) {
      modal = candidate;
    } else if (!modal->IsDescendantOf(candidate)) {
      if (focus && focus->IsDescendantOf(candidate)) {
        modal = candidate;
        ambiguous = false;
      } else if (!focus || !focus->IsDescendantOf(modal)) {
        ambiguous = true;
      }
    }
  }
  return ambiguous ? nullptr : (modal ? modal : tree.root());
}
// Preorder over one AX tree only. Skip editor descendants, hidden subtrees and
// child-frame trees. Limit traversal even when a site has no matching nodes.
struct Entry {
  raw_ptr<Node> node;
  int depth;
  raw_ptr<Node> region;
  int article;
};
struct Walk {
  std::vector<Entry> entries;
  std::set<int> editor_ancestors;
  std::string_view Label(const Node& n) const {
    const auto from = n.GetNameFrom();
    // HTML submit inputs use their value as the visible button caption.
    if ((from == ax::mojom::NameFrom::kValue && !ui::IsButton(n.GetRole())) ||
        (from == ax::mojom::NameFrom::kContents &&
         editor_ancestors.contains(n.id()))) {
      return {};
    }
    return n.GetStringAttribute(ax::mojom::StringAttribute::kName);
  }
  std::string Name(const Node& n) const { return Clip(Label(n), 256); }
  std::string RegionName(const Entry& e) const {
    if (!e.region) {
      return {};
    }
    auto name = Name(*e.region);
    return name.empty() ? ui::ToString(e.region->GetRole()) : name;
  }
  // Inline formatting can split a sentence into several AX text nodes. Only
  // return short paragraphs or simple text runs, never a range that could
  // cross a table row, editor or unrelated part of the page.
  base::ListValue Nearby(size_t hit) const {
    const Node* block = entries[hit].node;
    // Frameworks also split short labels and amounts into adjacent text
    // nodes. Only join a flat run under a single non-interactive container.
    const auto* parent = block->GetParent();
    if (parent && parent->GetRole() == Role::kGenericContainer &&
        parent->GetChildCount() >= 2 && parent->GetChildCount() <= 4 &&
        std::ranges::all_of(parent->GetAllChildren(), [](const Node* child) {
          return child->GetRole() == Role::kStaticText;
        })) {
      block = parent;
    } else {
      while (block && block->GetRole() != Role::kParagraph) {
        if (Section(block->GetRole()) || ui::IsTableRow(block->GetRole())) {
          return {};
        }
        block = block->GetParent();
      }
    }
    if (!block || editor_ancestors.contains(block->id())) {
      return {};
    }
    constexpr size_t kMaxNodes = 48;
    size_t start = hit;
    while (start && entries[start - 1].node->IsDescendantOf(block)) {
      --start;
      if (hit - start >= kMaxNodes) {
        return {};
      }
    }
    base::ListValue parts;
    size_t bytes = 0;
    for (size_t i = start; i < entries.size(); ++i) {
      const auto& node = *entries[i].node;
      if (!node.IsDescendantOf(block)) {
        break;
      }
      if (i - start >= kMaxNodes || PrivateSubtree(node)) {
        return {};
      }
      if (node.GetRole() != Role::kStaticText) {
        continue;
      }
      auto part = base::TrimWhitespaceASCII(Label(node), base::TRIM_ALL);
      if (part.empty()) {
        continue;
      }
      bytes += part.size();
      if (bytes > 320 || parts.size() == 12) {
        return {};
      }
      parts.Append(part);
    }
    return parts;
  }
  // A sentence such as "What is [ ] % of [ ]" often has no HTML labels.
  // Use exposed static siblings, never the value or children of an editor.
  // A submit button may occupy a separate cell of the same layout row.
  std::string FieldContext(size_t index) const {
    const Node& field = *entries[index].node;
    const bool button = ui::IsButton(field.GetRole());
    if (!button && (!CanFill(field) || !Label(field).empty())) {
      return {};
    }
    const Node* parent = field.GetUnignoredParent();
    auto cell = [](const Node* n) {
      return n && (n->GetRole() == Role::kLayoutTableCell ||
                   ui::IsCellOrTableHeader(n->GetRole()));
    };
    const Node* row =
        button && cell(parent) ? parent->GetUnignoredParent() : nullptr;
    if (row && row->GetRole() != Role::kLayoutTableRow &&
        !ui::IsTableRow(row->GetRole())) {
      row = nullptr;
    }
    auto adjacent = [&](size_t i) {
      const Node& node = *entries[i].node;
      const Node* container = node.GetUnignoredParent();
      if (row && cell(&node) && container == row) {
        return true;
      }
      return (container == parent ||
              (row && cell(container) &&
               container->GetUnignoredParent() == row)) &&
             (node.GetRole() == Role::kStaticText || CanFill(node));
    };
    size_t first = index;
    while (first > 0 && index - first < 6 && adjacent(first - 1)) {
      --first;
    }
    std::string context;
    bool has_text = false;
    bool has_field = false;
    const size_t end = button ? index : std::min(entries.size(), index + 7);
    for (size_t i = first; i < end; ++i) {
      if (!adjacent(i)) {
        break;
      }
      const Node& node = *entries[i].node;
      if (cell(&node)) {
        continue;
      }
      std::string part;
      if (node.GetRole() == Role::kStaticText) {
        part = Clip(base::TrimWhitespaceASCII(Label(node), base::TRIM_ALL), 48);
        if (part.empty()) {
          continue;
        }
        has_text = true;
      } else {
        has_field = true;
        part = i == index ? "[field]" : "…";
      }
      if (!context.empty()) {
        context += " ";
      }
      context += part;
    }
    return has_text && has_field ? context : std::string();
  }
  bool limited = false;
  int articles = 0;
  void Visit(Node& n, int depth, Node* region, int& remaining, int article = 0) {
    if (--remaining < 0 || depth > 100) {
      limited = true;
      return;
    }
    if (n.data().IsInvisible()) {
      return;
    }
    const bool exposed = !n.IsIgnored();
    if (exposed) {
      if (n.GetRole() == Role::kArticle)
        article = ++articles;
      entries.push_back({&n, depth, region, article});
    }
    if (PrivateSubtree(n)) {
      for (const Node* parent = &n;
           parent && editor_ancestors.insert(parent->id()).second;
           parent = parent->GetParent()) {
      }
      return;
    }
    if (n.GetRole() == Role::kInlineTextBox) {
      return;
    }
    Node* next = region;
    if (exposed && Section(n.GetRole()) && n.GetRole() != Role::kHeading) {
      next = &n;
    }
    for (Node* child : n.GetAllChildren()) {
      if (remaining <= 0) {
        limited = true;
        break;
      }
      Visit(*child, depth + 1, next, remaining, article);
    }
  }
};
// A social post's link often has only a timestamp as its accessible
// name. Use visible text from the same article for matching, never as
// output. Neither raw labels nor arbitrary hrefs are citation metadata.
base::DictValue CollectLinks(const Walk& walk,
                             const std::string& query,
                             int offset,
                             size_t begin,
                             size_t end) {
  std::set<int> matching_articles;
  if (!query.empty()) {
    for (const auto& e : walk.entries) {
      if (e.article && e.node->GetRole() == Role::kStaticText &&
          Match(walk.Label(*e.node), query)) {
        matching_articles.insert(e.article);
      }
    }
  }
  base::DictValue result;
  base::ListValue items;
  std::set<std::string> seen;
  for (size_t i = begin; i < end; ++i) {
    const auto& entry = walk.entries[i];
    const auto& node = *entry.node;
    if (!ui::IsLink(node.GetRole()) || PrivateSubtree(node))
      continue;
    auto url = CitationAddress(
        GURL(node.GetStringAttribute(ax::mojom::StringAttribute::kUrl)));
    if (!url || (!Match(*url, query) && !Match(walk.Label(node), query) &&
                 !matching_articles.contains(entry.article)) ||
        !seen.insert(*url).second) {
      continue;
    }
    if (offset > 0) {
      --offset;
      continue;
    }
    if (items.size() == kPageSize) {
      result.Set("next_offset", static_cast<int>(seen.size()) - 1);
      break;
    }
    auto item = base::DictValue().Set("url", *url);
    if (entry.article)
      item.Set("article", entry.article);
    items.Append(std::move(item));
  }
  result.Set("items", std::move(items));
  result.Set("scan_limited", walk.limited);
  return result;
}

int Level(const Node& n) {
  return n.GetIntAttribute(ax::mojom::IntAttribute::kHierarchicalLevel);
}
}  // namespace

ModelPageTools::ModelPageTools(content::WebContents* contents,
                               bool interact,
                               bool allow_fill)
    : WebContentsObserver(contents),
      origin_(contents->GetPrimaryMainFrame()->GetLastCommittedOrigin()),
      interact_(interact),
      allow_fill_(allow_fill),
      mode_(interact ? content::BrowserAccessibilityState::GetInstance()
                           ->CreateScopedModeForWebContents(
                               contents,
                               ui::kAXModeWebContentsOnly)
                     : nullptr) {}

ModelPageTools::~ModelPageTools() = default;
bool ModelPageTools::Supports(std::string_view m) {
  return m == "get_links" || m == "get_page_address" ||
         m == "page_preview" || m == "outline_page" || m == "find_controls" ||
         m == "read_section" || m == "activate_control" || m == "fill_field";
}
void ModelPageTools::Reset() {
  ++navigation_generation_;
  sections_.clear();
  controls_.clear();
}
void ModelPageTools::DidFinishNavigation(content::NavigationHandle* nav) {
  if (nav->IsInPrimaryMainFrame() && nav->HasCommitted()) {
    Reset();
  }
}
void ModelPageTools::PrimaryPageChanged(content::Page& page) {
  Reset();
  if (!interact_ || !origin_.IsSameOriginWith(
                        page.GetMainDocument().GetLastCommittedOrigin())) {
    expired_ = true;
    mode_.reset();
  }
}
void ModelPageTools::WebContentsDestroyed() {
  expired_ = true;
  Reset();
  mode_.reset();
}

bool ModelPageTools::CanInspect(content::WebContents* active) const {
  if (expired_ || !active || active != web_contents() || active->IsCrashed() ||
      active->IsBeingDestroyed() ||
      !active->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() ||
      !origin_.IsSameOriginWith(
          active->GetPrimaryMainFrame()->GetLastCommittedOrigin())) {
    return false;
  }
  auto& controller = active->GetController();
  return !controller.GetPendingEntry() && controller.GetLastCommittedEntry() &&
         controller.GetLastCommittedEntry()->GetPageType() ==
             content::PAGE_TYPE_NORMAL;
}

std::optional<base::DictValue> ModelPageTools::Run(
    content::WebContents* active,
    std::string_view method,
    const base::DictValue& args,
    const ui::AXTreeUpdate& snapshot,
    std::string& error) {
  const auto fail = [&](std::string message) -> std::optional<base::DictValue> {
    error = std::move(message);
    return std::nullopt;
  };
  if (!CanInspect(active)) {
    return fail("Page changed or access expired.");
  }
  // Only the installed assistant-tab lease can request this internal
  // operation. Its result stays inside the browser, never in the MCP reply.
  const bool resolve_link = method == "open_page" && allow_fill_ && interact_;
  const bool links = method == "get_links";
  if (links && args.contains("ref") && args.size() != 1u)
    return fail("Use a link reference alone or search by query and offset.");
  const bool preview = method == "page_preview";
  if (preview && (!allow_fill_ || !interact_ || !args.empty())) {
    return fail("Preview requires an approved assistant tab and no arguments.");
  }
  const bool find = method == "find_controls" || preview,
             outline = method == "outline_page",
             read = method == "read_section", fill = method == "fill_field",
             act = method == "activate_control" || fill || resolve_link;
  if (!resolve_link && (!Supports(method) || method == "get_page_address")) {
    return fail("Unknown page tool.");
  }
  if ((act && !interact_) || (fill && !allow_fill_)) {
    return fail("Page activation was not approved.");
  }
  const auto* value = args.FindString("text");
  if (fill && (!value || value->empty() || value->size() > 512 ||
               value->find_first_of("\n\r\t") != std::string::npos ||
               value->find('\0') != std::string::npos)) {
    return fail("Provide up to 512 bytes of single-line text.");
  }
  for (auto item : args) {
    if (fill && item.first == "text") {
      continue;
    }
    if (item.first == "offset" && !act && item.second.is_int() &&
        item.second.GetInt() >= 0 && item.second.GetInt() <= kNodeLimit) {
      continue;
    }
    if (item.first == "query" && !act && item.second.is_string() &&
        !base::TrimWhitespaceASCII(item.second.GetString(), base::TRIM_ALL)
             .empty() &&
        item.second.GetString().size() <= 512) {
      continue;
    }
    if (item.first == "ref" && (act || read || links) &&
        item.second.is_string() && item.second.GetString().size() == 36) {
      continue;
    }
    return fail("Invalid page tool arguments.");
  }
  const auto* ref = args.FindString("ref");
  const auto* search = args.FindString("query");
  if ((act || (read && !search)) && !ref) {
    return fail("Use a reference returned by the browser.");
  }
  const bool search_document = read && !ref;
  const auto query = search ? Fold(*search) : std::string();
  const int offset = args.FindInt("offset").value_or(0);
  auto* frame = active->GetPrimaryMainFrame();
  ui::AXTree tree;
  if (snapshot.nodes.empty() ||
      snapshot.tree_data.tree_id != frame->GetAXTreeID() ||
      !tree.Unserialize(snapshot) || !tree.root()) {
    return fail("This page has no available accessibility snapshot.");
  }
  auto* root = InspectionRoot(tree, snapshot);
  if (!root) {
    return fail("The active dialog is unclear. Inspect the page again.");
  }
  Walk walk;
  walk.limited = snapshot.nodes.size() >= kNodeLimit;
  int remaining = kNodeLimit;
  walk.Visit(*root, 0, {}, remaining);
  // Bind references to role, full label, location and link destination as well
  // as node identity. A replaced or repurposed control needs a fresh search.
  auto target = [&](size_t index) {
    const Entry& e = walk.entries[index];
    return Target{e.node->id(),
                  root->id(),
                  e.region ? e.region->id() : 0,
                  ui::ToString(e.node->GetRole()),
                  std::string(walk.Label(*e.node)),
                  walk.RegionName(e),
                  e.node->GetStringAttribute(ax::mojom::StringAttribute::kUrl),
                  allow_fill_ ? walk.FieldContext(index) : std::string()};
  };
  auto& targets = (find || act || links) ? controls_ : sections_;
  size_t begin = 0, end = walk.entries.size();
  if (ref) {
    const auto saved = targets.find(*ref);
    if (saved == targets.end()) {
      return fail("Stale reference. Inspect the page again.");
    }
    while (begin < end &&
           walk.entries[begin].node->id() != saved->second.node) {
      ++begin;
    }
    if (begin == end || target(begin) != saved->second) {
      return fail("Stale reference. Inspect the page again.");
    }
    const auto& e = walk.entries[begin];
    if (links) {
      if (!ui::IsLink(e.node->GetRole()))
        return fail("Use a reference to a link.");
      auto result = CollectLinks(walk, query, offset, begin, begin + 1);
      if (result.FindList("items")->empty())
        result.Set("withheld", true);
      return result;
    }
    if (act) {
      if (fill ? !CanFill(*e.node) : !CanActivate(*e.node)) {
        return fail("This control does not support the requested action.");
      }
      if (resolve_link) {
        if (!ui::IsLink(e.node->GetRole()) ||
            saved->second.destination.empty()) {
          return fail("This is not a direct link. Inspect the control again.");
        }
        return base::DictValue().Set("destination", saved->second.destination);
      }
      ui::AXActionData action;
      action.action =
          fill ? ax::mojom::Action::kSetValue : ax::mojom::Action::kDoDefault;
      if (fill) {
        // Blink's kSetValue on a contenteditable just replaces innerText.
        // The assistant-only, root-bound insertion is a single renderer
        // action. Never send keys to the page's current focus.
        if (e.node->HasState(ax::mojom::State::kRichlyEditable)) {
          action.action = ax::mojom::Action::kReplaceRanges;
          action.anchor_node_id = e.node->id();
          action.focus_node_id = e.node->id();
          action.anchor_offset = action.focus_offset = 0;
        }
        action.value = *value;
      }
      action.target_tree_id = frame->GetAXTreeID();
      action.target_node_id = e.node->id();
      if (fill) {
        // Consume every alias, including those from overlapping searches.
        std::erase_if(controls_, [&](const auto& pair) {
          return pair.second.node == e.node->id();
        });
      } else {
        controls_.clear();
      }
      frame->AccessibilityPerformAction(action);
      return base::DictValue().Set("status", "dispatched");
    }
    const bool heading = e.node->GetRole() == Role::kHeading;
    const Node* container = e.node->GetParent();
    while (container && !Section(container->GetRole()) &&
           container->GetRole() != Role::kSection &&
           container->GetRole() != Role::kSectionWithoutName) {
      container = container->GetParent();
    }
    end = begin + 1;
    while (end < walk.entries.size()) {
      const auto& next = walk.entries[end];
      if (heading ? ((next.node->GetRole() == Role::kHeading &&
                      Level(*next.node) <= Level(*e.node)) ||
                     (container && !next.node->IsDescendantOf(container)) ||
                     next.node->GetRole() == Role::kComplementary ||
                     next.node->GetRole() == Role::kNavigation)
                  : next.depth <= e.depth) {
        break;
      }
      ++end;
    }
  } else if (links) {
    return CollectLinks(walk, query, offset, begin, end);
  } else if (!read) {
    // Assistant tasks often find fields and their submit button separately.
    // Keep a bounded set in this document only. Each use is revalidated above.
    if (!find || !allow_fill_ || targets.size() + kPageSize > 4 * kPageSize) {
      targets.clear();
    }
  }
  base::DictValue result;
  result.Set("origin", origin_.Serialize());
  if (read && ref) {
    result.Set("section", walk.Name(*walk.entries[begin].node));
  }
  // Use the same snapshot and reference validation as find_controls. Prefer
  // main content so site navigation does not consume the preview budget.
  const Node* main = nullptr;
  if (preview) {
    for (const auto& entry : walk.entries) {
      if (entry.node->GetRole() == Role::kMain) {
        main = entry.node.get();
        break;
      }
    }
  }
  base::ListValue preview_text;
  const auto mime = active->GetContentsMimeType();
  const bool plain = mime == "application/json" || mime.ends_with("+json") ||
                     mime == "text/plain";
  const size_t preview_bytes = plain ? 4096 : 1024;
  size_t text_bytes = 0;
  base::ListValue items;
  int matched = 0;
  // An offset counts returned records, including chunks of long paragraphs.
  // Keep table-heavy results comfortably below the local transport frame cap.
  size_t reply_bytes = 0;
  auto has_room = [&](size_t bytes) {
    if (items.size() == kPageSize ||
        (!items.empty() && reply_bytes + bytes > 96 * 1024)) {
      const int next = offset + static_cast<int>(items.size());
      if (next <= kNodeLimit) {
        result.Set("next_offset", next);
      } else {
        walk.limited = true;
      }
      return false;
    }
    reply_bytes += bytes;
    return true;
  };
  for (size_t i = begin; i < end; ++i) {
    const auto& e = walk.entries[i];
    auto& n = *e.node;
    const auto r = n.GetRole();
    if (preview) {
      if (main && !n.IsDescendantOf(main)) {
        continue;
      }
      if (r == Role::kStaticText) {
        const auto text = walk.Label(n);
        if (text.empty()) {
          continue;
        }
        if (preview_text.size() >= 20 || text_bytes >= preview_bytes) {
          walk.limited = true;
          continue;
        }
        auto chunk = Clip(text, std::min<size_t>(plain ? preview_bytes : 256,
                                                 preview_bytes - text_bytes));
        walk.limited |= chunk.size() < text.size();
        text_bytes += chunk.size();
        if (!chunk.empty()) {
          preview_text.Append(std::move(chunk));
        }
        continue;
      }
      if (!CanActivate(n) && !CanFill(n)) {
        continue;
      }
      if (items.size() >= 6) {
        walk.limited = true;
        continue;
      }
    }
    base::DictValue item;
    if (read) {
      if (ui::IsTableRow(r)) {
        base::ListValue cells;
        bool row_match = query.empty();
        size_t j = i + 1;
        for (; j < end && walk.entries[j].depth > e.depth; ++j) {
          const auto& c = *walk.entries[j].node;
          if (!ui::IsCellOrTableHeader(c.GetRole())) {
            continue;
          }
          auto name = walk.Label(c);
          row_match |= Match(name, query);
          if (cells.size() == 32) {
            walk.limited = true;
            continue;
          }
          auto cell = base::DictValue()
                          .Set("text", Clip(name, 256))
                          .Set("role", ui::ToString(c.GetRole()));
          if (name.size() > 256) {
            cell.Set("truncated", true);
          }
          std::vector<Node*> headers;
          c.GetTableCellColHeaders(&headers);
          base::ListValue labels;
          for (auto* h : headers) {
            if (labels.size() == 4) {
              break;
            }
            if (h != &c && !h->IsInvisibleOrIgnored()) {
              labels.Append(walk.Name(*h));
            }
          }
          if (!labels.empty()) {
            cell.Set("columns", std::move(labels));
          }
          cells.Append(std::move(cell));
        }
        i = j - 1;
        if (!row_match || cells.empty()) {
          continue;
        }
        item.Set("cells", std::move(cells));
        if (search_document && e.region) {
          item.Set("region", walk.RegionName(e));
        }
      } else {
        if (r != Role::kStaticText) {
          continue;
        }
        const auto& text =
            n.GetStringAttribute(ax::mojom::StringAttribute::kName);
        if (!Match(text, query)) {
          continue;
        }
        std::string_view remaining_text(text);
        while (!remaining_text.empty()) {
          const auto chunk = base::TruncateUTF8ToByteSize(remaining_text, 2048);
          if (chunk.empty()) {
            break;
          }
          remaining_text.remove_prefix(chunk.size());
          if (matched++ < offset) {
            continue;
          }
          auto excerpt = base::DictValue().Set("text", chunk);
          if (search_document && allow_fill_ && !plain && items.size() < 3 &&
              text.size() <= 320 && !walk.limited) {
            auto parts = walk.Nearby(i);
            if (parts.size() > 1) {
              excerpt.Set("nearby", std::move(parts));
            }
          }
          if (search_document && e.region) {
            excerpt.Set("region", walk.RegionName(e));
          }
          if (!has_room(base::WriteJson(excerpt).value_or("").size())) {
            break;
          }
          items.Append(std::move(excerpt));
        }
        if (result.contains("next_offset") ||
            (walk.limited && matched > kNodeLimit)) {
          break;
        }
        continue;
      }
    } else {
      if (outline ? !(Section(r) || &n == root)
                  : !(ui::IsControl(r) || ui::IsLink(r))) {
        continue;
      }
      auto name = walk.Label(n);
      auto context = find && allow_fill_ ? walk.FieldContext(i) : std::string();
      if (!Match(name, query) && !Match(context, query)) {
        continue;
      }
      if (!context.empty()) {
        item.Set("context", std::move(context));
      }
      item.Set("name", Clip(name, 256));
      item.Set("role", ui::ToString(r));
      if (find && ui::IsLink(r)) {
        GURL url(n.GetStringAttribute(ax::mojom::StringAttribute::kUrl));
        if (url.SchemeIsHTTPOrHTTPS() && !origin_.IsSameOriginWith(url)) {
          item.Set("destination_origin", url::Origin::Create(url).Serialize());
        }
      }
      if (e.region) {
        item.Set("region", walk.RegionName(e));
      }
      if (r == Role::kHeading) {
        item.Set("level", Level(n));
      }
      if (n.HasState(ax::mojom::State::kCollapsed)) {
        item.Set("expanded", false);
      }
      if (n.HasState(ax::mojom::State::kExpanded)) {
        item.Set("expanded", true);
      }
      if (n.data().GetRestriction() == ax::mojom::Restriction::kDisabled) {
        item.Set("disabled", true);
      }
    }
    if (matched++ < offset) {
      continue;
    }
    if (!has_room(base::WriteJson(item).value_or("").size())) {
      break;
    }
    const bool fillable = find && allow_fill_ && CanFill(n);
    if (fillable) {
      item.Set("fillable", true);
    }
    if (outline || (find && interact_ && CanActivate(n)) || fillable) {
      auto token = base::Uuid::GenerateRandomV4().AsLowercaseString();
      targets.emplace(token, target(i));
      item.Set("ref", token);
    }
    items.Append(std::move(item));
  }
  if (preview) {
    result.Set("excerpt", std::move(preview_text));
  }
  result.Set("items", std::move(items));
  result.Set("scan_limited", walk.limited);
  return result;
}
}  // namespace personal
