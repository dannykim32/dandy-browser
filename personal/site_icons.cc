// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_icons.h"

#include <algorithm>
#include <deque>
#include <memory>
#include <optional>
#include <set>
#include <utility>

#include "base/containers/span.h"
#include "base/functional/bind.h"
#include "base/hash/hash.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_number_conversions.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_observer.h"
#include "components/favicon/core/favicon_service.h"
#include "content/public/browser/storage_partition.h"
#include "net/base/load_flags.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "net/traffic_annotation/network_traffic_annotation.h"
#include "personal/workspace.h"
#include "services/data_decoder/public/cpp/data_decoder.h"
#include "services/data_decoder/public/cpp/decode_image.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "services/network/public/cpp/simple_url_loader.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/image/image.h"

namespace personal {
namespace {
const char kIconsKey = 0;
constexpr size_t kMaxHosts = 512;
constexpr auto kType = favicon_base::IconType::kFavicon;

bool Allowed(Profile* profile, const std::string& space) {
  for (const auto& s : WorkspaceController::Get().Spaces()) {
    if (s.id == space)
      return s.fetch_site_icons &&
             s.profile_directory ==
                 profile->GetPath().BaseName().AsUTF8Unsafe();
  }
  return false;
}

class Icons final : public base::SupportsUserData::Data,
                    public ProfileObserver {
 public:
  static Icons* Get(Profile* profile) {
    if (!profile || !profile->IsRegularProfile() || profile->IsOffTheRecord() ||
        profile->ShutdownStarted())
      return nullptr;
    if (!profile->GetUserData(&kIconsKey))
      profile->SetUserData(&kIconsKey, std::make_unique<Icons>(profile));
    return static_cast<Icons*>(profile->GetUserData(&kIconsKey));
  }

  explicit Icons(Profile* profile) : profile_(profile) {
    observation_.Observe(profile);
  }

  void Import(std::vector<ImportedSiteIcon> icons) {
    for (auto& icon : icons) {
      if (icon.page.SchemeIsHTTPOrHTTPS() && !icon.bytes.empty())
        jobs_.push_back({std::move(icon), {}});
    }
    Start();
  }

  void Fetch(const std::string& space, const GURL& page) {
    using namespace net::registry_controlled_domains;
    if (!page.is_valid() || !page.SchemeIs("https") || page.has_port() ||
        page.has_username() || page.has_password() || page.HostIsIPAddress() ||
        !HostHasRegistryControlledDomain(page.host(),
                                         EXCLUDE_UNKNOWN_REGISTRIES,
                                         INCLUDE_PRIVATE_REGISTRIES) ||
        space.empty() || attempted_.size() >= kMaxHosts ||
        !attempted_.emplace(page.host()).second)
      return;
    // Keep the saved path, query and fragment out of the request and queue.
    jobs_.push_back({{page.DeprecatedGetOriginAsURL(), {}}, space});
    Start();
  }

  void Cancel(const std::string& space) {
    if (space.empty())
      return;
    if (busy_ && jobs_.front().space == space) {
      weak_.InvalidateWeakPtrs();
      loader_.reset();
      busy_ = false;
    }
    std::erase_if(jobs_, [&](const Job& job) {
      if (job.space != space)
        return false;
      attempted_.erase(std::string(job.icon.page.host()));
      return true;
    });
    Start();
  }

  base::RepeatingCallbackList<void(const GURL&)> changed;

 private:
  struct Job {
    ImportedSiteIcon icon;
    std::string space;  // Empty for local import.
  };

  void OnProfileWillBeDestroyed(Profile*) override {
    observation_.Reset();
    weak_.InvalidateWeakPtrs();
    loader_.reset();
    jobs_.clear();
    busy_ = false;
  }

  void Start() {
    if (busy_)
      return;
    while (!jobs_.empty() && !jobs_.front().space.empty() &&
           !Allowed(profile_, jobs_.front().space)) {
      attempted_.erase(std::string(jobs_.front().icon.page.host()));
      jobs_.pop_front();
    }
    if (jobs_.empty())
      return;
    busy_ = true;
    const auto& job = jobs_.front();
    if (job.space.empty()) {
      Decode(job.icon.bytes);
      return;
    }
    auto request = std::make_unique<network::ResourceRequest>();
    request->url = job.icon.page.Resolve("/favicon.ico");
    request->credentials_mode = network::mojom::CredentialsMode::kOmit;
    request->redirect_mode = network::mojom::RedirectMode::kError;
    request->load_flags =
        net::LOAD_DO_NOT_SAVE_COOKIES | net::LOAD_DISABLE_CACHE;
    request->skip_service_worker = true;
    constexpr auto annotation =
        net::DefineNetworkTrafficAnnotation("dandy_saved_site_icon", R"(
      semantics {
        sender: "Dandy saved site icons"
        description: "Request the public favicon of a saved HTTPS site missing a local icon."
        trigger: "A saved sidebar item is displayed in a Space with icon fetching enabled."
        data: "Site origin and fixed /favicon.ico path. No saved page path or credentials."
        destination: WEBSITE
      }
      policy {
        cookies_allowed: NO
        setting: "Fetch missing icons from sites in the Space menu. Off by default."
        policy_exception_justification: "User-initiated, optional per-Space feature."
      })");
    loader_ = network::SimpleURLLoader::Create(std::move(request), annotation);
    // SimpleURLLoader follows redirects itself if the network service passes
    // one through. Never forward an icon request to another path or origin.
    loader_->SetOnRedirectCallback(
        base::BindRepeating(&Icons::RejectRedirect, weak_.GetWeakPtr()));
    loader_->SetTimeoutDuration(base::Seconds(5));
    loader_->DownloadToString(
        profile_->GetDefaultStoragePartition()
            ->GetURLLoaderFactoryForBrowserProcess()
            .get(),
        base::BindOnce(&Icons::Downloaded, weak_.GetWeakPtr()), 128 * 1024);
  }

  void RejectRedirect(const GURL&,
                      const net::RedirectInfo&,
                      const network::mojom::URLResponseHead&,
                      std::vector<std::string>*) {
    loader_.reset();
    Finish(false);
  }

  void Downloaded(std::optional<std::string> body) {
    loader_.reset();
    if (!body || body->empty()) {
      Finish(false);
      return;
    }
    Decode(base::as_byte_span(*body));
  }

  void Decode(base::span<const uint8_t> bytes) {
    data_decoder::DecodeImage(
        &decoder_, bytes, data_decoder::mojom::ImageCodec::kDefault, true,
        256 * 1024, gfx::Size(32, 32),
        base::BindOnce(&Icons::Decoded, weak_.GetWeakPtr()));
  }

  void Decoded(const SkBitmap& bitmap) {
    auto* service = FaviconServiceFactory::GetForProfile(
        profile_, ServiceAccessType::EXPLICIT_ACCESS);
    if (!service || bitmap.drawsNothing() || bitmap.width() > 256 ||
        bitmap.height() > 256) {
      Finish(false);
      return;
    }
    const GURL& page = jobs_.front().icon.page;
    // On-demand icons survive restart, without creating a history visit or
    // overriding a fresh icon acquired during navigation.
    GURL icon_url = page.Resolve("/favicon.ico");
    if (jobs_.front().space.empty()) {
      // Distinct apps on one host can use different icons. Use a local
      // identity without copying the source icon's URL or query parameters.
      icon_url = page.Resolve(
          "/favicon.ico#dandy-" +
          base::NumberToString(base::FastHash(jobs_.front().icon.bytes)));
    }
    service->SetOnDemandFavicons(
        page, icon_url, kType, gfx::Image::CreateFrom1xBitmap(bitmap),
        base::BindOnce(&Icons::Finish, weak_.GetWeakPtr()));
  }

  void Finish(bool wrote) {
    const GURL page = jobs_.front().icon.page;
    jobs_.pop_front();
    busy_ = false;
    if (wrote)
      changed.Notify(page);
    Start();
  }

  const raw_ptr<Profile> profile_;
  base::ScopedObservation<Profile, ProfileObserver> observation_{this};
  std::set<std::string> attempted_;
  std::deque<Job> jobs_;
  bool busy_ = false;
  data_decoder::DataDecoder decoder_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  base::WeakPtrFactory<Icons> weak_{this};
};
}  // namespace

void ImportSiteIcons(Profile* profile, std::vector<ImportedSiteIcon> icons) {
  if (auto* cache = Icons::Get(profile))
    cache->Import(std::move(icons));
}
void RequestMissingSiteIcon(Profile* profile,
                            const std::string& space,
                            const GURL& saved_page) {
  if (auto* cache = Icons::Get(profile))
    cache->Fetch(space, saved_page);
}
void CancelSiteIconRequests(Profile* profile, const std::string& space) {
  if (auto* cache = Icons::Get(profile))
    cache->Cancel(space);
}
base::CallbackListSubscription ObserveSiteIcons(
    Profile* profile,
    base::RepeatingCallback<void(const GURL&)> changed) {
  if (auto* cache = Icons::Get(profile))
    return cache->changed.Add(std::move(changed));
  return {};
}
}  // namespace personal
