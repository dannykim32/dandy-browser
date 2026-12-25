// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection.h"

#include <array>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/synchronization/lock.h"
#include "base/test/bind.h"
#include "base/test/simple_test_clock.h"
#include "base/test/test_future.h"
#include "base/threading/thread_restrictions.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_navigation_observer.h"
#include "crypto/hash.h"
#include "crypto/keypair.h"
#include "crypto/sign.h"
#include "net/base/mock_network_change_notifier.h"
#include "net/base/net_errors.h"
#include "net/dns/mock_host_resolver.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "personal/site_protection_updater.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace personal {
namespace {
using protection::Health;
using protection::Source;
using protection::Update;
using protection::Updater;

constexpr char kTestAddress[] = "site-warning.dandy.test";

// Signs lists with a key that exists only for the life of one test.
class Signer {
 public:
  Signer() : key_(crypto::keypair::PrivateKey::GenerateEd25519()) {}
  Updater::Key trusted() const { return {"test", key_.ToEd25519PublicKey()}; }

  std::string File(int64_t version,
                   int64_t collected,
                   const std::vector<std::string>& hosts) const {
    std::set<std::string> keys;
    for (const auto& host : hosts) {
      keys.insert(Prefix(host));
    }
    for (int i = 0; keys.size() < 100; ++i) {
      keys.insert(Prefix("filler" + base::NumberToString(i) + ".example.org"));
    }
    const std::string source =
        "source: Test " + std::string(64, 'a') + " https://list.test/\n";
    std::string payload = base::StrCat(
        {"DANDY-SITE-PROTECTION 1\nversion: ", base::NumberToString(version),
         "\ncollected: ", base::NumberToString(collected), "\nexpires: ",
         base::NumberToString(collected + 30 * protection::kDay),
         "\ncount: ", base::NumberToString(keys.size()), "\n", source, source,
         "notices: 25\n<script>notice</script>\n\n"});
    for (const auto& key : keys) {
      payload += key + "\n";
    }
    const auto signature = crypto::sign::Sign(crypto::sign::ED25519, key_,
                                              base::as_byte_span(payload));
    return base::StrCat({"signature: test ", base::HexEncodeLower(signature),
                         "\n", payload});
  }
  std::optional<Update> Open(std::string file, int64_t now) const {
    const auto key = trusted();
    const std::array<protection::TrustedKey, 1> keys{
        protection::TrustedKey{key.id, key.key}};
    return Update::Open(std::move(file), keys, {}, now,
                        &protection::VerifyEd25519);
  }

 private:
  static std::string Prefix(const std::string& host) {
    return base::HexEncodeLower(
        base::span(crypto::hash::Sha256(host)).first<16>());
  }
  const crypto::keypair::PrivateKey key_;
};

class SiteProtectionTest : public InProcessBrowserTest {
 public:
  SiteProtectionTest() { UseSoftwareCompositing(); }
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    // Tests set their own time, so an old snapshot cannot fail them.
    collected_ = BundledListDateForTesting();
    SetAge(base::Days(1));
    SetSiteProtectionForTesting(&clock_, std::nullopt);
  }
  void TearDownOnMainThread() override {
    SetSiteProtectionForTesting(nullptr, std::nullopt);
    InProcessBrowserTest::TearDownOnMainThread();
  }

 protected:
  // Time since the bundled list was collected.
  void SetAge(base::TimeDelta age) {
    clock_.SetNow(base::Time::FromTimeT(collected_) + age);
  }
  int64_t Now() { return clock_.Now().ToTimeT(); }
  content::WebContents* contents() {
    return browser()->GetTabStripModel()->GetActiveWebContents();
  }
  bool Blocked(const GURL& url) {
    content::TestNavigationObserver navigation(contents());
    const bool loaded = content::NavigateToURL(contents(), url);
    if (loaded) {
      return false;
    }
    EXPECT_EQ(net::ERR_BLOCKED_BY_CLIENT, navigation.last_net_error_code());
    EXPECT_EQ("Possible phishing site",
              content::EvalJs(contents(), "document.title"));
    return true;
  }
  bool HostBlocked(const std::string& host) {
    return Blocked(embedded_test_server()->GetURL(host, "/title1.html"));
  }

  base::SimpleTestClock clock_;
  int64_t collected_ = 0;
  Signer signer_;
};

