// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <string>

#include "base/apple/bundle_locations.h"
#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/environment.h"
#include "base/files/file_util.h"
#include "base/files/scoped_file.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/task/execution_fence.h"
#include "base/task/thread_pool.h"
#include "base/test/run_until.h"
#include "base/test/scoped_run_loop_timeout.h"
#include "base/test/test_future.h"
#include "base/threading/platform_thread.h"
#include "base/threading/sequence_bound.h"
#include "base/threading/thread_restrictions.h"
#include "base/time/time.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/common/page_type.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/dns/mock_host_resolver.h"
#include "personal/identity.h"
#include "personal/model_bridge.h"
#include "personal/model_bridge_transport.h"
#include "personal/model_citation.h"
#include "personal/model_frame_snapshot.h"
#include "personal/model_pairing.h"
#include "personal/organization_prefs.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/widget/widget.h"
#include "url/origin.h"

namespace personal {
namespace {
views::View* Named(views::View* root, std::u16string_view name) {
  if (root->GetViewAccessibility().GetCachedName() == name)
    return root;
  for (auto child : root->children())
    if (auto* found = Named(child, name))
      return found;
  return nullptr;
}
bool Press(views::View* root, std::u16string_view name) {
  auto* target = Named(root, name);
  if (!target || !target->GetEnabled())
    return false;
  ui::AXActionData action;
  action.action = ax::mojom::Action::kDoDefault;
  return target->HandleAccessibleAction(action);
}
bool ExistsOnWorker(base::FilePath path) {
  base::test::TestFuture<bool> result;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock()}, base::BindOnce(&base::PathExists, path),
      result.GetCallback());
  return result.Get();
}
bool WaitForRemoval(base::FilePath path) {
  return base::test::RunUntil([&] { return !ExistsOnWorker(path); });
}
base::DictValue Method(std::string name) {
  return base::DictValue().Set("method", std::move(name));
}
base::DictValue Hello() {
  return Method("hello").Set(
      "params", base::DictValue()
                    .Set("protocol", 1)
                    .Set("client_name", "Fictional native client"));
}

// A real persistent Unix peer, confined to a MayBlock sequenced runner. Tests
// exercise browser grants over the same framed transport as model clients.
class LocalPeer {
 public:
  explicit LocalPeer(base::FilePath endpoint) {
    if (endpoint.value().size() >= sizeof(sockaddr_un::sun_path))
      return;
    descriptor_.reset(socket(AF_UNIX, SOCK_STREAM, 0));
    if (!descriptor_.is_valid())
      return;
    int one = 1;
    setsockopt(descriptor_.get(), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
    timeval limit{10, 0};
    setsockopt(descriptor_.get(), SOL_SOCKET, SO_RCVTIMEO, &limit,
               sizeof(limit));
    setsockopt(descriptor_.get(), SOL_SOCKET, SO_SNDTIMEO, &limit,
               sizeof(limit));
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    base::span(address.sun_path)
        .first(endpoint.value().size())
        .copy_from(base::span(endpoint.value()));
    if (connect(descriptor_.get(), reinterpret_cast<sockaddr*>(&address),
                sizeof(address)) != 0)
      descriptor_.reset();
  }
  base::DictValue Send(base::DictValue request) {
    auto json = base::WriteJson(request);
    if (!json)
      return Broken();
    return Raw(*json + "\n");
  }
  bool WriteOnly(base::DictValue request) {
    auto json = base::WriteJson(request);
    return json && WriteFrame(*json + "\n");
  }
  void Disconnect() { descriptor_.reset(); }
  base::DictValue Raw(std::string frame) {
    if (!WriteFrame(frame))
      return Broken();
    std::string reply;
    while (reply.size() <= 2 * 1024 * 1024) {
      char bytes[8192];
      const auto count = recv(descriptor_.get(), bytes, sizeof(bytes), 0);
      if (count <= 0)
        return Broken();
      reply.append(bytes, count);
      if (reply.ends_with('\n')) {
        auto result = base::JSONReader::ReadDict(reply, base::JSON_PARSE_RFC);
        return result ? std::move(*result) : Broken();
      }
    }
    return Broken();
  }

 private:
  bool WriteFrame(std::string_view frame) {
    if (!descriptor_.is_valid())
      return false;
    size_t sent = 0;
    while (sent < frame.size()) {
      auto remaining = base::span(frame).subspan(sent);
      const auto count =
          send(descriptor_.get(), remaining.data(), remaining.size(), 0);
      if (count <= 0) {
        descriptor_.reset();
        return false;
      }
      sent += count;
    }
    return true;
  }
  base::DictValue Broken() {
    descriptor_.reset();
    return base::DictValue().Set("transport_error", true);
  }
  base::ScopedFD descriptor_;
};
BrowserWindowInterface* VisibleSpace() {
  // During a Space handoff the old window stays behind the new one until
  // its first frame. A single-Space test must wait for that overlap to end.
  BrowserWindowInterface* visible = nullptr;
  size_t count = 0;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
            candidate->GetProfile()->IsRegularProfile() &&
            candidate->GetWindow()->IsVisible()) {
          ++count;
          visible = candidate;
        }
        return true;
      });
  return count == 1 && visible == WorkspaceController::Get().presented_browser()
             ? visible
             : nullptr;
}
class ModelBridgeBrowserTest : public InProcessBrowserTest {
 public:
  ModelBridgeBrowserTest() { UseSoftwareCompositing(); }

