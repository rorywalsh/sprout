#include "SproutPreviewProcessor.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace {

void trace(const std::string& text) {
  std::ofstream stream("/tmp/sprout-preview.log", std::ios::app);
  stream << text << '\n';
}

std::string readSessionFile(const std::string& path) {
  if (path.empty()) return {};
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return {};
  return std::string(std::istreambuf_iterator<char>(stream),
                     std::istreambuf_iterator<char>());
}

std::string previewSessionPath() {
  const char* fromEnvironment = std::getenv("SPROUT_PREVIEW_SESSION");
  if (fromEnvironment != nullptr && fromEnvironment[0] != '\0') {
    return fromEnvironment;
  }
#if defined(_WIN32)
  const char* appData = std::getenv("APPDATA");
  if (appData == nullptr || appData[0] == '\0') return {};
  return (std::filesystem::path(appData) / "Sprout" / "preview-session.json")
      .string();
#elif defined(__APPLE__)
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') return {};
  return (std::filesystem::path(home) / "Library" / "Application Support" /
          "Sprout" / "preview-session.json")
      .string();
#else
  const char* config = std::getenv("XDG_CONFIG_HOME");
  if (config != nullptr && config[0] != '\0') {
    return (std::filesystem::path(config) / "sprout" / "preview-session.json")
        .string();
  }
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] == '\0') return {};
  return (std::filesystem::path(home) / ".config" / "sprout" /
          "preview-session.json")
      .string();
#endif
}

std::string previewLivePath() {
  const char* fromEnvironment = std::getenv("SPROUT_PREVIEW_LIVE");
  if (fromEnvironment != nullptr && fromEnvironment[0] != '\0') {
    return fromEnvironment;
  }
  const std::string session = previewSessionPath();
  if (session.empty()) return {};
  return (std::filesystem::path(session).parent_path() / "preview-live.json")
      .string();
}

}  // namespace

pluginType* LatticeProcessorPluginFactory::createPlugin(const clap_host* host) {
  auto* processor = new SproutPreviewProcessor();
  return new pluginType(host, *processor);
}

SproutPreviewProcessor::SproutPreviewProcessor() : Processor() {
  trace(std::string("constructor build ") + __DATE__ + " " + __TIME__);
  addAudioPortsConfig("Stereo", "2", "2");
  setEditorSize(620, 520);
  setEditorBackgroundColour("#1f2428");
  engine_.setProviderRegistry(&providerRegistry_);

  // Sessions written before this instance was created are loaded without
  // starting playback; only later writes (an explicit REAPER preview) play.
  lastSessionContent_ = readSessionFile(previewSessionPath());

  sessionThread_ = std::jthread(
      [this](std::stop_token token) { watchSession(token); });
}

SproutPreviewProcessor::~SproutPreviewProcessor() {
  if (sessionThread_.joinable()) sessionThread_.request_stop();
}

void SproutPreviewProcessor::process(float** /*inputs*/, float** outputs,
                                     std::size_t blockSize) {
  engine_.render(outputs, blockSize);
}

void SproutPreviewProcessor::prepareToPlay(double sampleRate,
                                           uint32_t /*minFrameCount*/,
                                           uint32_t maxFrameCount) {
  engine_.prepare(sampleRate, maxFrameCount);
}

void SproutPreviewProcessor::setParameter(int /*paramId*/, double /*value*/) {}

void SproutPreviewProcessor::loadBundle(const std::string& path) {
  trace("loadBundle: " + path);
  std::string error;
  if (!engine_.loadBundle(path, error)) {
    trace("loadBundle failed: " + error);
    sendStatus(error);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    bundlePath_ = path;
  }
  checkProviderRequirements(path);
  trace("loadBundle ok: " + path);
  sendStatus("Loaded " + path);
}

