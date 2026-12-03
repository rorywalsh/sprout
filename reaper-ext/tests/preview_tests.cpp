#include <cstdio>
#include <string>
#include <vector>

#include "metadata/metadata.h"
#include "preview/plan.h"
#include "preview/provider.h"
#include "preview/render.h"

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

sprout::metadata::FxSpec makeFx(const std::string& id, const std::string& type) {
  sprout::metadata::FxSpec fx;
  fx.id = id;
  fx.type = type;
  return fx;
}

void testProviderRegistry() {
  using namespace sprout::preview;

  const std::vector<FxProvider>& providers = defaultProviders();
  CHECK(providers.size() == 9);

  std::string error;
  CHECK(verifyProviders(providers, error));
  CHECK(error.empty());
  CHECK(!registryHash().empty());
  CHECK(registryHash() == registryHash());
  CHECK(registryVersion() == "2");

  // Every core type maps to a registered stock provider.
  const char* types[] = {"gain",      "lowpass",  "highpass", "bandpass", "peaking",
                         "lowshelf",  "highshelf", "compressor", "delay"};
  for (const char* type : types) {
    const FxMatch match = matchFx(makeFx("fx", type), providers);
    CHECK(match.found);
    CHECK(match.fidelity == Fidelity::Approximate);
    CHECK(match.provider.kind == ProviderKind::Stock);
  }

  // Unknown types are unsupported, never guessed.
  const FxMatch unknown = matchFx(makeFx("fx", "bitcrusher"), providers);
  CHECK(!unknown.found);
  CHECK(unknown.fidelity == Fidelity::Unsupported);
}

void testProviderReport() {
  using namespace sprout::preview;

  const std::vector<sprout::metadata::FxSpec> chain = {
      makeFx("fx_lp", "lowpass"), makeFx("fx_comp", "compressor"),
      makeFx("fx_x", "bitcrusher")};
  const FxReport report = describeFx("group \"Far\"", chain);
  CHECK(report.exact == 0);
  CHECK(report.approximate == 2);
  CHECK(report.unsupported == 1);
  CHECK(report.hasUnsupported());
  CHECK(report.total() == 3);
  CHECK(report.text.find("group \"Far\": fx_lp (lowpass) -> stock.reaeq.lowpass") !=
        std::string::npos);
  CHECK(report.text.find("unsupported") != std::string::npos);
}

void testProviderHashPinning() {
  using namespace sprout::preview;

  std::vector<FxProvider> providers = defaultProviders();
  std::string error;
  CHECK(verifyProviders(providers, error));

  // Changing a field without re-pinning the hash is rejected.
  providers[0].tolerance = "tampered";
  CHECK(!verifyProviders(providers, error));
  CHECK(!error.empty());
}

void testProviderPreference() {
  using namespace sprout::preview;

  std::vector<FxProvider> providers = defaultProviders();
  FxProvider cabbage;
  cabbage.id = "cabbage.sprout-lowpass";
  cabbage.kind = ProviderKind::Cabbage;
  cabbage.canonicalType = "lowpass";
  cabbage.fidelity = Fidelity::Exact;
  cabbage.loadName = "cabbage:lowpass";
  cabbage.matchName = "Cabbage";
  cabbage.contentHash = computeProviderHash(cabbage);
  providers.push_back(cabbage);

  std::string error;
  CHECK(verifyProviders(providers, error));

  // A registered exact Cabbage provider wins over the stock approximation.
  const FxMatch match = matchFx(makeFx("fx_lp", "lowpass"), providers);
  CHECK(match.found);
  CHECK(match.provider.id == "cabbage.sprout-lowpass");
  CHECK(match.fidelity == Fidelity::Exact);
  CHECK(kindName(match.provider.kind) == "cabbage");
  CHECK(fidelityName(match.fidelity) == "exact");
}

void testExtensionFxProviders() {
  using namespace sprout::preview;

  sprout::metadata::ExtFxSpec ext;
  ext.id = "fx_custom";
  ext.vendor = "cabbage";
  ext.provider = "cabbage.sprout-lowpass";
  ext.params["cutoff"] = 800;

  // An unregistered provider is unsupported and never loaded.
  const FxReport unregistered = describeExtFx("group \"Far\"", {ext});
  CHECK(unregistered.unsupported == 1);
  CHECK(unregistered.exact == 0);
  CHECK(unregistered.text.find("unsupported") != std::string::npos);

  // A registered provider resolves by id and reports its fidelity.
  std::vector<FxProvider> providers = defaultProviders();
  FxProvider cabbage;
  cabbage.id = "cabbage.sprout-lowpass";
  cabbage.kind = ProviderKind::Cabbage;
  cabbage.canonicalType = "lowpass";
  cabbage.fidelity = Fidelity::Exact;
  cabbage.loadName = "cabbage:lowpass";
  cabbage.matchName = "Cabbage";
  cabbage.contentHash = computeProviderHash(cabbage);
  providers.push_back(cabbage);

  const FxMatch match = matchProviderById("cabbage.sprout-lowpass", providers);
  CHECK(match.found);
  CHECK(match.fidelity == Fidelity::Exact);

  const FxReport registered = describeExtFx("group \"Far\"", {ext}, providers);
  CHECK(registered.exact == 1);
  CHECK(registered.unsupported == 0);
  CHECK(registered.text.find("cabbage.sprout-lowpass") != std::string::npos);
}