 protected:
  void SetUpOnMainThread() override {
    embedded_test_server()->ServeFilesFromSourceDirectory(
        "personal/tests/fixtures");
    ASSERT_TRUE(embedded_test_server()->Start());
    ASSERT_TRUE(content::NavigateToURL(
        browser()->GetTabStripModel()->GetActiveWebContents(),
        embedded_test_server()->GetURL("/model_page.html")));
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !TabIdentity::ExistingId(
                  browser()->GetTabStripModel()->GetActiveWebContents())
                  .empty();
    }));
  }
  content::WebContents* OpenModelSettings() {
    if (!AddTabAtIndexToBrowser(
            browser(), browser()->GetTabStripModel()->count(),
            GURL("chrome://settings/modelAccess"), ui::PAGE_TRANSITION_TYPED)) {
      return nullptr;
    }
    auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
    if (content::EvalJs(tab, R"(
      (async () => {
        for (let n = 0; n < 200; ++n) {
          const shell = document.querySelector('settings-ui')?.shadowRoot;
          const main = shell?.querySelector('settings-main')?.shadowRoot;
          const page = main?.querySelector('personal-model-access-page')?.shadowRoot;
          if (page?.querySelector('#codex') && !page.querySelector('#codex').disabled) {
            window.modelControls = page;
            return true;
          }
          await new Promise(resolve => setTimeout(resolve, 25));
        }
        return false;
      })()
    )") != true) {
      return nullptr;
    }
    return tab;
  }
  base::FilePath Endpoint(views::View* view) {
    auto* field =
        static_cast<views::Textfield*>(Named(view, u"Local connection path"));
    EXPECT_TRUE(field);
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return field && !field->GetText().empty(); }));
    return base::FilePath::FromUTF16Unsafe(field->GetText());
  }
  base::DictValue Call(base::SequenceBound<LocalPeer>& peer,
                       base::DictValue request) {
    base::test::TestFuture<base::DictValue> result;
    peer.AsyncCall(&LocalPeer::Send)
        .WithArgs(std::move(request))
        .Then(result.GetCallback());
    return result.Take();
  }
  scoped_refptr<base::SequencedTaskRunner> runner() {
    return base::ThreadPool::CreateSequencedTaskRunner({base::MayBlock()});
  }
  void Approve(views::View* view, base::SequenceBound<LocalPeer>& peer) {
    base::test::TestFuture<base::DictValue> hello;
    peer.AsyncCall(&LocalPeer::Send)
        .WithArgs(Hello())
        .Then(hello.GetCallback());
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return Named(view, u"Allow selected access")->GetEnabled(); }));
    EXPECT_FALSE(hello.IsReady());
    ASSERT_TRUE(Press(view, u"Allow selected access"));
    ASSERT_TRUE(hello.Wait());
    EXPECT_EQ(hello.Get().FindBool("ok"), true);
  }
};
}  // namespace

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ConsentAndCapabilitiesUseTheRealSocket) {
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  const auto endpoint = Endpoint(panel.get());
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  EXPECT_EQ(Call(peer, Method("get_space")).FindBool("ok"), false);
  Approve(panel.get(), peer);
  auto space = Call(peer, Method("get_space"));
  ASSERT_EQ(space.FindBool("ok"), true);
  ASSERT_TRUE(space.FindDict("data"));
  EXPECT_EQ(*space.FindDict("data")->FindString("id"),
            SpaceIdentity::GetId(browser()));
  auto tabs = Call(peer, Method("list_tabs"));
  ASSERT_EQ(tabs.FindBool("ok"), true);
  ASSERT_TRUE(tabs.FindList("data"));
  ASSERT_EQ(1u, tabs.FindList("data")->size());
  EXPECT_EQ(*tabs.FindList("data")->front().GetDict().FindString("id"),
            TabIdentity::ExistingId(
                browser()->GetTabStripModel()->GetActiveWebContents()));
  EXPECT_EQ(Call(peer, Method("search_bookmarks")
                           .Set("params",
                                base::DictValue().Set("query", "fictional")))
                .FindBool("ok"),
            false);
  EXPECT_EQ(Call(peer, Method("get_selected_page")).FindBool("ok"), false);
  EXPECT_EQ(Call(peer, Method("navigate")).FindBool("ok"), false);
  EXPECT_EQ(Call(peer, Method("get_space")
                           .Set("params", base::DictValue().Set(
                                              "profile", "another-owner")))
                .FindBool("ok"),
            false);
  // The consumed endpoint cannot authorize a replacement process.
  base::SequenceBound<LocalPeer> replacement(runner(), endpoint);
  EXPECT_EQ(Call(replacement, Method("get_space")).FindBool("transport_error"),
            true);
  panel->GetWidget()->CloseNow();
  EXPECT_FALSE(panel);
  EXPECT_EQ(Call(peer, Method("list_tabs")).FindBool("transport_error"), true);
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       SeparateCapabilitiesAndDocumentExpiry) {
  auto* bookmarks =
      BookmarkModelFactory::GetForBrowserContext(browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return bookmarks->loaded(); }));
  bookmarks->AddURL(bookmarks->other_node(), 0, u"C78 fictional bookmark",
                    GURL("https://fixture.invalid/c78"));
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), u"Tabs and folders in Personal"));
  ASSERT_TRUE(Press(panel.get(), u"Search this account’s bookmarks"));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  Approve(panel.get(), peer);
  EXPECT_EQ(Call(peer, Method("get_space")).FindBool("ok"), false);
  auto matches =
      Call(peer,
           Method("search_bookmarks")
               .Set("params", base::DictValue().Set("query", "C78 fictional")));
  ASSERT_EQ(matches.FindBool("ok"), true);
  ASSERT_TRUE(matches.FindList("data"));
  ASSERT_EQ(1u, matches.FindList("data")->size());
  EXPECT_EQ(*matches.FindList("data")->front().GetDict().FindString("url"),
            "https://fixture.invalid/c78");
  EXPECT_EQ(Call(peer, Method("search_bookmarks")
                           .Set("params", base::DictValue()
                                              .Set("query", "C78 fictional")
                                              .Set("max_count", true)))
                .FindBool("ok"),
            false);
  EXPECT_EQ(Call(peer, Method("search_bookmarks")
                           .Set("params", base::DictValue().Set("query", "  ")))
                .FindBool("ok"),
            false);
  auto page = Call(peer, Method("get_selected_page"));
  ASSERT_EQ(page.FindBool("ok"), true);
  ASSERT_TRUE(page.FindDict("data"));
  const auto* text = page.FindDict("data")->FindString("text");
  ASSERT_TRUE(text);
  EXPECT_NE(text->find("Model page ready"), std::string::npos);
  EXPECT_EQ(text->find("private-secret-sentinel"), std::string::npos);
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/model_frame.html")));
  EXPECT_EQ(Call(peer, Method("get_selected_page")).FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PageChangeBeforeAllowCannotGrantReplacement) {
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  base::test::TestFuture<base::DictValue> hello;
  peer.AsyncCall(&LocalPeer::Send).WithArgs(Hello()).Then(hello.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return Named(panel.get(), u"Allow selected access")->GetEnabled();
  }));
  ASSERT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/model_frame.html")));
  ASSERT_TRUE(Press(panel.get(), u"Allow selected access"));
  EXPECT_FALSE(hello.IsReady());
  ASSERT_TRUE(Named(
      panel.get(),
      u"The selected page changed. Uncheck page access or reopen this panel."));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  ASSERT_TRUE(Press(panel.get(), u"Allow selected access"));
  ASSERT_TRUE(hello.Wait());
  EXPECT_EQ(hello.Get().FindBool("ok"), true);
  EXPECT_EQ(Call(peer, Method("get_selected_page")).FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ClosingPanelCancelsPendingConsent) {
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  const auto endpoint = Endpoint(panel.get());
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  base::test::TestFuture<base::DictValue> hello;
  peer.AsyncCall(&LocalPeer::Send).WithArgs(Hello()).Then(hello.GetCallback());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return Named(panel.get(), u"Allow selected access")->GetEnabled();
  }));
  {
    // The standalone browser forbids joining a thread on its UI sequence.
    // InProcessBrowserTest otherwise permits this and hid a real close crash.
    base::ScopedDisallowBaseSyncPrimitives disallow_wait;
    panel->GetWidget()->CloseNow();
  }
  EXPECT_FALSE(panel);
  ASSERT_TRUE(hello.Wait());
  EXPECT_EQ(hello.Get().FindBool("transport_error"), true);
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ImmediateTransportCloseDoesNotWaitOnUI) {
  // Also cover closure before the worker has started its IO thread. Each
  // endpoint must disappear even if its Ready callback arrives after reset.
  for (int i = 0; i < 3; ++i) {
    base::test::TestFuture<base::FilePath, std::string> ready;
    {
      base::ScopedDisallowBaseSyncPrimitives disallow_wait;
      auto transport = std::make_unique<ModelBridgeTransport>(
          base::BindRepeating([](base::DictValue, ModelBridgeTransport::Reply) {
            ADD_FAILURE() << "No client should have connected.";
          }),
          base::BindOnce([](std::string) {}), ready.GetCallback());
      transport.reset();
    }
    ASSERT_TRUE(ready.Wait());
    const auto endpoint = ready.Get<0>();
    if (endpoint.empty()) {
      EXPECT_EQ(ready.Get<1>(), "The local connection closed.");
    } else {
      EXPECT_TRUE(ready.Get<1>().empty());
      EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
    }
  }
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ClosingOwnerRevokesConnectedClient) {
  auto* owner = CreateBrowser(browser()->GetProfile());
  ASSERT_TRUE(content::NavigateToURL(
      owner->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/model_page.html")));
  auto panel = ShowOneTimeModelBridge(owner);
  ASSERT_TRUE(panel);
  const auto endpoint = Endpoint(panel.get());
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  Approve(panel.get(), peer);
  ASSERT_EQ(Call(peer, Method("list_tabs")).FindBool("ok"), true);
  CloseBrowserSynchronously(owner);
  ASSERT_TRUE(base::test::RunUntil([&] { return !panel; }));
  EXPECT_EQ(Call(peer, Method("list_tabs")).FindBool("transport_error"), true);
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       FramingRefusesMalformedAndOversizedRequests) {
  for (const std::string& frame :
       {std::string("not-json\n"), std::string(64 * 1024 + 1, 'x') + "\n"}) {
    int dispatched = 0;
    base::test::TestFuture<base::FilePath, std::string> ready;
    base::test::TestFuture<std::string> closed;
    ModelBridgeTransport transport(
        base::BindRepeating(
            [](int* count, base::DictValue, ModelBridgeTransport::Reply reply) {
              ++*count;
              std::move(reply).Run(base::DictValue().Set("ok", true));
            },
            &dispatched),
        closed.GetCallback(), ready.GetCallback());
    ASSERT_TRUE(ready.Wait());
    ASSERT_TRUE(ready.Get<1>().empty());
    const auto endpoint = ready.Get<0>();
    base::SequenceBound<LocalPeer> peer(runner(), endpoint);
    base::test::TestFuture<base::DictValue> result;
    peer.AsyncCall(&LocalPeer::Raw).WithArgs(frame).Then(result.GetCallback());
    ASSERT_TRUE(result.Wait());
    EXPECT_EQ(result.Get().FindBool("transport_error"), true);
    ASSERT_TRUE(closed.Wait());
    EXPECT_EQ(dispatched, 0);
    EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
  }
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PrivateWindowHasNoConnectionPanel) {
  auto* private_browser = CreateIncognitoBrowser();
  EXPECT_FALSE(ShowOneTimeModelBridge(private_browser));
  CloseBrowserSynchronously(private_browser);
}
IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       RepeatedCommandRevealsTheExistingOwnerPanel) {
  auto first = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(first);
  const auto endpoint = Endpoint(first.get());
  auto repeated = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(repeated);
  EXPECT_EQ(repeated.get(), first.get());
  if (repeated.get() != first.get())
    repeated->GetWidget()->CloseNow();
  first->GetWidget()->CloseNow();
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
}
IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ClientDisconnectDuringConsentCancelsThePendingGrant) {
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  const auto endpoint = Endpoint(panel.get());
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  base::test::TestFuture<bool> sent;
  peer.AsyncCall(&LocalPeer::WriteOnly)
      .WithArgs(Hello())
      .Then(sent.GetCallback());
  ASSERT_TRUE(sent.Get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return Named(panel.get(), u"Allow selected access")->GetEnabled();
  }));
  base::test::TestFuture<void> closed;
  peer.AsyncCall(&LocalPeer::Disconnect).Then(closed.GetCallback());
  ASSERT_TRUE(closed.Wait());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !Named(panel.get(), u"Allow selected access")->GetEnabled();
  }));
  EXPECT_FALSE(Press(panel.get(), u"Allow selected access"));
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
  panel->GetWidget()->CloseNow();
}
IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       DisconnectedQueryCannotDeliverItsLateReply) {
  ModelBridgeTransport::Reply delayed;
  base::test::TestFuture<void> requested;
  base::test::TestFuture<base::FilePath, std::string> ready;
  base::test::TestFuture<std::string> closed;
  ModelBridgeTransport transport(
      base::BindRepeating(
          [](ModelBridgeTransport::Reply* pending,
             base::test::TestFuture<void>* seen, base::DictValue,
             ModelBridgeTransport::Reply reply) {
            *pending = std::move(reply);
            seen->SetValue();
          },
          &delayed, &requested),
      closed.GetCallback(), ready.GetCallback());
  ASSERT_TRUE(ready.Wait());
  ASSERT_TRUE(ready.Get<1>().empty());
  const auto endpoint = ready.Get<0>();
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  base::test::TestFuture<bool> sent;
  peer.AsyncCall(&LocalPeer::WriteOnly)
      .WithArgs(Method("get_selected_page"))
      .Then(sent.GetCallback());
  ASSERT_TRUE(sent.Get());
  ASSERT_TRUE(requested.Wait());
  ASSERT_TRUE(delayed);
  base::test::TestFuture<void> disconnected;
  peer.AsyncCall(&LocalPeer::Disconnect).Then(disconnected.GetCallback());
  ASSERT_TRUE(disconnected.Wait());
  ASSERT_TRUE(closed.Wait());
  std::move(delayed).Run(
      base::DictValue().Set("ok", true).Set("data", "late fictional text"));
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
  base::SequenceBound<LocalPeer> replacement(runner(), endpoint);
  EXPECT_EQ(Call(replacement, Method("get_space")).FindBool("transport_error"),
            true);
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ClosingTransportRefusesReplyBeforeWorkerCleanup) {
  ModelBridgeTransport::Reply delayed;
  base::test::TestFuture<void> requested;
  base::test::TestFuture<base::FilePath, std::string> ready;
  auto transport = std::make_unique<ModelBridgeTransport>(
      base::BindRepeating(
          [](ModelBridgeTransport::Reply* pending,
             base::test::TestFuture<void>* seen, base::DictValue,
             ModelBridgeTransport::Reply reply) {
            *pending = std::move(reply);
            seen->SetValue();
          },
          &delayed, &requested),
      base::BindOnce([](std::string) {}), ready.GetCallback());
  ASSERT_TRUE(ready.Wait());
  ASSERT_TRUE(ready.Get<1>().empty());
  const auto endpoint = ready.Get<0>();
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  base::test::TestFuture<base::DictValue> result;
  peer.AsyncCall(&LocalPeer::Send)
      .WithArgs(Method("get_selected_page"))
      .Then(result.GetCallback());
  ASSERT_TRUE(requested.Wait());
  ASSERT_TRUE(delayed);
  {
    // Hold queued worker disposal; the already-running peer and dedicated IO
    // sequence continue. Cancellation must not depend on worker scheduling.
    base::ScopedThreadPoolExecutionFence hold_cleanup;
    {
      base::ScopedDisallowBaseSyncPrimitives disallow_wait;
      transport.reset();
    }
    std::move(delayed).Run(
        base::DictValue().Set("ok", true).Set("data", "late fictional text"));
    ASSERT_TRUE(result.Wait());
    EXPECT_EQ(result.Get().FindBool("transport_error"), true);
  }
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ConnectionsRetainTheirExactIsolatedAndSharedSpaces) {
  const auto personal_id = SpaceIdentity::GetId(browser());
  auto personal_panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(personal_panel);
  base::SequenceBound<LocalPeer> personal_peer(runner(),
                                               Endpoint(personal_panel.get()));
  Approve(personal_panel.get(), personal_peer);
  WorkspaceController::Get().Create(browser(), "C78 Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != browser(); }));
  auto* work = VisibleSpace();
  ASSERT_NE(work->GetProfile(), browser()->GetProfile());
  ASSERT_TRUE(content::NavigateToURL(
      work->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/model_frame.html")));
  const auto work_id = SpaceIdentity::GetId(work);
  auto work_panel = ShowOneTimeModelBridge(work);
  ASSERT_TRUE(work_panel);
  base::SequenceBound<LocalPeer> work_peer(runner(),
                                           Endpoint(work_panel.get()));
  Approve(work_panel.get(), work_peer);
  WorkspaceController::Get().Create(work, "C78 Research", false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != work; }));
  auto* research = VisibleSpace();
  ASSERT_EQ(research->GetProfile(), work->GetProfile());
  ASSERT_TRUE(content::NavigateToURL(
      research->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/model_frame_host.html")));
  const auto research_id = SpaceIdentity::GetId(research);
  ASSERT_NE(research_id, work_id);
  auto research_panel = ShowOneTimeModelBridge(research);
  ASSERT_TRUE(research_panel);
  base::SequenceBound<LocalPeer> research_peer(runner(),
                                               Endpoint(research_panel.get()));
  Approve(research_panel.get(), research_peer);
  auto expect_scope = [&](base::SequenceBound<LocalPeer>& peer,
                          const std::string& space, const std::string& path) {
    auto value = Call(peer, Method("get_space"));
    ASSERT_EQ(value.FindBool("ok"), true);
    ASSERT_TRUE(value.FindDict("data"));
    EXPECT_EQ(*value.FindDict("data")->FindString("id"), space);
    auto tabs = Call(peer, Method("list_tabs"));
    ASSERT_EQ(tabs.FindBool("ok"), true);
    ASSERT_TRUE(tabs.FindList("data"));
    ASSERT_EQ(tabs.FindList("data")->size(), 1u);
    EXPECT_EQ(*tabs.FindList("data")->front().GetDict().FindString("url"),
              embedded_test_server()->GetURL(path).spec());
  };
  expect_scope(personal_peer, personal_id, "/model_page.html");
  expect_scope(work_peer, work_id, "/model_frame.html");
  expect_scope(research_peer, research_id, "/model_frame_host.html");
  if (personal_panel)
    personal_panel->GetWidget()->CloseNow();
  if (work_panel)
    work_panel->GetWidget()->CloseNow();
  if (research_panel)
    research_panel->GetWidget()->CloseNow();
  CloseBrowserSynchronously(research);
  CloseBrowserSynchronously(work);
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       StalledConsentExpiresWithoutGrantingAccess) {
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  const auto endpoint = Endpoint(panel.get());
  base::SequenceBound<LocalPeer> peer(runner(), endpoint);
  base::test::TestFuture<bool> sent;
  peer.AsyncCall(&LocalPeer::WriteOnly)
      .WithArgs(Hello())
      .Then(sent.GetCallback());
  ASSERT_TRUE(sent.Get());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return Named(panel.get(), u"Allow selected access")->GetEnabled();
  }));
  {
    base::test::ScopedRunLoopTimeout deadline(FROM_HERE, base::Seconds(110));
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !Named(panel.get(), u"Allow selected access")->GetEnabled();
    }));
  }
  EXPECT_FALSE(Press(panel.get(), u"Allow selected access"));
  EXPECT_TRUE(WaitForRemoval(endpoint.DirName()));
  EXPECT_EQ(Call(peer, Method("get_space")).FindBool("transport_error"), true);
  panel->GetWidget()->CloseNow();
}
namespace {
// Socket queries pump the UI loop themselves. Run them outside idle callbacks
// so their replies can be delivered on the owner's UI sequence.
bool WaitForQuery(base::FunctionRef<bool()> condition) {
  auto deadline = base::TimeTicks::Now() + base::Seconds(8);
  do {
    if (condition()) {
      return true;
    }
    base::RunLoop loop;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, loop.QuitClosure(), base::Milliseconds(110));
    loop.Run();
  } while (base::TimeTicks::Now() < deadline);
  return false;
}
constexpr char16_t kSiteInteraction[] =
    u"Read pages and activate links and buttons on this site in this tab";
