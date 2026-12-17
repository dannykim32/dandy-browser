// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/identity.h"

#include "base/functional/callback_helpers.h"
#include "base/test/scoped_feature_list.h"
#include "chrome/test/base/chrome_render_view_host_test_harness.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/content_features.h"
#include "testing/gtest/include/gtest/gtest.h"

class PersonalTabIdentityTest : public ChromeRenderViewHostTestHarness {
 public:
  void SetUp() override {
    features_.InitAndEnableFeature(features::kWebContentsDiscard);
    ChromeRenderViewHostTestHarness::SetUp();
  }

 private:
  base::test::ScopedFeatureList features_;
};

TEST_F(PersonalTabIdentityTest, InPlaceDiscardPreservesIdentity) {
  NavigateAndCommit(GURL("https://identity.example/"));
  const auto before = personal::TabIdentity::GetId(web_contents());
  ASSERT_FALSE(before.empty());
  // Identity is transferred synchronously at the start of discard; renderer
  // teardown can finish later and does not belong to this contract.
  web_contents()->Discard(base::DoNothing());
  EXPECT_EQ(before, personal::TabIdentity::GetId(web_contents()));
}

TEST_F(PersonalTabIdentityTest, DuplicateGetsIndependentIdentity) {
  NavigateAndCommit(GURL("https://identity.example/"));
  const auto original = personal::TabIdentity::GetId(web_contents());
  auto duplicate = web_contents()->Clone();
  const auto duplicate_id = personal::TabIdentity::GetId(duplicate.get());
  EXPECT_FALSE(duplicate_id.empty());
  EXPECT_NE(original, duplicate_id);
  EXPECT_EQ(original, personal::TabIdentity::GetId(web_contents()));
}

TEST_F(PersonalTabIdentityTest, RestoreRejectsLiveCollisionAndMalformedIdentity) {
  const auto original = personal::TabIdentity::GetId(web_contents());
  auto other = web_contents()->Clone();
  const auto other_id = personal::TabIdentity::GetId(other.get());
  personal::TabIdentity::Restore(other.get(), {{personal::kTabIdKey, original}});
  EXPECT_EQ(other_id, personal::TabIdentity::GetId(other.get()));
  personal::TabIdentity::Restore(other.get(), {{personal::kTabIdKey, "bad-id"}});
  EXPECT_EQ(other_id, personal::TabIdentity::GetId(other.get()));
  const std::string restored = "10000000-0000-4000-8000-000000000008";
  personal::TabIdentity::Restore(other.get(), {{personal::kTabIdKey, restored}});
  EXPECT_EQ(restored, personal::TabIdentity::GetId(other.get()));
  EXPECT_EQ(original, personal::TabIdentity::GetId(web_contents()));
}