IN_PROC_BROWSER_TEST_F(SiteProtectionTest, TestAddressDoesNotProveCoverage) {
  ASSERT_TRUE(embedded_test_server()->Start());
  EXPECT_EQ(Health::kActive, SiteProtectionStatus().health);
  EXPECT_TRUE(HostBlocked(kTestAddress));

  SetAge(base::Days(14));
  EXPECT_EQ(Health::kOutdated, SiteProtectionStatus().health);
  SetAge(base::Days(30) - base::Seconds(1));
  EXPECT_EQ(Health::kOutdated, SiteProtectionStatus().health);
  SetAge(base::Days(30));
  EXPECT_EQ(Health::kUnavailable, SiteProtectionStatus().health);
  EXPECT_TRUE(HostBlocked(kTestAddress));
  EXPECT_EQ(true, content::EvalJs(contents(),
                                  "document.body.textContent.includes('not a "
                                  "reported site')"));
  EXPECT_FALSE(HostBlocked("ordinary.example.org"));

  SetAge(-base::Days(1));
  EXPECT_EQ(Health::kActive, SiteProtectionStatus().health);
  SetAge(-base::Days(1) - base::Seconds(1));
  EXPECT_EQ(Health::kUnavailable, SiteProtectionStatus().health);
}

IN_PROC_BROWSER_TEST_F(SiteProtectionTest, UpdateBlocksOnlyExactHosts) {
  ASSERT_TRUE(embedded_test_server()->Start());
  EXPECT_FALSE(HostBlocked("reported.example.org"));
  auto update = signer_.Open(
      signer_.File(1, Now(),
                   {"reported.example.org", "xn--bcher-kva.example.org",
                    "s3.amazonaws.com", "co.uk", "127.0.0.1", "reported.unknown"}),
      Now());
  ASSERT_TRUE(update);
  InstallSiteProtectionUpdate(std::move(*update));
  EXPECT_EQ(Source::kUpdate, SiteProtectionStatus().source);

  // The first navigation after installation is already covered.
  EXPECT_TRUE(HostBlocked("reported.example.org"));
  // Provider text is shown as text.
  EXPECT_EQ(0, content::EvalJs(contents(),
                               "document.querySelectorAll('script').length"));
  EXPECT_EQ(true, content::EvalJs(contents(),
                                  "document.querySelector('pre').textContent."
                                  "includes('<script>notice</script>')"));
  EXPECT_TRUE(HostBlocked("REPORTED.Example.ORG"));
  EXPECT_TRUE(HostBlocked("reported.example.org."));
  EXPECT_TRUE(HostBlocked("b\xC3\xBC" "cher.example.org"));
  const auto target =
      embedded_test_server()->GetURL("reported.example.org", "/title1.html");
  EXPECT_TRUE(Blocked(embedded_test_server()->GetURL(
      "start.example.org", "/server-redirect?" + target.spec())));

  for (const char* host :
       {"sub.reported.example.org", "example.org", "other.example.org",
        "s3.amazonaws.com", "co.uk", "127.0.0.1", "reported.unknown"}) {
    EXPECT_FALSE(HostBlocked(host)) << host;
  }

  // Once the update and the bundled list have both aged out, nothing blocks.
  clock_.Advance(base::Days(30));
  EXPECT_EQ(Source::kNone, SiteProtectionStatus().source);
  EXPECT_FALSE(HostBlocked("reported.example.org"));
}

IN_PROC_BROWSER_TEST_F(SiteProtectionTest, OlderUpdateNeverHidesBundledList) {
  auto update =
      signer_.Open(signer_.File(9, collected_ - 60, {}), Now());
  ASSERT_TRUE(update);
  InstallSiteProtectionUpdate(std::move(*update));
  EXPECT_EQ(Source::kBundled, SiteProtectionStatus().source);
  EXPECT_EQ(collected_, SiteProtectionStatus().collected);
}