void testPreviewClassification() {
  using namespace sprout::preview;

  std::vector<FxProvider> providers = defaultProviders();
  FxProvider cabbage;
  cabbage.id = "cabbage.sprout-lowpass";
  cabbage.kind = ProviderKind::Cabbage;
  cabbage.canonicalType = "lowpass";
  cabbage.fidelity = Fidelity::Exact;
  cabbage.loadName = "cabbage:lowpass";
  cabbage.matchName = "Cabbage";
  cabbage.contentHash = computeProviderHash(cabbage);
  providers.push_back(cabbage);

  // Compressor -> ReaComp present; bitcrusher unsupported; an arbitrary VST unregistered.
  const std::vector<sprout::metadata::FxSpec> chain = {makeFx("fx_comp", "compressor"),
                                                       makeFx("fx_x", "bitcrusher")};
  const std::vector<std::string> names = {"VST: ReaComp (Cockos)",
                                          "VST: SomeReverb (Acme)"};
  const PreviewFxReport report =
      classifyPreviewFx("group \"Far\"", chain, {}, names, providers);
  CHECK(report.present == 1);
  CHECK(report.missing == 0);
  CHECK(report.unsupported == 1);
  CHECK(report.unregistered == 1);
  CHECK(report.text.find("present (VST: ReaComp (Cockos))") != std::string::npos);
  CHECK(report.text.find("unregistered preview FX") != std::string::npos);

  // Extension FX resolve by provider id and match the folder's Cabbage plugin.
  sprout::metadata::ExtFxSpec cabbageFx;
  cabbageFx.id = "fx_cabbage";
  cabbageFx.vendor = "cabbage";
  cabbageFx.provider = "cabbage.sprout-lowpass";
  const PreviewFxReport ext =
      classifyPreviewFx("group \"Far\"", {}, {cabbageFx},
                        {"VST: Cabbage (CabbageAudio)"}, providers);
  CHECK(ext.present == 1);
  CHECK(ext.text.find("present (VST: Cabbage (CabbageAudio))") != std::string::npos);

  // A known provider with no matching folder FX is reported missing.
  const PreviewFxReport absent = classifyPreviewFx(
      "group \"Far\"", {makeFx("fx_comp", "compressor")}, {}, {}, providers);
  CHECK(absent.present == 0);
  CHECK(absent.missing == 1);
  CHECK(absent.text.find("missing (add ReaComp)") != std::string::npos);
}

void testPreviewMode() {
  using namespace sprout::preview;

  CHECK(planPreviewMode(false, false, {}).mode == PreviewMode::Conduct);
  CHECK(planPreviewMode(false, false, {}).reasons.empty());

  const PreviewEscalation scatter = planPreviewMode(true, false, {});
  CHECK(scatter.mode == PreviewMode::Realise);
  CHECK(!scatter.reasons.empty());

  CHECK(planPreviewMode(false, true, {}).mode == PreviewMode::Render);
  CHECK(planPreviewMode(false, false, {"cutoffHz"}).mode == PreviewMode::Render);
  CHECK(planPreviewMode(false, false, {"gainDb", "pan"}).mode == PreviewMode::Conduct);
  CHECK(planPreviewMode(true, true, {}).mode == PreviewMode::Render);

  CHECK(jumpNeedsRender(0.05));
  CHECK(!jumpNeedsRender(0.0));
  CHECK(isLiveMappableProperty("gainDb"));
  CHECK(isLiveMappableProperty("pan"));
  CHECK(!isLiveMappableProperty("cutoffHz"));
  CHECK(!isLiveMappableProperty("spawnRate"));

  CHECK(modeName(PreviewMode::Render) == "render");
  CHECK(modeName(PreviewMode::Realise) == "realise");
  CHECK(modeName(PreviewMode::Conduct) == "conduct");
}

void testRenderCacheKey() {
  using namespace sprout::preview;

  const std::string key = renderCacheKey("seg_bed", "gainDb=1;pan=0", 42);
  CHECK(!key.empty());
  CHECK(key.size() == 16);
  CHECK(key == renderCacheKey("seg_bed", "gainDb=1;pan=0", 42));
  CHECK(key != renderCacheKey("seg_intro", "gainDb=1;pan=0", 42));
  CHECK(key != renderCacheKey("seg_bed", "gainDb=2;pan=0", 42));
  CHECK(key != renderCacheKey("seg_bed", "gainDb=1;pan=0", 43));
}

void testCrossfadeRemovesClick() {
  using namespace sprout::preview;
  constexpr int channels = 1;

  // Two opposite-phase segments cut at a non-zero sample (AC-22).
  const std::vector<double> outgoing(480 * 20, 0.5);
  const std::vector<double> incoming(480 * 20, -0.5);

  std::vector<double> hardCut = outgoing;
  hardCut.insert(hardCut.end(), incoming.begin(), incoming.end());
  CHECK(maxDiscontinuity(hardCut, channels) > kClickThreshold);

  const std::vector<double> mixed = crossfade(outgoing, incoming, channels, 480);
  CHECK(maxDiscontinuity(mixed, channels) <= kClickThreshold);
}

void testResidualApproximations() {
  const std::vector<std::string> list = sprout::preview::residualApproximations();
  CHECK(!list.empty());
  for (const std::string& item : list) CHECK(!item.empty());
}

}  // namespace

int main() {
  testEventIsolation();
  testNoTarget();
  testTransportStopSync();
  testTransportCommandAction();
  testProviderRegistry();
  testProviderReport();
  testProviderHashPinning();
  testProviderPreference();
  testExtensionFxProviders();
  testPreviewClassification();
  testPreviewMode();
  testRenderCacheKey();
  testCrossfadeRemovesClick();
  testResidualApproximations();

  if (g_failures != 0) {
    std::fprintf(stderr, "%d preview check(s) failed\n", g_failures);
    return 1;
  }

  std::printf("preview tests passed\n");
  return 0;
}
