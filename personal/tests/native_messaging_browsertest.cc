// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/files/file_util.h"
#include "base/json/json_writer.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "base/values.h"
#include "chrome/browser/extensions/api/messaging/native_messaging_test_util.h"
#include "chrome/browser/extensions/chrome_test_extension_loader.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/common/extension.h"
#include "extensions/test/test_extension_dir.h"
#include "personal/identity.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"

namespace personal {
namespace {
BrowserWindowInterface* VisibleOwner() {
  BrowserWindowInterface* result = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* browser) {
        if (browser->GetWindow()->IsVisible())
          result = browser;
        return true;
      });
  return result;
}

class NativeMessagingBrowserTest : public InProcessBrowserTest {
 public:
  NativeMessagingBrowserTest() { UseSoftwareCompositing(); }
};

IN_PROC_BROWSER_TEST_F(NativeMessagingBrowserTest,
                       PortAndStorageKeepTheirOwnerAcrossSpaceSwitch) {
  auto& controller = WorkspaceController::Get();
  auto* personal = browser();
  const auto personal_id = SpaceIdentity::GetId(personal);
  controller.Create(personal, "Native Work", true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleOwner() &&
           VisibleOwner()->GetProfile() != personal->GetProfile();
  }));
  auto* work = VisibleOwner();
  const auto work_id = SpaceIdentity::GetId(work);

  extensions::TestExtensionDir directory;
  directory.WriteManifest(R"({"manifest_version":3,"name":"Native QA",
      "version":"1.0","permissions":["nativeMessaging","storage"]})");
  directory.WriteFile(FILE_PATH_LITERAL("page.html"),
                      "<title>Native QA</title>");
  extensions::ChromeTestExtensionLoader loader(work->GetProfile());
  auto extension = loader.LoadExtension(directory.UnpackedPath());
  ASSERT_TRUE(extension);
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(personal->GetProfile())
                   ->enabled_extensions()
                   .Contains(extension->id()));

  // Only temporary test lookup paths are overridden. Reuse Chromium's stdio
  // echo executable, authorizing only this generated extension's origin.
  extensions::ScopedTestNativeMessagingHost host;
  ASSERT_NO_FATAL_FAILURE(host.RegisterTestHost(/*user_level=*/true));
  {
    base::ScopedAllowBlockingForTesting allow_blocking;
    auto manifest =
        base::DictValue()
            .Set("name", host.kHostName)
            .Set("description", "Synthetic native messaging QA")
            .Set("type", "stdio")
            .Set("path", host.temp_dir().AppendASCII("echo.py").value())
            .Set("allowed_origins",
                 base::ListValue().Append(extension->url().spec()));
    auto json = base::WriteJson(manifest);
    ASSERT_TRUE(json);
    ASSERT_TRUE(base::WriteFile(
        host.temp_dir().AppendASCII(std::string(host.kHostName) + ".json"),
        *json));
  }
  auto* contents = work->GetTabStripModel()->GetActiveWebContents();
  const auto page = extension->GetResourceURL("page.html");
  ASSERT_TRUE(content::NavigateToURL(contents, page));
  ASSERT_TRUE(content::ExecJs(contents, R"(
    (async () => {
      await chrome.storage.local.set({nativeMarker:'work'});
      globalThis.nativePort = chrome.runtime.connectNative('com.google.chrome.test.echo');
      globalThis.echo = (marker) => new Promise((resolve, reject) => {
        const receive = r => { nativePort.onMessage.removeListener(receive); resolve(r); };
        nativePort.onMessage.addListener(receive);
        nativePort.onDisconnect.addListener(() => reject(chrome.runtime.lastError?.message || 'disconnected'));
        nativePort.postMessage({marker});
      });
    })()
    )"));
  EXPECT_EQ(1, content::EvalJs(contents, "echo('before').then(r => r.id)"));

  controller.Create(work, "Native Research", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return VisibleOwner() && SpaceIdentity::GetId(VisibleOwner()) != work_id;
  }));
  auto* shared = VisibleOwner();
  ASSERT_EQ(shared->GetProfile(), work->GetProfile());
  auto* shared_contents = shared->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(shared_contents, page));
  EXPECT_EQ("work", content::EvalJs(shared_contents,
                                    "chrome.storage.local.get('nativeMarker')."
                                    "then(r => r.nativeMarker)"));
  EXPECT_EQ("shared", content::EvalJs(shared_contents, R"(
      new Promise(resolve => chrome.runtime.sendNativeMessage(
        'com.google.chrome.test.echo', {marker:'shared'}, r =>
          resolve(chrome.runtime.lastError?.message || r.echo.marker)))
    )"));

  controller.Select(personal_id);
  ASSERT_TRUE(base::test::RunUntil([&] { return VisibleOwner() == personal; }));
  // The hidden Work page still uses its existing port, not a recreated host.
  EXPECT_EQ(2, content::EvalJs(contents, "echo('hidden').then(r => r.id)"));
  EXPECT_FALSE(extensions::ExtensionRegistry::Get(personal->GetProfile())
                   ->enabled_extensions()
                   .Contains(extension->id()));
  content::WebContentsDestroyedWatcher destroyed(contents);
  CloseBrowserSynchronously(work);
  destroyed.Wait();
  EXPECT_EQ(VisibleOwner(), personal);
  // Shared Research still has its own extension document after Work closes.
  EXPECT_EQ("after-close", content::EvalJs(shared_contents, R"(
      new Promise(resolve => chrome.runtime.sendNativeMessage(
        'com.google.chrome.test.echo', {marker:'after-close'}, r =>
          resolve(chrome.runtime.lastError?.message || r.echo.marker)))
    )"));
}
}  // namespace
}  // namespace personal