IN_PROC_BROWSER_TEST_F(SiteProtectionTest, SettingsShowsTheNavigationAnswer) {
  auto status = [&] {
    EXPECT_TRUE(content::NavigateToURL(contents(), GURL("about:blank")));
    EXPECT_TRUE(content::NavigateToURL(contents(),
                                       GURL("chrome://settings/efficiency")));
    return content::EvalJs(contents(), R"(
      (async () => {
        for (let n = 0; n < 200; ++n) {
          const text = document.querySelector('settings-ui')?.shadowRoot
              ?.querySelector('settings-main')?.shadowRoot
              ?.querySelector('dandy-efficiency-page')?.shadowRoot
              ?.querySelector('#protectionStatus')?.textContent.trim();
          if (text && !text.startsWith('Checking')) {
            return text;
          }
          await new Promise(resolve => setTimeout(resolve, 25));
        }
        return '';
      })()
    )").ExtractString();
  };
  EXPECT_TRUE(status().starts_with("Active. List collected "));
  SetAge(base::Days(20));
  EXPECT_TRUE(status().starts_with("Outdated but still in use. "));
  SetAge(base::Days(31));
  EXPECT_TRUE(status().starts_with("Unavailable. "));
}

// Runs the downloader against a loopback server with an in-memory response.
class SiteProtectionUpdaterTest : public SiteProtectionTest {
 public:
  void SetUpOnMainThread() override {
    SiteProtectionTest::SetUpOnMainThread();
    base::ScopedAllowBlockingForTesting allow;
    ASSERT_TRUE(directory_.CreateUniqueTempDir());
    server_.RegisterRequestHandler(base::BindLambdaForTesting(
        [&](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          base::AutoLock lock(lock_);
          requests_.push_back(request);
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_code(code_);
          response->set_content(body_);
          response->AddCustomHeader("Set-Cookie", "track=1; Max-Age=9999");
          if (code_ == net::HTTP_FOUND) {
            response->AddCustomHeader("Location", "/elsewhere");
          }
          return response;
        }));
    ASSERT_TRUE(server_.Start());
    Restart();
  }
  void TearDownOnMainThread() override {
    updater_.reset();
    SiteProtectionTest::TearDownOnMainThread();
  }

 protected:
  void Serve(std::string body, net::HttpStatusCode code = net::HTTP_OK) {
    base::AutoLock lock(lock_);
    body_ = std::move(body);
    code_ = code;
  }
  std::vector<net::test_server::HttpRequest> Requests() {
    base::AutoLock lock(lock_);
    return requests_;
  }
  // Forgets everything in memory, as a browser restart would. Returns whether a
  // saved list was installed.
  bool Restart() {
    SetSiteProtectionForTesting(&clock_, std::nullopt);
    Updater::Config config;
    config.url = server_.GetURL("/list");
    config.keys.push_back(signer_.trusted());
    config.directory = directory_.GetPath();
    updater_ = std::make_unique<Updater>(
        std::move(config), g_browser_process->shared_url_loader_factory(),
        &clock_, base::BindRepeating(&InstallSiteProtectionUpdate));
    base::test::TestFuture<bool> loaded;
    updater_->Start(loaded.GetCallback());
    return loaded.Get();
  }
  Updater::Outcome Fetch() {
    base::test::TestFuture<Updater::Outcome> done;
    updater_->FetchForTesting(done.GetCallback());
    return done.Get();
  }
  base::FilePath Saved(const char* name) {
    return directory_.GetPath().Append(name);
  }

  base::ScopedTempDir directory_;
  std::unique_ptr<Updater> updater_;

 private:
  net::EmbeddedTestServer server_;
  base::Lock lock_;
  std::string body_;
  net::HttpStatusCode code_ = net::HTTP_OK;
  std::vector<net::test_server::HttpRequest> requests_;
};

IN_PROC_BROWSER_TEST_F(SiteProtectionUpdaterTest, RequestRevealsNoBrowsing) {
  ASSERT_TRUE(embedded_test_server()->Start());
  ASSERT_FALSE(HostBlocked("private-visit.example.org"));
  Serve(signer_.File(1, Now(), {"reported.example.org"}));
  EXPECT_EQ(Updater::Outcome::kInstalled, Fetch());
  EXPECT_TRUE(HostBlocked("reported.example.org"));
  EXPECT_EQ(Updater::Outcome::kUnchanged, Fetch());

  const auto requests = Requests();
  ASSERT_EQ(2u, requests.size());
  for (const auto& request : requests) {
    EXPECT_EQ("/list", request.relative_url);
    EXPECT_TRUE(request.content.empty());
    for (const char* name : {"Cookie", "Referer", "Authorization", "Origin",
                             "If-None-Match", "If-Modified-Since"}) {
      EXPECT_FALSE(request.headers.contains(name)) << name;
    }
    EXPECT_EQ("DandyBrowser-SiteProtection", request.headers.at("User-Agent"));
    EXPECT_EQ(std::string::npos, request.all_headers.find("example.org"));
  }
  // The second request carries nothing learned from the first.
  EXPECT_EQ(requests[0].all_headers, requests[1].all_headers);
}