void SproutPreviewProcessor::checkProviderRequirements(const std::string& path) {
  std::vector<sprout::preview::ProviderRequirement> requirements;
  std::string error;
  if (!sprout::preview::collectProviderRequirements(path, requirements, error)) {
    trace("provider requirements unavailable: " + error);
    return;
  }

  std::lock_guard<std::mutex> lock(providerMutex_);
  for (const auto& requirement : requirements) {
    std::string providerError;
    if (!providerRegistry_.resolve(requirement.id, providerError)) {
      trace("provider unavailable (" + requirement.context + "): " +
            providerError);
    }
  }
}

std::string SproutPreviewProcessor::sessionPath() const {
  return previewSessionPath();
}

bool SproutPreviewProcessor::loadSessionIfPresent(std::string* log,
                                                  bool startPlayback) {
  const std::string path = sessionPath();
  if (path.empty()) return false;

  std::error_code errorCode;
  if (!std::filesystem::exists(path, errorCode)) return false;

  std::ifstream stream(path);
  if (!stream) {
    if (log != nullptr) *log = "Could not open " + path;
    return true;
  }

  nlohmann::json session;
  try {
    stream >> session;
  } catch (const std::exception& exception) {
    if (log != nullptr) *log = "Bad preview session: " + std::string(exception.what());
    return true;
  }

  if (!session.is_object()) {
    if (log != nullptr) *log = "Preview session is not a JSON object";
    return true;
  }

  const auto stringValue = [&session](const char* key) {
    const auto found = session.find(key);
    if (found == session.end() || !found->is_string()) return std::string();
    return found->get<std::string>();
  };

  std::string bankPath = stringValue("bankPath");
  if (bankPath.empty()) bankPath = stringValue("bundle");
  if (bankPath.empty()) {
    if (log != nullptr) *log = "Preview session has no bankPath";
    return true;
  }

  std::string error;
  if (!engine_.loadBundle(bankPath, stringValue("eventId"), error)) {
    if (log != nullptr) *log = "Preview session load failed: " + error;
    return true;
  }

  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    bundlePath_ = bankPath;
  }
  checkProviderRequirements(bankPath);

  const auto foundSelectors = session.find("selectors");
  if (foundSelectors != session.end() && foundSelectors->is_object()) {
    for (const auto& entry : foundSelectors->items()) {
      if (entry.value().is_string()) {
        engine_.setSelector(entry.key(), entry.value().get<std::string>());
      }
    }
  }
  const auto foundPlaying = session.find("startPlaying");
  const bool startPlaying = foundPlaying != session.end() &&
                            foundPlaying->is_boolean() &&
                            foundPlaying->get<bool>();
  if (startPlayback && startPlaying) engine_.start(stringValue("segmentId"));
  trace("session loaded: " + bankPath);
  if (log != nullptr) *log = "Loaded session: " + bankPath;
  return true;
}

void SproutPreviewProcessor::watchSession(std::stop_token token) {
  while (!token.stop_requested()) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (token.stop_requested()) break;

    // Live fader mirror: apply mix changes without reloading the bank.
    const std::string livePath = previewLivePath();
    if (!livePath.empty()) {
      std::string live = readSessionFile(livePath);
      if (!live.empty() && live != lastLiveContent_) {
        lastLiveContent_ = live;
        try {
          const nlohmann::json mix = nlohmann::json::parse(live);
          engine_.applyLiveMix(mix);
        } catch (const std::exception&) {
          // Ignore a partially written live file; the next poll retries.
        }
      }
    }

    const std::string path = sessionPath();
    if (path.empty()) continue;

    std::string content = readSessionFile(path);
    if (content == lastSessionContent_) continue;
    lastSessionContent_ = std::move(content);

    std::string log;
    if (loadSessionIfPresent(&log, true)) sendStatus(log);
  }
}

bool SproutPreviewProcessor::loadDefaultBundle() {
  const char* fromEnvironment = std::getenv("SPROUT_PREVIEW_BUNDLE");
  if (fromEnvironment != nullptr && fromEnvironment[0] != '\0') {
    trace("default from env: " + std::string(fromEnvironment));
    loadBundle(fromEnvironment);
    return true;
  }
  trace("no default bundle");
  return false;
}