base::DictValue Tool(std::string name, base::DictValue args = {}) {
  auto method = Method(std::move(name));
  method.Set("params", std::move(args));
  return method;
}
const base::ListValue* Items(const base::DictValue& reply) {
  auto* data = reply.FindDict("data");
  return data ? data->FindList("items") : nullptr;
}
std::string Ref(const base::DictValue& result,
                std::string_view name,
                std::string_view region = {}) {
  auto* items = Items(result);
  if (!items) {
    return {};
  }
  for (const auto& value : *items) {
    const auto& item = value.GetDict();
    auto* label = item.FindString("name");
    auto* scope = item.FindString("region");
    auto* ref = item.FindString("ref");
    if (label && *label == name &&
        (region.empty() || (scope && *scope == region)) && ref) {
      return *ref;
    }
  }
  return {};
}
}  // namespace

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, InspectAndActivateWebsite) {
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      tab, embedded_test_server()->GetURL("/agent_navigation.html")));
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), kSiteInteraction));
  Approve(panel.get(), peer);
  base::DictValue outline;
  ASSERT_TRUE(WaitForQuery([&] {
    outline = Call(peer, Tool("outline_page"));
    return !Ref(outline, "Depot schedule").empty();
  })) << outline;
  auto rows = Call(
      peer, Tool("read_section", base::DictValue()
                                     .Set("ref", Ref(outline, "Depot schedule"))
                                     .Set("query", "Standard")));
  ASSERT_TRUE(Items(rows));
  ASSERT_EQ(1u, Items(rows)->size());
  auto text = base::WriteJson(rows).value();
  EXPECT_NE(text.find("4:30 PM"), std::string::npos);
  EXPECT_NE(text.find("Last pickup"), std::string::npos);
  EXPECT_EQ(text.find("6:00 PM"), std::string::npos);
  auto page_search = [&](std::string query) {
    return Call(peer, Tool("read_section",
                           base::DictValue().Set("query", std::move(query))));
  };
  auto matches = page_search("Standard");
  ASSERT_TRUE(Items(matches));
  ASSERT_EQ(Items(matches)->size(), 2u);
  for (const auto& match : *Items(matches)) {
    const auto* region = match.GetDict().FindString("region");
    ASSERT_TRUE(region);
    const auto row = base::WriteJson(match).value();
    EXPECT_TRUE((*region == "Depot schedule" && row.contains("4:30 PM")) ||
                (*region == "Partner schedule" && row.contains("8:00 PM")));
  }
  auto private_search = page_search("never-return");
  ASSERT_TRUE(Items(private_search));
  EXPECT_TRUE(Items(private_search)->empty());
  // A document search does not invalidate an earlier section reference.
  auto all_rows = Call(
      peer, Tool("read_section",
                 base::DictValue().Set("ref", Ref(outline, "Depot schedule"))));
  ASSERT_TRUE(Items(all_rows));
  EXPECT_EQ(base::WriteJson(all_rows)->find("never-return-cell-draft"),
            std::string::npos);
  auto content = Call(
      peer, Tool("read_section", base::DictValue().Set(
                                     "ref", Ref(outline, "Delivery portal"))));
  ASSERT_TRUE(Items(content));
  text = base::WriteJson(content).value();
  EXPECT_EQ(text.find("never-return-"), std::string::npos);
  EXPECT_EQ(text.find("Frame button"), std::string::npos);
  auto find = [&](std::string term) {
    return Call(peer, Tool("find_controls",
                           base::DictValue().Set("query", std::move(term))));
  };
  auto click = [&](const std::string& id) {
    return Call(peer,
                Tool("activate_control", base::DictValue().Set("ref", id)));
  };
  EXPECT_FALSE(Ref(find("Continue to portal"), "Continue to portal").empty());
  auto choices = find("login");
  ASSERT_TRUE(Items(choices));
  ASSERT_EQ(Items(choices)->size(), 2u);
  EXPECT_FALSE(Ref(choices, "Sign in", "Customers").empty());
  EXPECT_FALSE(Ref(choices, "Log in", "Carrier accounts").empty());
  auto hidden = find("Manage invoices");
  ASSERT_TRUE(Items(hidden));
  EXPECT_TRUE(Items(hidden)->empty());
  auto menu = Ref(find("Account options"), "Account options");
  ASSERT_FALSE(menu.empty());
  ASSERT_EQ(click(menu).FindBool("ok"), true);
  ASSERT_TRUE(WaitForQuery([&] {
    return !Ref(find("Manage invoices"), "Manage invoices").empty();
  }));
  EXPECT_EQ(click(menu).FindBool("ok"), false);
  auto old = Ref(find("login"), "Sign in", "Customers");
  ASSERT_FALSE(old.empty());
  ASSERT_TRUE(content::ExecJs(
      tab,
      "customer.replaceWith(customer.cloneNode(true)); "
      "document.querySelector('h1').textContent='Control replaced'"));
  ASSERT_TRUE(WaitForQuery([&] {
    return !Ref(Call(peer, Tool("outline_page")), "Control replaced").empty();
  }));
  EXPECT_EQ(click(old).FindBool("ok"), false);
  auto customer = Ref(find("login"), "Sign in", "Customers");
  ASSERT_FALSE(customer.empty());
  ASSERT_EQ(click(customer).FindBool("ok"), true);
  ASSERT_TRUE(WaitForQuery([&] {
    return !Ref(Call(peer, Tool("outline_page")), "Model page ready").empty();
  }));
  EXPECT_EQ(tab->GetLastCommittedURL(),
            embedded_test_server()->GetURL("/model_page.html"));
  EXPECT_EQ(click(customer).FindBool("ok"), false);
  auto foreign =
      embedded_test_server()->GetURL("localhost", "/model_page.html");
  ASSERT_TRUE(content::NavigateToURL(tab, foreign));
  EXPECT_EQ(find("Secret").FindBool("ok"), false);
  ASSERT_TRUE(content::NavigateToURL(
      tab, embedded_test_server()->GetURL("/model_page.html")));
  EXPECT_EQ(find("Secret").FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PageReadContinuesThroughLongText) {
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(tab, R"(
      document.body.innerHTML = '<section><h1>Manual</h1><p></p></section><aside>Other section</aside>';
      document.querySelector('p').textContent = 'abc '.repeat(13200) + 'End of manual';
  )"));
  auto panel = ShowOneTimeModelBridge(browser());
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  Approve(panel.get(), peer);
  auto outline = Call(
      peer, Tool("outline_page", base::DictValue().Set("query", "Manual")));
  const auto ref = Ref(outline, "Manual");
  ASSERT_FALSE(ref.empty());
  auto read = [&](int offset) {
    return Call(peer,
                Tool("read_section",
                     base::DictValue().Set("ref", ref).Set("offset", offset)));
  };
  auto first = read(0);
  ASSERT_TRUE(Items(first));
  auto cursor = first.FindDict("data")->FindInt("next_offset");
  ASSERT_TRUE(cursor);
  auto last = read(*cursor);
  ASSERT_TRUE(Items(last));
  EXPECT_NE(base::WriteJson(last)->find("End of manual"), std::string::npos);
  EXPECT_EQ(base::WriteJson(last)->find("Other section"), std::string::npos);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, CitationAddressPolicy) {
  for (const char* url : {
           "https://x.com/example/status/123456789",
           "https://twitter.com/i/web/status/23",
           "https://github.com/sample/repo/pull/37",
           "https://github.com/sample/repo/issues/91",
           "https://www.reddit.com/r/example/comments/abc123/an_example/",
           "https://www.linkedin.com/feed/update/urn:li:activity:1234567890123456789/",
           "https://www.linkedin.com/posts/example_news-activity-1234567890123456789-Abcd",
           "https://stackoverflow.com/questions/123/example",
           "https://en.wikipedia.org/wiki/Main_Page",
           "https://docs.python.org/3/library/json.html",
           "https://developer.mozilla.org/en-US/docs/Web/HTML",
           "https://www.bbc.com/news/articles/abc123def456",
       }) {
    const GURL source(std::string(url) + "?signature=private-marker#secret");
    EXPECT_EQ(CitationAddress(source), url) << url;
  }
  for (const char* url : {
           "http://x.com/example/status/20",
           "https://user:password@x.com/example/status/20",
           "https://x.com:8443/example/status/20",
           "https://x.com.evil.example/example/status/20",
           "https://x.com@example.invalid/example/status/20",
           "https://x.com/messages/123",
           "https://x.com/example/status/20/private",
           "https://x.com/example/status/not-a-number",
           "https://x.com/example/status/3%2Fprivate",
           "https://github.com/sample/repo/settings/tokens",
           "https://github.com/sample/ghp_example/pull/34",
           "https://github.com/sample/repo/issues/3/files/private",
           "https://en.wikipedia.org/wiki/user%40example.com",
           "https://docs.python.org/3/token/private",
           "https://docs.python.org/3/11111111-2222-3333-4444-555555555555",
           "https://developer.mozilla.org/en-US/docs/secret/private",
           "https://docs.python.org/3/library/abcdefghijklmnopqrstuvwxyzabcdefghijkl",
           "https://example.test/share/sensitive",
           "https://accounts.example.test/reset?key=secret",
           "https://127.0.0.1/private",
           "https://localhost/",
           "file:///private",
           "javascript:void(0)",
           "data:text/plain,private",
       }) {
    EXPECT_FALSE(CitationAddress(GURL(url))) << url;
  }
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ReadOnlyCitationsAreScoped) {
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(tab, R"JS(
    document.body.innerHTML = `
      <article>
        <a href="https://x.com/demo/status/20?private-marker#private-marker">1h</a>
        <p>Satellite launch</p>
        <a href="https://x.com/demo/status/20">Duplicate</a>
      </article>
      <article>
        <a href="https://x.com/demo/status/30">1h</a>
        <p>Booster recovery</p>
      </article>
      <a href="https://user:private-marker@x.com/demo/status/66">Credentials</a>
      <a href="https://x.com/messages/99">Private</a>
      <a href="https://internal.example/private-marker">Internal</a>
      <a hidden href="https://x.com/demo/status/40">Hidden</a>
      <div contenteditable><a href="https://x.com/demo/status/50">Editor</a></div>
      <iframe srcdoc='<a href="https://x.com/demo/status/60">Child</a>'></iframe>`;
  )JS"));
  auto panel = ShowOneTimeModelBridge(browser());
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  EXPECT_EQ(Call(peer, Tool("get_links")).FindBool("ok"), false);
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  Approve(panel.get(), peer);
  EXPECT_EQ(Call(peer, Tool("get_page_address")).FindBoolByDottedPath(
                "data.withheld"), true);
  EXPECT_EQ(Call(peer, Tool("get_page_address",
                           base::DictValue().Set("raw", true))).FindBool("ok"),
            false);
  base::DictValue links;
  ASSERT_TRUE(WaitForQuery([&] {
    links = Call(peer, Tool("get_links"));
    return Items(links) && Items(links)->size() == 2;
  })) << links;
  EXPECT_EQ(links.DebugString().find("private-marker"), std::string::npos);
  auto phrase = Call(peer, Tool("get_links",
                               base::DictValue().Set("query", "launch")));
  ASSERT_TRUE(Items(phrase));
  ASSERT_EQ(1u, Items(phrase)->size());
  EXPECT_EQ(*Items(phrase)->front().GetDict().FindString("url"),
            "https://x.com/demo/status/20");
  EXPECT_EQ(Items(phrase)->front().GetDict().FindInt("article"), 1);
  auto hidden = Call(peer, Tool("get_links",
                               base::DictValue().Set("query", "private-marker")));
  ASSERT_TRUE(Items(hidden));
  EXPECT_TRUE(Items(hidden)->empty());
  ASSERT_TRUE(content::ExecJs(tab, R"JS(
    document.body.replaceChildren();
    for (let i = 1; i <= 25; ++i) {
      const link = document.createElement("a");
      link.href = "https://x.com/demo/status/" + i;
      link.textContent = "post " + i;
      document.body.append(link);
    }
  )JS"));
  links = Call(peer, Tool("get_links"));
  ASSERT_TRUE(Items(links));
  ASSERT_EQ(24u, Items(links)->size());
  ASSERT_EQ(links.FindIntByDottedPath("data.next_offset"), 24);
  auto last = Call(peer, Tool("get_links", base::DictValue().Set("offset", 24)));
  ASSERT_TRUE(Items(last));
  ASSERT_EQ(1u, Items(last)->size());
  EXPECT_EQ(*Items(last)->front().GetDict().FindString("url"),
            "https://x.com/demo/status/25");
  EXPECT_FALSE(last.FindIntByDottedPath("data.next_offset"));
  ASSERT_TRUE(content::NavigateToURL(
      tab, embedded_test_server()->GetURL("/agent_navigation.html")));
  EXPECT_EQ(Call(peer, Tool("get_links")).FindBool("ok"), false);
  EXPECT_EQ(Call(peer, Tool("get_page_address")).FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, CitationRefIsFreshAndDoesNotAct) {
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(tab, R"JS(
    document.body.innerHTML = `
      <a onclick="window.clicked=true" href="https://x.com/demo/status/21?secret">Post</a>
      <a href="https://internal.example/private-marker">Blocked</a>
      <button>Not a link</button>`;
  )JS"));
  auto panel = ShowOneTimeModelBridge(browser());
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), kSiteInteraction));
  Approve(panel.get(), peer);
  base::DictValue controls;
  ASSERT_TRUE(WaitForQuery([&] {
    controls = Call(peer, Tool("find_controls"));
    return !Ref(controls, "Post").empty();
  }));
  const auto blocked = Call(
      peer, Tool("get_links", base::DictValue().Set("ref", Ref(controls, "Blocked"))));
  EXPECT_EQ(blocked.FindBoolByDottedPath("data.withheld"), true);
  EXPECT_EQ(blocked.DebugString().find("private-marker"), std::string::npos);
  auto ref = Ref(controls, "Post");
  auto resolve = [&] {
    return Call(peer, Tool("get_links", base::DictValue().Set("ref", ref)));
  };
  auto links = resolve();
  ASSERT_TRUE(Items(links));
  ASSERT_EQ(Items(links)->size(), 1u);
  EXPECT_EQ(*Items(links)->front().GetDict().FindString("url"),
            "https://x.com/demo/status/21");
  EXPECT_EQ(links.DebugString().find("secret"), std::string::npos);
  EXPECT_EQ(false, content::EvalJs(tab, "!!window.clicked"));
  EXPECT_EQ(Call(peer, Tool("get_links", base::DictValue()
                                            .Set("ref", ref)
                                            .Set("offset", 0))).FindBool("ok"),
            false);
  EXPECT_EQ(Call(peer, Tool("get_links", base::DictValue().Set(
                               "ref", Ref(controls, "Not a link")))).FindBool("ok"),
            false);
  ASSERT_TRUE(content::ExecJs(tab, R"JS(
    document.querySelector('a').href = "https://x.com/demo/status/22";
  )JS"));
  EXPECT_EQ(resolve().FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ReadOnlyWebsiteHasNoActivation) {
  auto panel = ShowOneTimeModelBridge(browser());
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  Approve(panel.get(), peer);
  base::DictValue result;
  ASSERT_TRUE(WaitForQuery([&] {
    result = Call(peer, Tool("outline_page"));
    return !Ref(result, "Model page ready").empty();
  }));
  auto ref = Ref(result, "Model page ready");
  EXPECT_EQ(
      Call(peer, Tool("activate_control", base::DictValue().Set("ref", ref)))
          .FindBool("ok"),
      false);
  ASSERT_TRUE(content::NavigateToURL(
      browser()->GetTabStripModel()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/agent_navigation.html")));
  EXPECT_EQ(Call(peer, Tool("outline_page")).FindBool("ok"), false);
  panel->GetWidget()->CloseNow();
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       TabSelectionUsesLatestLiveReference) {
  auto* strip = browser()->GetTabStripModel();
  auto* first = strip->GetActiveWebContents();
  const auto url = embedded_test_server()->GetURL("/agent_navigation.html");
  ASSERT_TRUE(AddTabAtIndexToBrowser(browser(), 1, url,
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL));
  auto* second = strip->GetActiveWebContents();
  ASSERT_NE(first, second);
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  base::SequenceBound<LocalPeer> peer(runner(), Endpoint(panel.get()));
  ASSERT_TRUE(Press(panel.get(), u"Tabs and folders in Personal"));
  ASSERT_TRUE(
      Press(panel.get(), u"List and switch between open tabs in this space"));
  ASSERT_TRUE(Press(panel.get(), u"Read the selected web page"));
  Approve(panel.get(), peer);
  EXPECT_EQ(Call(peer, Tool("list_folders")).FindBool("ok"), false);
  auto list = [&] { return Call(peer, Tool("list_tabs")); };
  auto select = [&](std::string ref) {
    return Call(peer, Tool("activate_tab",
                           base::DictValue().Set("ref", std::move(ref))))
        .FindBool("ok");
  };
  auto tabs = list();
  ASSERT_TRUE(tabs.FindList("data"));
  ASSERT_EQ(tabs.FindList("data")->size(), 2u);
  auto get_ref = [&](const base::DictValue& reply,
                     content::WebContents* tab) -> std::string {
    for (const auto& item : *reply.FindList("data")) {
      const auto& row = item.GetDict();
      if (row.FindString("id") &&
          *row.FindString("id") == TabIdentity::ExistingId(tab) &&
          row.FindString("ref")) {
        return *row.FindString("ref");
      }
    }
    return {};
  };
  auto old_ref = get_ref(tabs, first);
  ASSERT_FALSE(old_ref.empty());
  tabs = list();
  EXPECT_EQ(select(old_ref), false);
  EXPECT_EQ(select(get_ref(tabs, first)), true);
  EXPECT_EQ(strip->GetActiveWebContents(), first);
  EXPECT_EQ(Call(peer, Tool("outline_page")).FindBool("ok"), false);
  auto second_ref = get_ref(tabs, second);
  {
    auto hold = WorkspaceController::Get().PreventSwitchingDuringDrag();
    EXPECT_EQ(select(second_ref), false);
    EXPECT_EQ(strip->GetActiveWebContents(), first);
  }
  EXPECT_EQ(select(second_ref), true);
  EXPECT_EQ(strip->GetActiveWebContents(), second);
  panel->GetWidget()->CloseNow();
}

namespace {
// Each handshake publishes a new endpoint for the same grant. After a
// permission change wait for the replacement grant as well, or a test can
// pick up the previous grant's already queued invitation.
base::DictValue PairedEndpoint(Profile* profile,
                               const std::string& previous = {},
                               const std::string& previous_token = {}) {
  auto path = profile->GetPath().AppendASCII(
      "Personal Model Clients/codex/connection.json");
  base::DictValue record;
  EXPECT_TRUE(base::test::RunUntil([&] {
    base::ScopedAllowBlockingForTesting allow;
    std::string json;
    if (!base::ReadFileToString(path, &json)) {
      return false;
    }
    auto data = base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
    if (!data || !data->FindString("endpoint") || !data->FindString("token") ||
        *data->FindString("endpoint") == previous ||
        *data->FindString("token") == previous_token) {
      return false;
    }
    record = std::move(*data);
    return true;
  }));
  return record;
}
base::DictValue PairedHello(const std::string& token) {
  return Method("hello").Set(
      "params",
      base::DictValue().Set("protocol", 1).Set("pairing_token", token));
}
}  // namespace

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PairingBacksOffAndRecoversAfterPublicationFailure) {
  auto* profile = browser()->GetProfile();
  const auto parent = profile->GetPath().AppendASCII("Personal Model Clients");
  {
    base::ScopedAllowBlockingForTesting allow;
    ASSERT_TRUE(base::WriteFile(parent, "occupy the directory path"));
  }
  AuthorizeModelPairing(browser(), "codex", {});
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ModelPairingRetryDelayForTesting(browser(), "codex") >=
           base::Milliseconds(500);
  }));
  {
    base::ScopedAllowBlockingForTesting allow;
    ASSERT_TRUE(base::DeleteFile(parent));
  }
  auto record = PairedEndpoint(profile);
  ASSERT_TRUE(record.FindString("endpoint"));
  ASSERT_TRUE(record.FindString("token"));
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  EXPECT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  EXPECT_TRUE(ModelPairingRetryDelayForTesting(browser(), "codex").is_zero());
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       FollowAssistantLinkInBackground) {
  auto* strip = browser()->GetTabStripModel();
  auto* foreground = strip->GetActiveWebContents();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  const GURL start = embedded_test_server()->GetURL("/agent_flights.html");
  ASSERT_EQ(
      Call(peer, Tool("open_page", base::DictValue().Set("url", start.spec())))
          .FindBool("ok"),
      true);
  auto* task = strip->GetWebContentsAt(strip->count() - 1);
  ASSERT_NE(task, foreground);
  ASSERT_TRUE(content::ExecJs(task, R"JS(
    document.body.innerHTML = `
      <button>Not a link</button>
      <a href="/model_page.html?local-marker" target="_blank">Role details</a>
      <a href="javascript:void(0)">Unsupported link</a>`;
  )JS"));
  auto find = [&](std::string name) {
    return Ref(
        Call(peer, Tool("find_controls", base::DictValue().Set("query", name))),
        name);
  };
  auto follow = [&](const std::string& ref) {
    return Call(peer,
                Tool("open_page", base::DictValue().Set("link_ref", ref)));
  };
  const int count = strip->count();
  for (const auto* label : {"Not a link", "Unsupported link"}) {
    const auto ref = find(label);
    ASSERT_FALSE(ref.empty());
    EXPECT_EQ(follow(ref).FindBool("ok"), false);
  }
  auto ref = find("Role details");
  ASSERT_FALSE(ref.empty());
  ASSERT_TRUE(content::ExecJs(
      task, "document.querySelector('a').href = '/model_page.html?changed'"));
  EXPECT_EQ(follow(ref).FindBool("ok"), false);
  ASSERT_EQ(strip->count(), count);
  ref = find("Role details");
  auto result = follow(ref);
  ASSERT_EQ(result.FindBool("ok"), true) << result;
  EXPECT_EQ(result.DebugString().find("changed"), std::string::npos);
  ASSERT_EQ(strip->count(), count);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  EXPECT_EQ(task->GetLastCommittedURL(),
            start.Resolve("/model_page.html?changed"));
  EXPECT_EQ(follow(ref).FindBool("ok"), false);
  EXPECT_EQ(strip->count(), count);
  EXPECT_TRUE(task->GetController().CanGoBack());
  auto* next = task;
  ASSERT_TRUE(content::ExecJs(next, R"JS(
    document.body.innerHTML = `<button onclick="window.open('/model_page.html', 'details', 'width=420,height=360')">Open details</button>`;
  )JS"));
  auto popup = find("Open details");
  ASSERT_FALSE(popup.empty());
  ASSERT_EQ(
      Call(peer, Tool("activate_control", base::DictValue().Set("ref", popup)))
          .FindBool("ok"),
      true);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return strip->count() == count + 1; }));
  auto* child = strip->GetWebContentsAt(count);
  ASSERT_TRUE(content::WaitForLoadStop(child));
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  EXPECT_EQ(child->GetVisibility(), content::Visibility::HIDDEN);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ResumePlannedAssistantTab) {
  auto* strip = browser()->GetTabStripModel();
  const int count = strip->count();
  auto* foreground = strip->GetActiveWebContents();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  auto hello = Call(peer, PairedHello(*record.FindString("token")));
  ASSERT_EQ(hello.FindBoolByDottedPath("data.task_slots"), true);
  const auto start = embedded_test_server()->GetURL("/agent_flights.html");
  constexpr char a[] = "01234567-1234-4123-8123-012345678901";
  constexpr char b[] = "01234567-1234-4123-8123-012345678902";
  auto open = [&](const char* slot, bool separate = false) {
    auto args = base::DictValue().Set("url", start.spec()).Set("task_slot", slot);
    if (separate)
      args.Set("new_tab", true);
    return Call(peer, Tool("open_page", std::move(args))).FindBool("ok");
  };
  ASSERT_EQ(open("invalid"), false);
  ASSERT_EQ(open(a, true), true);
  auto* first = strip->GetWebContentsAt(count);
  ASSERT_TRUE(content::ExecJs(first, "window.existingDocument = true",
                              content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  auto page = Call(peer, Tool("page_preview", base::DictValue()));
  const auto stale = Ref(page, "Departure airport");
  ASSERT_FALSE(stale.empty());
  ASSERT_EQ(open(b, true), true);
  ASSERT_EQ(strip->count(), count + 2);
  EXPECT_FALSE(IsModelTaskTab(first));
  ASSERT_EQ(open(a), true);
  ASSERT_EQ(strip->count(), count + 2);
  EXPECT_TRUE(IsModelTaskTab(first));
  EXPECT_EQ(content::EvalJs(first, "window.existingDocument",
                            content::EXECUTE_SCRIPT_NO_USER_GESTURE),
            true);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  auto expired = Call(
      peer, Tool("activate_control", base::DictValue().Set("ref", stale)));
  EXPECT_EQ(expired.FindBool("ok"), false);
  // A stale click from another task must not claim a tab. Returning to
  // the same document after a history rewrite must not reload it.
  ASSERT_TRUE(content::ExecJs(first, "history.replaceState({}, '', location.href)",
                              content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  ASSERT_EQ(open(b), true);
  ASSERT_EQ(open(a), true);
  ASSERT_EQ(strip->count(), count + 2);
  EXPECT_EQ(content::EvalJs(first, "window.existingDocument",
                            content::EXECUTE_SCRIPT_NO_USER_GESTURE),
            true);
  ASSERT_EQ(open(b), true);
  strip->ActivateTabAt(strip->GetIndexOfWebContents(first));
  strip->ActivateTabAt(0);
  ASSERT_EQ(open(a), true);
  ASSERT_EQ(strip->count(), count + 3);
  EXPECT_FALSE(IsModelTaskTab(first));
  ASSERT_EQ(open(a, true), true);
  EXPECT_EQ(strip->count(), count + 4);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ReuseUntouchedAssistantTab) {
  auto* strip = browser()->GetTabStripModel();
  auto* foreground = strip->GetActiveWebContents();
  const int count = strip->count();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  const GURL start = embedded_test_server()->GetURL("/agent_flights.html");
  auto open = [&](const GURL& url, bool separate = false) {
    auto params = base::DictValue().Set("url", url.spec());
    if (separate) {
      params.Set("new_tab", true);
    }
    return Call(peer, Tool("open_page", std::move(params))).FindBool("ok");
  };
  ASSERT_EQ(open(start), true);
  ASSERT_EQ(strip->count(), count + 1);
  auto* first = strip->GetWebContentsAt(count);
  auto page = Call(peer, Tool("page_preview", base::DictValue()));
  const auto old_ref = Ref(page, "Departure airport");
  ASSERT_FALSE(old_ref.empty());
  const auto next = start.Resolve("/model_page.html?query=2");
  ASSERT_EQ(open(next), true);
  ASSERT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetWebContentsAt(count), first);
  EXPECT_EQ(first->GetLastCommittedURL(), next);
  EXPECT_TRUE(IsModelTaskTab(first));
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  ASSERT_EQ(open(next.Resolve("#section")), true);
  EXPECT_EQ(first->GetLastCommittedURL(), next.Resolve("#section"));
  // Selecting a tab even briefly claims it permanently.
  strip->ActivateTabAt(count);
  strip->ActivateTabAt(0);
  ASSERT_EQ(open(start), true);
  ASSERT_EQ(strip->count(), count + 2);
  EXPECT_EQ(first->GetLastCommittedURL(), next.Resolve("#section"));
  EXPECT_FALSE(IsModelTaskTab(first));

  EXPECT_EQ(
      Call(peer, Tool("fill_field",
                      base::DictValue().Set("ref", old_ref).Set("text", "SEA")))
          .FindBool("ok"),
      false);

  // Explicit comparison tabs are separate in both directions.
  ASSERT_EQ(open(next, true), true);
  ASSERT_EQ(strip->count(), count + 3);
  ASSERT_EQ(open(start), true);
  ASSERT_EQ(strip->count(), count + 4);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);

  // A 204 leaves Chromium displaying the previous document. It must not
  // satisfy reads for the new request, even on the same origin.
  ASSERT_EQ(open(start.Resolve("/nocontent")), false);
  EXPECT_EQ(Call(peer, Tool("outline_page", base::DictValue())).FindBool("ok"),
            false);
  EXPECT_EQ(strip->count(), count + 4);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PairedAssistantWorksInParkedSpace) {
  auto& workspace = WorkspaceController::Get();
  const auto personal = SpaceIdentity::GetId(browser());
  auto* personal_page = browser()->GetTabStripModel()->GetActiveWebContents();
  workspace.Create(browser(), "Work", true);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != browser(); }));
  auto* work = VisibleSpace();
  ASSERT_NE(browser()->GetProfile(), work->GetProfile());
  const auto work_id = SpaceIdentity::GetId(work);
  auto* strip = work->GetTabStripModel();
  auto* selected = strip->GetActiveWebContents();
  const int count = strip->count();
  AuthorizeModelPairing(work, "codex", "assistant-tabs");
  auto initial = PairedEndpoint(work->GetProfile());
  ASSERT_TRUE(UpdateModelManagement(work, "codex", "manage").empty());
  auto record =
      PairedEndpoint(work->GetProfile(), *initial.FindString("endpoint"));
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  workspace.Select(personal);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  auto request = [&](const char* path) {
    return Call(peer,
                Tool("open_page",
                     base::DictValue().Set(
                         "url", embedded_test_server()->GetURL(path).spec())));
  };
  auto read = [&] {
    return Call(
        peer, Tool("read_section",
                   base::DictValue().Set("query", "Only this selected page")));
  };
  EXPECT_EQ(read().FindBool("ok"), false);
  auto result = request("/model_page.html");
  ASSERT_EQ(result.FindBool("ok"), true) << result;
  ASSERT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetActiveWebContents(), selected);
  EXPECT_EQ(browser()->GetTabStripModel()->count(), 1);
  EXPECT_EQ(browser()->GetTabStripModel()->GetActiveWebContents(),
            personal_page);
  EXPECT_EQ(VisibleSpace(), browser());
  auto* task = strip->GetWebContentsAt(count);
  EXPECT_TRUE(IsModelTaskTab(task));
  EXPECT_EQ(task->GetBrowserContext(), work->GetProfile());
  EXPECT_EQ(read().FindBool("ok"), true);
  EXPECT_EQ(Call(peer, Tool("get_settings", base::DictValue())).FindBool("ok"),
            false);
  workspace.Select(work_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleSpace() == work; }));
  EXPECT_EQ(read().FindBool("ok"), true);
  EXPECT_EQ(Call(peer, Tool("get_settings", base::DictValue())).FindBool("ok"),
            true);
  workspace.Create(work, "Research", false);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return VisibleSpace() && VisibleSpace() != work; }));
  auto* research = VisibleSpace();
  ASSERT_EQ(research->GetProfile(), work->GetProfile());
  ASSERT_NE(SpaceIdentity::GetId(research), work_id);
  EXPECT_EQ(request("/agent_flights.html").FindBool("ok"), true);
  EXPECT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetWebContentsAt(count), task);
  EXPECT_EQ(research->GetTabStripModel()->count(), 1);
  EXPECT_EQ(VisibleSpace(), research);
  EXPECT_EQ(Call(peer, Tool("finish_task", base::DictValue()))
                .FindIntByDottedPath("data.closed"),
            1);
  EXPECT_EQ(strip->count(), count);
  EXPECT_EQ(strip->GetActiveWebContents(), selected);
  EXPECT_EQ(VisibleSpace(), research);
  ASSERT_EQ(request("/agent_flights.html").FindBool("ok"), true);
  auto controls =
      Call(peer, Tool("find_controls",
                      base::DictValue().Set("query", "Departure airport")));
  auto departure = Ref(controls, "Departure airport");
  ASSERT_FALSE(departure.empty());
  ASSERT_EQ(
      Call(peer,
           Tool("fill_field",
                base::DictValue().Set("ref", departure).Set("text", "SEA")))
          .FindBool("ok"),
      true);
  EXPECT_EQ(VisibleSpace(), research);
  EXPECT_EQ(strip->GetActiveWebContents(), selected);
  EXPECT_EQ(Call(peer, Tool("finish_task", base::DictValue()))
                .FindIntByDottedPath("data.closed"),
            0);
  EXPECT_EQ(strip->count(), count + 1);
  RevokeModelPairing(work, "codex");
  workspace.Select(personal);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return VisibleSpace() == browser(); }));
  CloseBrowserSynchronously(research);
  CloseBrowserSynchronously(work);
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, AssistantStaysInOriginalMirror) {
  auto& workspace = WorkspaceController::Get();
  auto* strip = browser()->GetTabStripModel();
  auto* first = strip->GetActiveWebContents();
  const int count = strip->count();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  auto open = [&](const char* path) {
    return Call(peer,
                Tool("open_page",
                     base::DictValue().Set(
                         "url", embedded_test_server()->GetURL(path).spec())))
        .FindBool("ok");
  };
  ASSERT_EQ(open("/model_page.html"), true);
  ASSERT_EQ(strip->count(), count + 1);
  auto* task = strip->GetWebContentsAt(count);
  ASSERT_TRUE(workspace.OpenMirror(browser()));
  auto* mirror = workspace.MirrorPeer(browser());
  ASSERT_TRUE(mirror);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return workspace.presented_browser() == mirror; }));
  auto* other = mirror->GetTabStripModel();
  auto* second = other->GetActiveWebContents();
  ASSERT_NE(second, task);
  ASSERT_EQ(open("/agent_flights.html"), true);
  ASSERT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetWebContentsAt(count), task);
  EXPECT_EQ(Call(peer, Tool("finish_task", base::DictValue()))
                .FindIntByDottedPath("data.closed"),
            1);
  EXPECT_EQ(strip->count(), count);
  EXPECT_EQ(strip->GetActiveWebContents(), first);
  EXPECT_EQ(other->count(), 1);
  EXPECT_EQ(other->GetActiveWebContents(), second);
  EXPECT_EQ(workspace.presented_browser(), mirror);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, AssistantTabCleanup) {
  auto* strip = browser()->GetTabStripModel();
  const int count = strip->count();
  auto* foreground = strip->GetActiveWebContents();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  auto open = [&](bool lookup = false) {
    auto args = base::DictValue().Set(
        "url", embedded_test_server()->GetURL("/model_page.html").spec());
    if (lookup) {
      args.Set("lookup", true);
    }
    return Call(peer, Tool("open_page", std::move(args))).FindBool("ok");
  };
  for (int i = 0; i < 5; ++i) {
    ASSERT_EQ(open(), true);
    ASSERT_EQ(strip->count(), count + 1);
    ASSERT_TRUE(content::ExecJs(strip->GetWebContentsAt(count),
                                "history.replaceState({}, '', '/explore?q=1')",
                                content::EXECUTE_SCRIPT_NO_USER_GESTURE));
  }
  ASSERT_EQ(open(true), true);
  ASSERT_EQ(open(true), true);
  ASSERT_EQ(strip->count(), count + 1);
  auto finish = [&]() {
    return Call(peer, Tool("finish_task", base::DictValue()))
        .FindIntByDottedPath("data.closed");
  };
  EXPECT_EQ(finish(), 1);
  EXPECT_EQ(finish(), 0);
  ASSERT_EQ(strip->count(), count);
  ASSERT_EQ(open(), true);
  ASSERT_EQ(
      Call(peer, Tool("open_page",
                      base::DictValue().Set(
                          "url",
                          embedded_test_server()->GetURL("/nocontent").spec())))
          .FindBool("ok"),
      false);
  EXPECT_EQ(finish(), 1);
  ASSERT_EQ(strip->count(), count);
  ASSERT_EQ(open(), true);
  auto* claimed = strip->GetWebContentsAt(count);
  strip->ActivateTabAt(count);
  strip->ActivateTabAt(0);
  EXPECT_EQ(finish(), 0);
  ASSERT_EQ(open(), true);
  ASSERT_EQ(strip->count(), count + 2);
  peer.Reset();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return strip->count() == count + 1; }));
  EXPECT_EQ(strip->GetWebContentsAt(count), claimed);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, LookupLifetimeAndDetach) {
  auto* strip = browser()->GetTabStripModel();
  auto* foreground = strip->GetActiveWebContents();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  const GURL start = embedded_test_server()->GetURL("/model_page.html");
  auto lookup = [&]() {
    auto result = Call(
        peer,
        Tool("open_page",
             base::DictValue().Set("url", start.spec()).Set("lookup", true)));
    auto* ticket = result.FindStringByDottedPath("data.read_ticket");
    return ticket ? *ticket : std::string();
  };
  auto finish = [&](const std::string& ticket) {
    return Call(peer,
                Tool("finish_read", base::DictValue().Set("ticket", ticket)))
        .FindBoolByDottedPath("data.closed");
  };
  const int count = strip->count();
  auto first = lookup();
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(finish("wrong"), false);
  EXPECT_EQ(finish(first), true);
  EXPECT_EQ(strip->count(), count);
  auto taken = lookup();
  ASSERT_FALSE(taken.empty());
  EXPECT_EQ(finish(first), false);
  strip->ActivateTabAt(count);
  strip->ActivateTabAt(0);
  EXPECT_EQ(finish(taken), false);
  auto* task = strip->GetWebContentsAt(count);
  EXPECT_TRUE(IsModelTaskTab(task));
  auto read = [&]() {
    return Call(peer, Tool("outline_page", base::DictValue())).FindBool("ok");
  };
  EXPECT_EQ(read(), true);
  auto detached = strip->DetachTabAtForInsertion(count);
  EXPECT_FALSE(IsModelTaskTab(task));
  strip->InsertDetachedTabAt(count, std::move(detached), ADD_NONE);
  EXPECT_EQ(read(), false);
  EXPECT_EQ(finish(taken), false);
  EXPECT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);

  // A Dandy pin is a saved organization node, not a native Chromium pin.
  auto pinned = lookup();
  ASSERT_FALSE(pinned.empty());
  auto* prefs = browser()->GetProfile()->GetPrefs();
  const auto space = SpaceIdentity::GetId(browser());
  auto* background = strip->GetWebContentsAt(count + 1);
  if (!IsModelTaskTab(background))
    background = strip->GetWebContentsAt(count);
  ASSERT_TRUE(IsModelTaskTab(background));
  ASSERT_TRUE(content::WaitForLoadStop(background));
  base::RunLoop().RunUntilIdle();
  auto id = TabIdentity::GetId(background);
  OrganizationModel model;
  std::string error;
  ASSERT_TRUE(ReadOrganization(prefs, space, &model, &error));
  ASSERT_TRUE(model.AdoptTab(id, &error));
  ASSERT_TRUE(model.SetSaved(id, true, &error));
  ASSERT_TRUE(WriteOrganization(prefs, space, model, &error));
  EXPECT_EQ(finish(pinned), false);
  EXPECT_EQ(strip->count(), count + 2);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ChatDraftsOnlyInActiveDialog) {
  auto* strip = browser()->GetTabStripModel();
  auto* foreground = strip->GetActiveWebContents();
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  auto url = embedded_test_server()->GetURL("/agent_drafts.html");
  ASSERT_EQ(Call(peer, Tool("open_page", base::DictValue().Set("url", url.spec())))
                .FindBool("ok"),
            true);
  auto* task = strip->GetWebContentsAt(strip->count() - 1);
  ASSERT_NE(task, foreground);
  ASSERT_TRUE(content::WaitForLoadStop(task));
  auto controls = [&]() {
    return Call(peer, Tool("find_controls", base::DictValue()));
  };
  auto click = [&](const std::string& ref) {
    return Call(peer, Tool("activate_control", base::DictValue().Set("ref", ref)))
        .FindBool("ok");
  };
  auto fill = [&](const std::string& ref) {
    return Call(peer, Tool("fill_field", base::DictValue()
                                            .Set("ref", ref)
                                            .Set("text", "Synthetic reply")))
        .FindBool("ok");
  };
  auto main = controls();
  const auto inline_ref = Ref(main, "Inline draft");
  ASSERT_FALSE(inline_ref.empty()) << main;
  ASSERT_EQ(click(Ref(main, "Open reply")), true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !Ref(controls(), "Post text", "Compose").empty();
  }));
  auto modal = controls();
  EXPECT_EQ(modal.DebugString().find("Background"), std::string::npos);
  EXPECT_EQ(modal.DebugString().find("private-marker"), std::string::npos);
  EXPECT_EQ(modal.DebugString().find("Hidden"), std::string::npos);
  EXPECT_EQ(modal.DebugString().find("Inert"), std::string::npos);
  for (auto* name : {"Reply", "Role alone", "Disabled", "Read only", "Existing",
                     "Account password", "Outer", "Inner"}) {
    EXPECT_TRUE(Ref(modal, name).empty()) << name << modal;
  }
  auto outline = Call(peer, Tool("outline_page", base::DictValue()));
  auto dialog_ref = Ref(outline, "Compose");
  ASSERT_FALSE(dialog_ref.empty()) << outline;
  auto read = Call(peer, Tool("read_section",
                              base::DictValue().Set("ref", dialog_ref)));
  EXPECT_NE(read.DebugString().find("Fictional Sender"), std::string::npos);
  EXPECT_EQ(read.DebugString().find("private-marker"), std::string::npos);
  EXPECT_EQ(read.DebugString().find("Background"), std::string::npos);
  EXPECT_EQ(fill(Ref(modal, "Lock before input")), true);
  EXPECT_EQ(fill(Ref(modal, "Disable on input")), true);
  EXPECT_EQ(fill(Ref(modal, "Redirect")), true);
  EXPECT_EQ(fill(Ref(modal, "Veto")), true);
  auto ref = Ref(modal, "Post text");
  auto alias = Ref(controls(), "Post text");
  ASSERT_FALSE(alias.empty());
  ASSERT_EQ(fill(ref), true);
  EXPECT_EQ(fill(alias), false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !Ref(controls(), "Reply").empty();
  }));
  EXPECT_EQ(content::EvalJs(task, "draft.textContent"), "Synthetic reply");
  EXPECT_EQ(content::EvalJs(task, "edits"), 1);
  EXPECT_EQ(content::EvalJs(task, R"(
    document.querySelector('#lock').getAttribute('aria-readonly') === 'true' &&
    document.querySelector('#disable').getAttribute('aria-disabled') === 'true' &&
    !document.querySelector('#lock').textContent &&
    !document.querySelector('#disable').textContent
  )"), true);
  EXPECT_EQ(content::EvalJs(task, "document.querySelector('#password').value"), "");
  EXPECT_EQ(content::EvalJs(task, "document.querySelector('#redirect').textContent"), "");
  EXPECT_EQ(content::EvalJs(task, "document.querySelector('#veto').textContent"), "");
  EXPECT_TRUE(Ref(controls(), "Post text").empty());
  auto search = Call(peer, Tool("read_section",
                                base::DictValue().Set("query", "Synthetic reply")));
  ASSERT_TRUE(Items(search));
  EXPECT_TRUE(Items(search)->empty());
  ASSERT_EQ(click(Ref(controls(), "Cancel")), true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !Ref(controls(), "Inline draft").empty();
  }));

  // An ARIA dialog may be outside main without an inert attribute. A fresh
  // snapshot must invalidate background references even without a click.
  auto background = controls();
  ASSERT_TRUE(content::ExecJs(task, R"(
    const overlay = document.createElement('div');
    overlay.id = 'test-overlay';
    overlay.setAttribute('role', 'dialog');
    overlay.setAttribute('aria-modal', 'true');
    overlay.setAttribute('aria-label', 'Overlay');
    overlay.innerHTML = '<button>Dismiss</button>';
    document.body.append(overlay);
    overlay.firstChild.focus();
  )"));
  auto preview = Call(peer, Tool("page_preview", base::DictValue()));
  ASSERT_FALSE(Ref(preview, "Dismiss").empty()) << preview;
  EXPECT_EQ(preview.DebugString().find("Background"), std::string::npos);
  EXPECT_EQ(fill(Ref(background, "Inline draft")), false);
  EXPECT_EQ(click(Ref(background, "Background action")), false);
  ASSERT_TRUE(content::ExecJs(
      task, "document.getElementById('test-overlay').remove()"));
  auto fresh = Ref(controls(), "Inline draft");
  ASSERT_FALSE(fresh.empty());
  ASSERT_EQ(fill(fresh), true);
  EXPECT_EQ(content::EvalJs(task, "document.querySelector('#inlineEditor').textContent"),
            "Synthetic reply");
  EXPECT_EQ(content::EvalJs(task, "actions + keys"), 0);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ChatStartsFlightSearchInBackgroundTab) {
  auto* strip = browser()->GetTabStripModel();
  auto* foreground = strip->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(foreground, GURL("chrome://newtab/")));
  AuthorizeModelPairing(browser(), "codex", "assistant-tabs");
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  auto open = [&](const std::string& url) {
    return Call(peer, Tool("open_page", base::DictValue().Set("url", url)));
  };
  auto read = [&] {
    return Call(peer, Tool("read_section",
                           base::DictValue().Set("query", "Flight quote")));
  };
  EXPECT_EQ(read().FindBool("ok"), false);
  const int count = strip->count();
  for (const auto* url :
       {"chrome://settings", "file:///tmp/file", "javascript:void(0)",
        "https://user:password@example.com"}) {
    EXPECT_EQ(open(url).FindBool("ok"), false);
  }
  EXPECT_EQ(strip->count(), count);
  const GURL url = embedded_test_server()->GetURL("/agent_flights.html");
  auto result = open(url.spec());
  ASSERT_EQ(result.FindBool("ok"), true) << result;
  ASSERT_EQ(strip->count(), count + 1);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  // A second chat cannot take over the first chat's tab.
  auto other_record =
      PairedEndpoint(browser()->GetProfile(), *record.FindString("endpoint"));
  base::SequenceBound<LocalPeer> other(
      runner(), base::FilePath(*other_record.FindString("endpoint")));
  ASSERT_EQ(Call(other, PairedHello(*other_record.FindString("token")))
                .FindBool("ok"),
            true);
  EXPECT_EQ(
      Call(other, Tool("find_controls", base::DictValue())).FindBool("ok"),
      false);
  auto* task = strip->GetWebContentsAt(strip->count() - 1);
  ASSERT_NE(task, foreground);
  auto find = [&](std::string name) {
    return Ref(
        Call(peer, Tool("find_controls", base::DictValue().Set("query", name))),
        name);
  };
  EXPECT_EQ(Call(other, Tool("page_preview", base::DictValue())).FindBool("ok"),
            false);
  ASSERT_TRUE(content::ExecJs(task, R"(
    const outside = document.createElement('button');
    outside.textContent = 'Outside main';
    document.body.prepend(outside);
    document.querySelector('input[type=password]').value = 'private-marker';
    for (let i = 0; i < 10; ++i) {
      const extra = document.createElement('button');
      extra.textContent = 'Extra ' + i;
      const paragraph = document.createElement('p');
      paragraph.textContent = 'Sample text '.repeat(32);
      document.querySelector('main').append(extra, paragraph);
    }
  )"));
  auto fields = Call(peer, Tool("page_preview", base::DictValue()));
  ASSERT_EQ(fields.FindBool("ok"), true) << fields;
  ASSERT_TRUE(Items(fields));
  EXPECT_EQ(Items(fields)->size(), 6u);
  const auto* excerpt = fields.FindDict("data")->FindList("excerpt");
  ASSERT_TRUE(excerpt);
  EXPECT_LE(excerpt->size(), 20u);
  size_t bytes = 0;
  for (const auto& fragment : *excerpt) {
    bytes += fragment.GetString().size();
  }
  EXPECT_GT(bytes, 0u);
  EXPECT_LE(bytes, 1024u);
  EXPECT_EQ(fields.FindDict("data")->FindBool("scan_limited"), true);
  EXPECT_EQ(fields.DebugString().find("private-marker"), std::string::npos);
  EXPECT_EQ(fields.DebugString().find("Outside main"), std::string::npos);
  EXPECT_TRUE(Ref(fields, "Account password").empty());
  auto fill = [&](std::string name, std::string text) {
    return Call(
        peer,
        Tool(
            "fill_field",
            base::DictValue().Set("ref", Ref(fields, name)).Set("text", text)));
  };
  auto departure = fill("Departure airport", "DEN");
  ASSERT_EQ(departure.FindBool("ok"), true) << departure;
  ASSERT_EQ(fill("Arrival airport", "SEA").FindBool("ok"), true);
  ASSERT_EQ(fill("Travel date", "2027-03-04").FindBool("ok"), true);
  ASSERT_EQ(Call(peer, Tool("activate_control",
                            base::DictValue().Set("ref", find("Find flights"))))
                .FindBool("ok"),
            true);
  auto rendered = content::EvalJs(task, R"(
      (async () => {
        for (let n = 0; n < 10 && !document.querySelector('#result').textContent; ++n)
          await new Promise(resolve => setTimeout(resolve, 50));
        return document.querySelector('#result').textContent;
      })())");
  EXPECT_EQ(rendered, "Flight quote: DEN to SEA on 2027-03-04");
  auto data = read();
  ASSERT_TRUE(Items(data)) << data;
  EXPECT_NE(Items(data)->DebugString().find("DEN to SEA on 2027-03-04"),
            std::string::npos)
      << data;
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  // Unnamed inputs in adjacent rows need context without exposing values.
  ASSERT_TRUE(content::ExecJs(task, R"(
    document.querySelector('main').innerHTML =
      '<form><table><tr><td>What is <input type=text value=private-marker> % of ' +
      '<input type=text></td><td>&nbsp; <input type=submit value=Calculate></td></tr>' +
      '<tr><td>Other row <input type=text></td><td><button>Calculate</button>' +
      '</td></tr></table></form>';
  )"));
  auto preview = Call(peer, Tool("page_preview", base::DictValue()));
  ASSERT_TRUE(Items(preview)) << preview;
  ASSERT_EQ(Items(preview)->size(), 5u);
  EXPECT_EQ(preview.DebugString().find("private-marker"), std::string::npos);
  auto unnamed = Call(
      peer, Tool("find_controls", base::DictValue().Set("query", "What is")));
  ASSERT_TRUE(Items(unnamed)) << unnamed;
  ASSERT_EQ(Items(unnamed)->size(), 3u);
  EXPECT_FALSE(Ref(unnamed, "Calculate").empty());
  for (size_t i = 0; i < 2; ++i) {
    const auto* context = (*Items(unnamed))[i].GetDict().FindString("context");
    ASSERT_TRUE(context);
    EXPECT_EQ(*context,
              i == 0 ? "What is [field] % of …" : "What is … % of [field]");
    const auto* hint = (*Items(preview))[i].GetDict().FindString("context");
    ASSERT_TRUE(hint);
    EXPECT_EQ(*hint, *context);
  }
  const auto old_ref = Ref(unnamed, "");
  const auto* second = (*Items(unnamed))[1].GetDict().FindString("ref");
  ASSERT_TRUE(second);
  ASSERT_FALSE(find("Calculate").empty());
  auto use_second = [&] {
    return Call(peer,
                Tool("fill_field",
                     base::DictValue().Set("ref", *second).Set("text", "30")));
  };
  ASSERT_EQ(use_second().FindBool("ok"), true);
  EXPECT_EQ(use_second().FindBool("ok"), false);
  ASSERT_FALSE(old_ref.empty());
  ASSERT_TRUE(content::ExecJs(task, R"(
    document.querySelector('td').firstChild.textContent = 'Changed ';
  )"));
  EXPECT_EQ(
      Call(peer, Tool("fill_field",
                      base::DictValue().Set("ref", old_ref).Set("text", "25")))
          .FindBool("ok"),
      false);
  ASSERT_TRUE(content::NavigateToURL(
      task, embedded_test_server()->GetURL("localhost", "/model_page.html")));
  EXPECT_EQ(read().FindBool("ok"), false);
  EXPECT_EQ(strip->GetActiveWebContents(), foreground);
  strip->CloseWebContentsAt(strip->GetIndexOfWebContents(task),
                            TabCloseTypes::CLOSE_NONE);
  EXPECT_EQ(read().FindBool("ok"), false);
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       ReadOnlyPairingCannotOpenOrFill) {
  auto* strip = browser()->GetTabStripModel();
  const int count = strip->count();
  AuthorizeModelPairing(browser(), "codex", {});
  auto record = PairedEndpoint(browser()->GetProfile());
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  EXPECT_EQ(Call(peer, Tool("page_preview", base::DictValue())).FindBool("ok"),
            false);
  EXPECT_EQ(Call(peer, Tool("open_page",
                            base::DictValue().Set(
                                "url", embedded_test_server()
                                           ->GetURL("/agent_flights.html")
                                           .spec())))
                .FindBool("ok"),
            false);
  EXPECT_EQ(
      Call(peer, Tool("fill_field", base::DictValue()
                                        .Set("text", "SEA")
                                        .Set("ref", std::string(36, 'a'))))
          .FindBool("ok"),
      false);
  EXPECT_EQ(strip->count(), count);
  RevokeModelPairing(browser(), "codex");
}
IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       InstalledClientsReconnectAndRevoke) {
  auto* profile = browser()->GetProfile();
  auto* contents = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(
      contents, embedded_test_server()->GetURL("/agent_navigation.html")));
  AuthorizeModelPairing(
      browser(), "codex",
      contents->GetPrimaryMainFrame()->GetLastCommittedOrigin().Serialize());
  auto record = PairedEndpoint(profile);
  ASSERT_TRUE(record.FindString("endpoint"));
  auto endpoint = *record.FindString("endpoint");
  base::SequenceBound<LocalPeer> first(runner(), base::FilePath(endpoint));
  EXPECT_EQ(Call(first, PairedHello("wrong")).FindBool("ok"), false);
  ASSERT_EQ(
      Call(first, PairedHello(*record.FindString("token"))).FindBool("ok"),
      true);
  auto lookup =
      Tool("read_section", base::DictValue().Set("query", "Standard"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    auto result = Call(first, lookup.Clone());
    return Items(result) && Items(result)->size() == 2;
  }));
  auto next = PairedEndpoint(profile, endpoint);
  ASSERT_TRUE(next.FindString("endpoint"));
  base::SequenceBound<LocalPeer> second(
      runner(), base::FilePath(*next.FindString("endpoint")));
  ASSERT_EQ(Call(second, PairedHello(*next.FindString("token"))).FindBool("ok"),
            true);
  auto found = Call(
      first,
      Tool("find_controls", base::DictValue().Set("query", "Account options")));
  auto ref = Ref(found, "Account options");
  ASSERT_FALSE(ref.empty());
  EXPECT_EQ(
      Call(second, Tool("activate_control", base::DictValue().Set("ref", ref)))
          .FindBool("ok"),
      false);
  ASSERT_EQ(
      Call(first, Tool("activate_control", base::DictValue().Set("ref", ref)))
          .FindBool("ok"),
      true);
  ASSERT_TRUE(content::NavigateToURL(
      contents,
      embedded_test_server()->GetURL("localhost", "/agent_navigation.html")));
  ASSERT_TRUE(base::test::RunUntil([&] {
    found = Call(first, Tool("find_controls", base::DictValue().Set(
                                                  "query", "Account options")));
    return Items(found) && !Items(found)->empty();
  }));
  auto* label = Items(found)->front().GetDict().FindString("name");
  ASSERT_TRUE(label);
  EXPECT_EQ(*label, "Account options");
  EXPECT_TRUE(Ref(found, "Account options").empty());
  EXPECT_EQ(
      Call(first, Tool("activate_control", base::DictValue().Set("ref", ref)))
          .FindBool("ok"),
      false);
  RevokeModelPairing(browser(), "codex");
  EXPECT_FALSE(HasModelPairing(browser(), "codex"));
  auto revoked = Call(second, lookup.Clone());
  EXPECT_NE(revoked.FindBool("ok"), true);
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PRE_InstalledApprovalSurvivesRestart) {
  AuthorizeModelPairing(browser(), "codex", {});
  ASSERT_TRUE(HasModelPairing(browser(), "codex"));
  ASSERT_TRUE(PairedEndpoint(browser()->GetProfile()).FindString("token"));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PairedReaderFollowsOnlyItsSpace) {
  auto* profile = browser()->GetProfile();
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  const auto space_id = SpaceIdentity::GetId(browser());
  AuthorizeModelPairing(browser(), "codex", {});
  const auto record = PairedEndpoint(profile);
  ASSERT_TRUE(record.FindString("endpoint"));
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  auto lookup = Tool("read_section",
                     base::DictValue().Set("query", "Only this selected page"));
  ASSERT_EQ(Call(peer, lookup.Clone()).FindBool("ok"), true);
  ASSERT_TRUE(content::NavigateToURL(
      tab, embedded_test_server()->GetURL("/model_page.html#pickup")));
  ASSERT_EQ(Call(peer, lookup.Clone()).FindBool("ok"), true);
  WorkspaceController::Get().Create(browser(), "Other paired reader QA", false);
  auto presented = [] {
    return WorkspaceController::Get().presented_browser();
  };
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return presented() && presented() != browser(); }));
  auto* other = presented();
  ASSERT_EQ(other->GetProfile(), profile);
  EXPECT_NE(SpaceIdentity::GetId(other), space_id);
  EXPECT_FALSE(UpdateModelPairing(other, "codex", "assistant-tabs").empty());
  auto denied = Call(peer, lookup.Clone());
  EXPECT_EQ(denied.FindBool("ok"), false);
  ASSERT_TRUE(denied.FindString("error"));
  EXPECT_NE(
      denied.FindString("error")->find(
          WorkspaceController::Get().SpaceForBrowser(browser()).DisplayName()),
      std::string::npos);
  EXPECT_EQ(denied.FindString("error")->find("Other paired reader QA"),
            std::string::npos);
  EXPECT_EQ(presented(), other);
  WorkspaceController::Get().Select(space_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return presented() == browser(); }));
  EXPECT_EQ(Call(peer, lookup.Clone()).FindBool("ok"), true);
  RevokeModelPairing(browser(), "codex");
  CloseBrowserSynchronously(other);
}
IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       InstalledApprovalSurvivesRestart) {
  ASSERT_TRUE(HasModelPairing(browser(), "codex"));
  auto record = PairedEndpoint(browser()->GetProfile());
  ASSERT_TRUE(record.FindString("endpoint"));
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    auto data = Call(
        peer, Tool("read_section",
                   base::DictValue().Set("query", "Only this selected page")));
    return Items(data) && !Items(data)->empty();
  }));
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  ASSERT_EQ(content::EvalJs(settings,
                            "modelControls.querySelector('#codex').ariaLabel"),
            "Revoke Codex");
  ASSERT_TRUE(content::ExecJs(settings,
                              "modelControls.querySelector('#codex').click()"));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !HasModelPairing(browser(), "codex"); }));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       PRE_ExpiredPairingIsNotRestored) {
  AuthorizeModelPairing(browser(), "codex", {});
  ScopedDictPrefUpdate saved(browser()->GetProfile()->GetPrefs(),
                             "personal.model_clients");
  ASSERT_TRUE(saved->FindDict("codex"));
  saved->FindDict("codex")->Set(
      "expires",
      (base::Time::Now() - base::Hours(1)).InSecondsFSinceUnixEpoch());
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, ExpiredPairingIsNotRestored) {
  EXPECT_FALSE(HasModelPairing(browser(), "codex"));
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  EXPECT_EQ(content::EvalJs(settings,
                            "modelControls.querySelector('#codex').ariaLabel"),
            "Connect Codex");
  EXPECT_EQ(
      content::EvalJs(settings, "modelControls.querySelector('#site').value"),
      "");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, PairedSpaceControlsAndUserUndo) {
  auto* profile = browser()->GetProfile();
  AuthorizeModelPairing(browser(), "codex", {});
  auto record = PairedEndpoint(profile);
  auto connect = [&] {
    base::SequenceBound<LocalPeer> peer(
        runner(), base::FilePath(*record.FindString("endpoint")));
    EXPECT_EQ(
        Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
        true);
    return peer;
  };
  auto peer = connect();
  auto update = [&] {
    return Tool("update_settings", base::DictValue()
                                       .Set("key", "smart_tab_names")
                                       .Set("expected", "off")
                                       .Set("value", "on"));
  };
  EXPECT_FALSE(Call(peer, Tool("get_settings")).FindBool("ok").value_or(true));
  EXPECT_FALSE(UpdateModelManagement(browser(), "codex", "all").empty());
  EXPECT_TRUE(UpdateModelManagement(browser(), "codex", "read").empty());
  record = PairedEndpoint(profile, *record.FindString("endpoint"),
                          *record.FindString("token"));
  ASSERT_TRUE(record.FindString("token"));
  EXPECT_NE(Call(peer, Tool("get_settings")).FindBool("ok"), true);
  peer = connect();
  auto read = Call(peer, Tool("get_settings"));
  ASSERT_TRUE(read.FindStringByDottedPath("data.settings.smart_tab_names"));
  EXPECT_EQ(*read.FindStringByDottedPath("data.settings.smart_tab_names"),
            "off");
  EXPECT_EQ(Call(peer, update()).FindBool("ok"), false);
  EXPECT_EQ(Call(peer, Tool("run_action",
                            base::DictValue().Set("action", "open_settings")))
                .FindBool("ok"),
            false);
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  ASSERT_TRUE(content::ExecJs(settings, R"(
   const level=modelControls.querySelector('#codex-settings');
   level.value='manage';level.dispatchEvent(new Event('change'));
 )"));
  record = PairedEndpoint(profile, *record.FindString("endpoint"),
                          *record.FindString("token"));
  ASSERT_TRUE(record.FindString("token"));
  EXPECT_NE(Call(peer, Tool("get_settings")).FindBool("ok"), true);
  peer = connect();
  EXPECT_EQ(
      Call(peer, Tool("update_settings", base::DictValue()
                                             .Set("key", "search_suggestions")
                                             .Set("expected", "off")
                                             .Set("value", "on")))
          .FindBool("ok"),
      false);
  EXPECT_EQ(Call(peer, Tool("run_action",
                            base::DictValue().Set(
                                "action", "chrome://settings/passwords")))
                .FindBool("ok"),
            false);
  auto* tabs = browser()->GetTabStripModel();
  for (const char* action : {"open_appearance", "open_about", "open_resources"}) {
    const int count = tabs->count();
    auto open = [&] {
      return Call(peer, Tool("run_action", base::DictValue().Set("action", action)));
    };
    EXPECT_EQ(open().FindBoolByDottedPath("data.opened_in_background"), true);
    EXPECT_EQ(tabs->GetActiveWebContents(), settings);
    EXPECT_EQ(open().FindBoolByDottedPath("data.already_open"), true);
    EXPECT_EQ(tabs->count(), count + 1);
  }
  auto wrote = Call(peer, update());
  ASSERT_TRUE(wrote.FindStringByDottedPath("data.change_id"));
  EXPECT_TRUE(
      WorkspaceController::Get().SpaceForBrowser(browser()).smart_tab_names);
  EXPECT_EQ(Call(peer, update()).FindBool("ok"), false);
  auto undo = [&](std::string id) {
    return Call(peer,
                Tool("undo_change", base::DictValue().Set("change_id", id)))
        .FindBool("ok");
  };
  EXPECT_EQ(undo("wrong"), false);
  EXPECT_EQ(undo(*wrote.FindStringByDottedPath("data.change_id")), true);
  EXPECT_FALSE(
      WorkspaceController::Get().SpaceForBrowser(browser()).smart_tab_names);
  EXPECT_EQ(Call(peer, update()).FindBool("ok"), true);
  ASSERT_TRUE(content::ExecJs(settings, R"(
   window.dispatchEvent(new Event('focus'));
 )"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(settings,
                           "!!modelControls.querySelector('details cr-button')")
        .ExtractBool();
  }));
  EXPECT_TRUE(UpdateModelManagement(browser(), "codex", "off").empty());
  ASSERT_TRUE(content::ExecJs(settings, R"(
   modelControls.querySelector('details cr-button').click();
 )"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !WorkspaceController::Get()
                .SpaceForBrowser(browser())
                .smart_tab_names;
  }));
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       UpdateAccessInSettingsPreservesExpiryAndRotatesPeer) {
  auto* profile = browser()->GetProfile();
  AuthorizeModelPairing(browser(), "codex", {});
  AuthorizeModelPairing(browser(), "claude", {});
  auto record = PairedEndpoint(profile);
  ASSERT_TRUE(record.FindString("endpoint"));
  base::SequenceBound<LocalPeer> peer(
      runner(), base::FilePath(*record.FindString("endpoint")));
  ASSERT_EQ(Call(peer, PairedHello(*record.FindString("token"))).FindBool("ok"),
            true);
  const auto before = ModelPairingSettings(browser());
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  ASSERT_FALSE(
      UpdateModelPairing(browser(), "codex", "https://unopened.example")
          .empty());
  ASSERT_TRUE(content::ExecJs(settings, R"(
    (async () => {
      const menu = modelControls.querySelector('#site');
      menu.value = 'assistant-tabs';
      menu.dispatchEvent(new Event('change'));
      await modelControls.host.updateComplete;
      modelControls.querySelector('#codex-update').click();
    })()
  )"));
  auto current = [&] { return ModelPairingSettings(browser()); };
  ASSERT_TRUE(base::test::RunUntil([&] {
    const auto state = current();
    auto* mode = state.FindStringByDottedPath("clients.codex.actions");
    return mode && *mode == "assistant-tabs";
  }));
  const auto after = current();
  EXPECT_EQ(before.FindDoubleByDottedPath("clients.codex.expires"),
            after.FindDoubleByDottedPath("clients.codex.expires"));
  EXPECT_EQ(*after.FindStringByDottedPath("clients.claude.actions"), "");
  EXPECT_NE(Call(peer, Tool("page_preview", base::DictValue())).FindBool("ok"),
            true);
  auto next = PairedEndpoint(profile, *record.FindString("endpoint"),
                             *record.FindString("token"));
  ASSERT_TRUE(next.FindString("token"));
  EXPECT_TRUE(*next.FindString("token") != *record.FindString("token"));
  EXPECT_TRUE(UpdateModelPairing(browser(), "codex", "").empty());
  const auto downgraded = current();
  EXPECT_EQ(*downgraded.FindStringByDottedPath("clients.codex.actions"), "");
  RevokeModelPairing(browser(), "codex");
  RevokeModelPairing(browser(), "claude");
  EXPECT_FALSE(
      UpdateModelPairing(browser(), "codex", "assistant-tabs").empty());
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, SettingsRestoresSelectedSite) {
  const auto origin =
      url::Origin::Create(embedded_test_server()->GetURL("/")).Serialize();
  AuthorizeModelPairing(browser(), "codex", origin);
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  EXPECT_EQ(
      content::EvalJs(settings, "modelControls.querySelector('#site').value"),
      origin);
  EXPECT_EQ(true, content::EvalJs(settings, R"(
    modelControls.querySelector('#siteDescription').textContent.includes(
      modelControls.querySelector('#site').value) &&
      !modelControls.querySelector('#codex-update')
  )"));
  RevokeModelPairing(browser(), "codex");
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest,
                       SettingsGuideDoesNotGrantAccess) {
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  EXPECT_EQ(true, content::EvalJs(settings, R"(
    (async () => {
      const root = modelControls;
      const example = () => root.querySelector('#example').textContent;
      const menu = root.querySelector('#site');
      if (menu.value || !example().includes('current tab') ||
          root.querySelectorAll('h2.step').length !== 3) return false;
      menu.value = 'assistant-tabs';
      menu.dispatchEvent(new Event('change'));
      await root.host.updateComplete;
      let copied = '';
      Object.defineProperty(navigator, 'clipboard', {
        configurable: true,
        value: {writeText: async text => { copied = text; }},
      });
      root.querySelector('#copy-example').click();
      await Promise.resolve();
      await root.host.updateComplete;
      return copied === example() && copied.includes('docs.python.org') &&
             root.querySelector('[role=status]').innerText.includes('Prompt copied') &&
             root.querySelector('#siteDescription').textContent.includes('sign-ins') &&
             root.querySelector('#copy-example').innerText.includes('Copy prompt');
    })()
  )"));
  EXPECT_FALSE(HasModelPairing(browser(), "codex"));
  EXPECT_FALSE(HasModelPairing(browser(), "claude"));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, SettingsOffersOnlyOpenWebSites) {
  const auto site = embedded_test_server()->GetURL("/");
  auto* settings = OpenModelSettings();
  ASSERT_TRUE(settings);
  EXPECT_EQ(content::EvalJs(settings,
                            "Array.from(modelControls.querySelector('#site')."
                            "options, o => o.value).join(',')"),
            ",assistant-tabs," + url::Origin::Create(site).Serialize());
  base::test::TestFuture<std::string> error;
  InstallModelPairing(browser(), "codex", "https://unopened.example",
                      error.GetCallback());
  EXPECT_FALSE(error.Get().empty());
  EXPECT_FALSE(HasModelPairing(browser(), "codex"));
}

IN_PROC_BROWSER_TEST_F(ModelBridgeBrowserTest, CopyOneTimePath) {
  auto* clipboard = ui::TestClipboard::CreateForCurrentThread();
  auto panel = ShowOneTimeModelBridge(browser());
  ASSERT_TRUE(panel);
  auto endpoint = Endpoint(panel.get());
  ASSERT_FALSE(endpoint.empty());
  ASSERT_TRUE(Press(panel.get(), u"Copy connection path"));
  base::test::TestFuture<std::u16string> copied;
  clipboard->ReadText(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                      copied.GetCallback());
  EXPECT_EQ(copied.Get(), endpoint.AsUTF16Unsafe());
  auto* field = static_cast<views::Textfield*>(
      Named(panel.get(), u"Local connection path"));
  ASSERT_TRUE(field);
  EXPECT_EQ(field->GetSelectedText(), field->GetText());
  panel->GetWidget()->CloseNow();
}

// External site access is enabled only by this opt-in manual test, in a fresh
// test profile. The driver obtains fresh browser consent for each document.
class WebsiteCorpusBrowserTest : public ModelBridgeBrowserTest {
  void SetUpInProcessBrowserTestFixture() override {
    if (base::CommandLine::ForCurrentProcess()->HasSwitch(
            "personal-corpus-live")) {
      host_resolver()->AllowDirectLookup("*");
    }
    ModelBridgeBrowserTest::SetUpInProcessBrowserTestFixture();
  }
};
IN_PROC_BROWSER_TEST_F(WebsiteCorpusBrowserTest, MANUAL_WebsiteCorpus) {
  auto* cmd = base::CommandLine::ForCurrentProcess();
  auto scratch = cmd->GetSwitchValuePath("personal-corpus-directory");
  GURL origin(cmd->GetSwitchValueASCII("personal-corpus-origin"));
  ASSERT_TRUE(scratch.IsAbsolute());
  ASSERT_EQ(origin.host(), "127.0.0.1");
  ASSERT_TRUE(origin.SchemeIs("http"));
  int count = 0;
  ASSERT_TRUE(base::StringToInt(
      cmd->GetSwitchValueASCII("personal-corpus-count"), &count));
  ASSERT_GT(count, 0);
  ASSERT_LE(count, 100);
  auto* tab = browser()->GetTabStripModel()->GetActiveWebContents();
  auto signal = [&](std::string name, std::string contents) {
    base::ScopedAllowBlockingForTesting allow;
    return base::WriteFile(scratch.AppendASCII(name), contents);
  };
  for (int i = 0; i < count; ++i) {
    std::string key = base::NumberToString(i);
    GURL target = origin.Resolve("/case/" + key);
    if (cmd->HasSwitch("personal-corpus-live")) {
      std::string url;
      {
        base::ScopedAllowBlockingForTesting allow;
        ASSERT_TRUE(base::ReadFileToStringWithMaxSize(
            scratch.AppendASCII("url-" + key), &url, 4096));
      }
      target = GURL(url);
      ASSERT_TRUE(target.SchemeIs("https"));
    }
    bool loaded;
    if (cmd->HasSwitch("personal-corpus-live")) {
      content::NavigateToURLBlockUntilNavigationsComplete(tab, target, 1);
      loaded = content::IsLastCommittedEntryOfPageType(
                   tab, content::PAGE_TYPE_NORMAL) &&
               tab->GetLastCommittedURL().SchemeIs("https");
    } else {
      loaded = content::NavigateToURL(
          tab, cmd->HasSwitch("personal-corpus-assistant-tabs")
                   ? GURL("about:blank")
                   : target);
    }
    if (!loaded) {
      ASSERT_TRUE(signal("ready-" + key, "unavailable"));
      continue;
    }
    base::WeakPtr<views::View> panel;
    const auto host = cmd->GetSwitchValueASCII("personal-corpus-pair-host");
    if (host.empty()) {
      panel = ShowOneTimeModelBridge(browser());
      ASSERT_TRUE(panel);
      auto endpoint = Endpoint(panel.get());
      ASSERT_TRUE(Press(panel.get(), u"Tabs and folders in Personal"));
      const char16_t* capability = cmd->HasSwitch("personal-corpus-read-only")
                                       ? u"Read the selected web page"
                                       : kSiteInteraction;
      ASSERT_TRUE(Press(panel.get(), capability));
      ASSERT_TRUE(signal("ready-" + key, endpoint.value()));
      ASSERT_TRUE(base::test::RunUntil([&] {
        return Named(panel.get(), u"Allow selected access")->GetEnabled();
      }));
      ASSERT_TRUE(Press(panel.get(), u"Allow selected access"));
    } else {
      ASSERT_FALSE(cmd->HasSwitch("personal-corpus-live"));
      ASSERT_TRUE(host == "codex" || host == "claude");
      // Exercise the real Connect button without writing to the developer's
      // host configuration. The driver gives this process a disposable home.
      auto env = base::Environment::Create();
      ASSERT_EQ(env->GetVar("HOME").value_or(""),
                scratch.AppendASCII("home").value());
      const auto config = host == "codex" ? env->GetVar("CODEX_HOME")
                                          : env->GetVar("CLAUDE_CONFIG_DIR");
      ASSERT_EQ(config.value_or(""),
                scratch.AppendASCII("host-config").value());
      auto bundle = cmd->GetSwitchValuePath("personal-corpus-pair-bundle");
      ASSERT_TRUE(bundle.IsAbsolute());
      ASSERT_TRUE(ExistsOnWorker(bundle.AppendASCII(
          "Contents/Resources/personal_model_bridge_mcp.py")));
      auto* settings = OpenModelSettings();
      ASSERT_TRUE(settings);
      if (!cmd->HasSwitch("personal-corpus-read-only")) {
        ASSERT_TRUE(content::ExecJs(
            settings, content::JsReplace(
                          "const site = modelControls.getElementById('site'); "
                          "site.value = $1; "
                          "site.dispatchEvent(new Event('change'));",
                          cmd->HasSwitch("personal-corpus-assistant-tabs")
                              ? "assistant-tabs"
                              : url::Origin::Create(target).Serialize())));
      }
      auto previous_bundle = base::apple::OuterBundlePath();
      base::apple::SetOverrideOuterBundlePath(bundle);
      auto pressed = content::ExecJs(
          settings,
          content::JsReplace("modelControls.getElementById($1).click()", host));
      const bool connected = pressed && base::test::RunUntil([&] {
                               return HasModelPairing(browser(), host);
                             });
      base::apple::SetOverrideOuterBundlePath(previous_bundle);
      ASSERT_TRUE(connected);
      auto* strip = browser()->GetTabStripModel();
      auto closing = settings->GetWeakPtr();
      strip->CloseWebContentsAt(strip->GetIndexOfWebContents(settings),
                                TabCloseTypes::CLOSE_NONE);
      ASSERT_TRUE(base::test::RunUntil([&] { return !closing; }));
      const int fixture_index = strip->GetIndexOfWebContents(tab);
      ASSERT_NE(fixture_index, TabStripModel::kNoTab);
      strip->ActivateTabAt(fixture_index);
      ASSERT_EQ(tab, strip->GetActiveWebContents());
      auto directory = browser()
                           ->GetProfile()
                           ->GetPath()
                           .AppendASCII("Personal Model Clients")
                           .AppendASCII(host);
      ASSERT_TRUE(base::test::RunUntil([&] {
        return ExistsOnWorker(directory.AppendASCII("connection.json"));
      }));
      ASSERT_TRUE(signal("ready-" + key, directory.value()));
    }
    auto done = scratch.AppendASCII("done-" + key);
    base::test::ScopedRunLoopTimeout deadline(FROM_HERE, base::Minutes(2));
    base::test::TestFuture<bool> wait;
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE, {base::MayBlock()},
        base::BindOnce(
            [](base::FilePath path) {
              auto until = base::TimeTicks::Now() + base::Seconds(110);
              while (base::TimeTicks::Now() < until) {
                if (base::PathExists(path)) {
                  return true;
                }
                base::PlatformThread::Sleep(base::Milliseconds(30));
              }
              return false;
            },
            done),
        wait.GetCallback());
    ASSERT_TRUE(wait.Get());
    if (panel) {
      panel->GetWidget()->CloseNow();
    } else {
      RevokeModelPairing(browser(), host);
    }
  }
}
}  // namespace personal