IN_PROC_BROWSER_TEST_F(SiteProtectionUpdaterTest, BadResponsesKeepGoodList) {
  const auto good = signer_.File(5, Now(), {"reported.example.org"});
  Serve(good);
  ASSERT_EQ(Updater::Outcome::kInstalled, Fetch());

  auto tampered = signer_.File(6, Now(), {});
  tampered[tampered.size() - 2] ^= 1;
  const std::vector<std::string> bad = {
      "", "<html>", tampered, good.substr(0, good.size() / 2),
      Signer().File(6, Now(), {}),  // Another key with the same ID.
      signer_.File(4, Now(), {}),   // Rollback.
      signer_.File(6, Now() - 30 * protection::kDay, {}),
      signer_.File(6, Now() + 2 * protection::kDay, {}),
      std::string(protection::kMaxUpdateBytes + 1, 'a')};
  for (size_t i = 0; i < bad.size(); ++i) {
    Serve(bad[i]);
    EXPECT_EQ(Updater::Outcome::kFailed, Fetch()) << i;
    EXPECT_EQ(Source::kUpdate, SiteProtectionStatus().source) << i;
    // Repeated failures wait longer, up to a limit.
    EXPECT_GE(updater_->NextDelayForTesting(), base::Minutes(10)) << i;
    EXPECT_LE(updater_->NextDelayForTesting(), base::Hours(12)) << i;
  }
  Serve(signer_.File(6, Now(), {}), net::HTTP_INTERNAL_SERVER_ERROR);
  EXPECT_EQ(Updater::Outcome::kFailed, Fetch());
  Serve("", net::HTTP_FOUND);
  EXPECT_EQ(Updater::Outcome::kFailed, Fetch());
  for (const auto& request : Requests()) {
    EXPECT_NE("/elsewhere", request.relative_url);
  }
  // The saved copy survived all of it.
  EXPECT_TRUE(Restart());
  EXPECT_EQ(Source::kUpdate, SiteProtectionStatus().source);
}

IN_PROC_BROWSER_TEST_F(SiteProtectionUpdaterTest, RestartAndInterruptedWrites) {
  const auto first = signer_.File(5, Now(), {});
  const auto second = signer_.File(6, Now(), {});
  Serve(first);
  ASSERT_EQ(Updater::Outcome::kInstalled, Fetch());
  base::ScopedAllowBlockingForTesting allow;

  // Stopped after saving the new list but before saving its version.
  ASSERT_TRUE(base::WriteFile(Saved("list"), second));
  EXPECT_TRUE(Restart());
  std::string floor;
  ASSERT_TRUE(base::ReadFileToString(Saved("floor"), &floor));
  EXPECT_EQ("test 6", floor);

  // An older saved list is refused after a restart, saved or served.
  ASSERT_TRUE(base::WriteFile(Saved("list"), first));
  EXPECT_FALSE(Restart());
  EXPECT_EQ(Source::kBundled, SiteProtectionStatus().source);
  Serve(first);
  EXPECT_EQ(Updater::Outcome::kFailed, Fetch());

  // A damaged copy falls back to the bundled list, then the same version can
  // be downloaded again.
  ASSERT_TRUE(base::WriteFile(Saved("list"), second.substr(0, 500)));
  EXPECT_FALSE(Restart());
  EXPECT_EQ(Source::kBundled, SiteProtectionStatus().source);
  Serve(second);
  EXPECT_EQ(Updater::Outcome::kInstalled, Fetch());
}

IN_PROC_BROWSER_TEST_F(SiteProtectionUpdaterTest, OfflineMakesNoRequest) {
  Serve(signer_.File(1, Now(), {}));
  {
    net::NetworkChangeNotifier::DisableForTest disable;
    auto network = net::test::MockNetworkChangeNotifier::Create();
    network->SetConnectionType(net::NetworkChangeNotifier::CONNECTION_NONE);
    EXPECT_EQ(Updater::Outcome::kOffline, Fetch());
  }
  EXPECT_TRUE(Requests().empty());
  EXPECT_EQ(Source::kBundled, SiteProtectionStatus().source);
  EXPECT_EQ(Updater::Outcome::kInstalled, Fetch());
}
}  // namespace
}  // namespace personal