void SproutPreviewProcessor::sendStatus(const std::string& log) {
  const auto status = engine_.statusJson();
  trace("sendStatus: loaded=" + std::to_string(status.value("loaded", false)) +
        " event=" + status.value("event", "") + " log=" + log);
  std::string currentBundle;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    currentBundle = bundlePath_;
  }

  nlohmann::json message;
  message["command"] = "status";
  message["data"] = status;
  message["data"]["bundle"] =
      currentBundle.empty() ? message["data"].value("bundle", "") : currentBundle;
  {
    std::lock_guard<std::mutex> lock(providerMutex_);
    message["data"]["providers"] = providerRegistry_.capabilitiesJson();
    message["data"]["providerIssues"] = providerRegistry_.issuesJson();
    message["data"]["providerRegistry"] = {
        {"version", providerRegistry_.snapshotVersion()},
        {"hash", providerRegistry_.snapshotHash()}};
  }
  message["log"] = log;
  sendWebViewMessage(std::move(message));
}

void SproutPreviewProcessor::onMessageFromWebView(
    const nlohmann::json& rawMessage) {
  // Lattice forwards the JavaScript arguments as an array. The examples use
  // j.at(0); accept an object too so a future host-side sender can use either.
  nlohmann::json message = rawMessage;
  if (message.is_array()) {
    if (message.empty()) {
      trace("onMessageFromWebView: empty array");
      return;
    }
    message = message.front();
  }
  if (!message.is_object()) {
    trace("onMessageFromWebView: non-object payload");
    return;
  }

  const std::string command = message.value("command", "");
  trace("onMessageFromWebView: " + command);

  if (command == "start") {
    if (message.contains("selectors") && message["selectors"].is_object()) {
      for (const auto& entry : message["selectors"].items()) {
        if (entry.value().is_string()) {
          engine_.setSelector(entry.key(), entry.value().get<std::string>());
        }
      }
    }
    engine_.start();
    sendStatus("Playing");
    return;
  }
  if (command == "selector") {
    const std::string name = message.value("name", "");
    const std::string value = message.value("value", "");
    if (!engine_.setSelector(name, value)) {
      sendStatus("Selector not available: " + name);
    } else {
      sendStatus();
    }
    return;
  }
  if (command == "stop") {
    engine_.stop();
    sendStatus("Stopped");
    return;
  }
  if (command == "jump") {
    engine_.jump(message.value("segment", ""));
    sendStatus("Jump");
    return;
  }
  if (command == "parameter") {
    const std::string name = message.value("name", "");
    const double value = message.value("value", 0.0);
    if (!engine_.setParameter(name, static_cast<float>(value))) {
      sendStatus("Parameter not available: " + name);
    } else {
      sendStatus();
    }
    return;
  }
  if (command == "status") {
    bool empty = false;
    {
      std::lock_guard<std::mutex> lock(stateMutex_);
      empty = bundlePath_.empty();
    }
    if (empty) {
      std::string log;
      if (!loadSessionIfPresent(&log, false)) loadDefaultBundle();
    }
    sendStatus();
    return;
  }

  sendStatus("Unknown command: " + command);
}

void SproutPreviewProcessor::onWebViewClosed() {
  trace("webview closed -> stop");
  engine_.stop();
}

void SproutPreviewProcessor::onWebViewIsReady() {
  std::string currentBundle;
  {
    std::lock_guard<std::mutex> lock(stateMutex_);
    currentBundle = bundlePath_;
  }
  trace("onWebViewIsReady, bundlePath=" + currentBundle);
  if (currentBundle.empty()) {
    std::string log;
    if (loadSessionIfPresent(&log, false)) {
      sendStatus(log);
      return;
    }
    if (loadDefaultBundle()) return;
  }
  sendStatus();
}

nlohmann::json SproutPreviewProcessor::savePluginState() {
  std::lock_guard<std::mutex> lock(stateMutex_);
  return {{"bundle", bundlePath_}};
}

void SproutPreviewProcessor::loadPluginState(nlohmann::json state) {
  if (!state.contains("bundle") || !state["bundle"].is_string()) return;
  const std::string bundle = state["bundle"].get<std::string>();
  if (!bundle.empty()) loadBundle(bundle);
}
