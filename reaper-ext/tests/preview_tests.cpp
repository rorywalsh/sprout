#include <cstdio>
#include <vector>

#include "preview/plan.h"

namespace {

using sprout::preview::IsolationPlan;
using sprout::preview::TrackScope;

int g_failures = 0;

#define CHECK(condition)                                                        \
  do {                                                                          \
    if (!(condition)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);  \
      g_failures += 1;                                                          \
    }                                                                           \
  } while (0)

bool contains(const std::vector<int>& values, int value) {
  for (const int entry : values) {
    if (entry == value) return true;
  }
  return false;
}

void testEventIsolation() {
  const std::vector<TrackScope> tracks = {
      {-1, false},  // bank folder
      {0, true},    // event A folder
      {0, false},   // event A layer
      {1, true},    // event B folder
      {1, false},   // event B layer
      {-1, false},  // shared bus
  };

  const IsolationPlan plan = sprout::preview::planIsolation(tracks, 1);
  CHECK(plan.mute.size() == 2);
  CHECK(contains(plan.mute, 1));
  CHECK(contains(plan.mute, 2));
  CHECK(plan.unmute.size() == 1);
  CHECK(plan.unmute[0] == 3);

  CHECK(!contains(plan.mute, 0));
  CHECK(!contains(plan.mute, 5));
  CHECK(!contains(plan.unmute, 0));
  CHECK(!contains(plan.unmute, 5));
}

void testNoTarget() {
  const std::vector<TrackScope> tracks = {
      {0, true},
      {0, false},
  };
  const IsolationPlan plan = sprout::preview::planIsolation(tracks, -1);
  CHECK(plan.mute.empty());
  CHECK(plan.unmute.empty());
}

void testTransportStopSync() {
  CHECK(!sprout::preview::transportLeftPlayback(false, 0));
  CHECK(!sprout::preview::transportLeftPlayback(false, 1));
  CHECK(!sprout::preview::transportLeftPlayback(true, 1));
  CHECK(sprout::preview::transportLeftPlayback(true, 0));
  CHECK(sprout::preview::transportLeftPlayback(true, 2));
}

void testTransportCommandAction() {
  using sprout::preview::TransportCommandAction;

  CHECK(sprout::preview::transportCommandAction(false, 0) ==
        TransportCommandAction::StartPreview);
  CHECK(sprout::preview::transportCommandAction(false, 1) ==
        TransportCommandAction::Pass);
  CHECK(sprout::preview::transportCommandAction(false, 2) ==
        TransportCommandAction::Pass);
  CHECK(sprout::preview::transportCommandAction(true, 0) ==
        TransportCommandAction::StopPreview);
  CHECK(sprout::preview::transportCommandAction(true, 1) ==
        TransportCommandAction::StopPreview);
}

}  // namespace

int main() {
  testEventIsolation();
  testNoTarget();
  testTransportStopSync();
  testTransportCommandAction();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d preview check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("preview tests passed\n");
  return 0;
}
