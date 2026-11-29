// screw-ai: command-line front end for the SCREW AI engine (also the way to test it without a GUI).
//
//   screw-ai info
//   screw-ai models   [--catalog FILE] [--models-dir DIR]
//   screw-ai verify   MODEL_ID  [--catalog FILE] [--models-dir DIR]
//   screw-ai import   MODEL_ID FILE [--sha256 HEX]
//   screw-ai download MODEL_ID [--sha256 HEX]
//   screw-ai remove   MODEL_ID
//   screw-ai run  --model FILE_OR_ID "prompt"   [--ctx N] [--max-tokens N] [--temp T] [--threads N] [--system TEXT]
//   screw-ai chat --model FILE_OR_ID            (interactive; /new /save /quit; Ctrl-C stops a reply)

#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>

#include "screw/ai/conversation.h"
#include "screw/ai/model_manager.h"
#include "screw/core/file_utils.h"
#include "screw/core/version.h"

using namespace screw;

namespace {
std::atomic<bool> g_cancel{false};
void onSigint(int) { g_cancel.store(true); }

std::string home() {
  const char* h = std::getenv("HOME");
  return h != nullptr ? h : ".";
}

struct Options {
  std::vector<std::string> positional;
  std::map<std::string, std::string> flags;
};

Options parseArgs(int argc, char** argv, int from) {
  Options o;
  for (int i = from; i < argc; ++i) {
    const std::string a = argv[i];
    if (a.rfind("--", 0) == 0) {
      o.flags[a.substr(2)] = (i + 1 < argc) ? argv[++i] : "";
    } else {
      o.positional.push_back(a);
    }
  }
  return o;
}

std::string flag(const Options& o, const std::string& k, const std::string& def = {}) {
  const auto it = o.flags.find(k);
  return it == o.flags.end() ? def : it->second;
}

int intFlag(const Options& o, const std::string& k, int def) {
  const auto it = o.flags.find(k);
  return it == o.flags.end() ? def : std::atoi(it->second.c_str());
}

std::vector<ai::ModelSpec> loadCatalog(const Options& o, std::string* err) {
  const std::string path = flag(o, "catalog", home() + "/.config/screw/ai/models.json");
  std::vector<ai::ModelSpec> specs;
  const auto text = core::readTextFile(path, 1 << 20);
  if (!text) {
    *err = "no model catalogue at " + path + " (see docs/SCREW_AI.md for the format)";
    return specs;
  }
  const core::Status s = ai::parseCatalog(*text, &specs);
  if (!s.isOk()) *err = path + ": " + s.message();
  return specs;
}

const ai::ModelSpec* findSpec(const std::vector<ai::ModelSpec>& specs, const std::string& id) {
  for (const auto& s : specs)
    if (s.id == id) return &s;
  return nullptr;
}

int usage() {
  std::cerr << "usage: screw-ai info | models | verify ID | import ID FILE [--sha256 HEX] | download ID [--sha256 HEX] | remove ID |\n"
               "       run --model FILE_OR_ID \"prompt\" | chat --model FILE_OR_ID\n";
  return 2;
}

/// A path ending in .gguf is used as is; otherwise the argument is a catalogue id.
bool resolveModelPath(const Options& o, const ai::ModelManager& mm, std::string* path, std::string* err) {
  const std::string m = flag(o, "model");
  if (m.empty()) {
    *err = "--model is required";
    return false;
  }
  if (m.size() > 5 && m.compare(m.size() - 5, 5, ".gguf") == 0) {
    *path = m;
    return true;
  }
  std::string cerr_;
  const auto specs = loadCatalog(o, &cerr_);
  if (!cerr_.empty()) {
    *err = cerr_;
    return false;
  }
  const ai::ModelSpec* spec = findSpec(specs, m);
  if (spec == nullptr) {
    *err = "unknown model id " + m;
    return false;
  }
  const ai::ModelStatus st = mm.status(*spec);
  if (st.state == ai::ModelState::NotInstalled || st.state == ai::ModelState::Corrupt) {
    *err = std::string(spec->id) + ": " + ai::toString(st.state) + " - " + st.detail;
    return false;
  }
  *path = st.path;
  return true;
}

std::unique_ptr<ai::InferenceEngine> loadEngine(const Options& o, const ai::ModelManager& mm, int* ctx) {
  if (!ai::llamaBackendAvailable()) {
    std::cerr << "this build has no inference backend (configure with -DSCREW_LLAMA_DIR=...)\n";
    return nullptr;
  }
  std::string path, err;
  if (!resolveModelPath(o, mm, &path, &err)) {
    std::cerr << "error: " << err << "\n";
    return nullptr;
  }
  auto engine = ai::createLlamaEngine();
  ai::EngineConfig cfg;
  cfg.modelPath = path;
  cfg.contextSize = intFlag(o, "ctx", 2048);
  cfg.threads = intFlag(o, "threads", 0);
  const core::Status s = engine->load(cfg);
  if (!s.isOk()) {
    std::cerr << "error: " << s.message() << "\n";
    return nullptr;
  }
  const ai::ModelDetails d = engine->details();
  std::cerr << "loaded: " << d.description << ", " << d.sizeBytes / (1024 * 1024) << " MiB, context " << d.contextSize << " (trained " << d.trainContext
            << "), " << d.threads << " threads\n";
  *ctx = d.contextSize;
  return engine;
}

ai::SamplingParams samplingFrom(const Options& o) {
  ai::SamplingParams sp;
  sp.maxTokens = intFlag(o, "max-tokens", 256);
  if (o.flags.count("temp")) sp.temperature = static_cast<float>(std::atof(flag(o, "temp").c_str()));
  if (o.flags.count("seed")) sp.seed = static_cast<std::uint32_t>(std::strtoul(flag(o, "seed").c_str(), nullptr, 10));
  return sp;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  const std::string cmd = argv[1];
  const Options o = parseArgs(argc, argv, 2);
  const ai::ModelManager mm(flag(o, "models-dir", home() + "/.local/share/screw/ai/models"));

  if (cmd == "info") {
    std::cout << core::kProductName << " AI (" << core::kVersionString << ")\n"
              << "inference backend: " << (ai::llamaBackendAvailable() ? "llama.cpp (CPU)" : "not compiled in") << "\n"
              << "model directory: " << mm.directory() << "\n";
    return 0;
  }
  if (cmd == "models" || cmd == "verify" || cmd == "import" || cmd == "download" || cmd == "remove") {
    std::string err;
    const auto specs = loadCatalog(o, &err);
    if (!err.empty()) {
      std::cerr << "error: " << err << "\n";
      return 1;
    }
    if (cmd == "models") {
      for (const auto& s : specs) {
        const ai::ModelStatus st = mm.status(s);
        std::cout << s.id << "  " << s.displayName << "  [" << ai::toString(st.state) << "]\n    file: " << st.path << "\n    source: "
                  << (s.url.empty() ? "(none configured)" : s.url) << "\n    sha256: " << (s.sha256.empty() ? "(not pinned)" : s.sha256) << "\n";
      }
      return 0;
    }
    if (o.positional.empty()) return usage();
    const ai::ModelSpec* spec = findSpec(specs, o.positional[0]);
    if (spec == nullptr) {
      std::cerr << "error: unknown model id " << o.positional[0] << "\n";
      return 1;
    }
    if (cmd == "verify") {
      const ai::ModelStatus st = mm.verify(*spec);
      std::cout << spec->id << ": " << ai::toString(st.state) << " - " << st.detail << "\n";
      return st.state == ai::ModelState::Verified || st.state == ai::ModelState::Installed ? 0 : 1;
    }
    if (cmd == "remove") {
      const core::Status s = mm.remove(*spec);
      std::cout << (s.isOk() ? "removed\n" : s.message() + "\n");
      return s.isOk() ? 0 : 1;
    }
    if (cmd == "import") {
      if (o.positional.size() < 2) return usage();
      const core::Status s = mm.importFile(*spec, o.positional[1], flag(o, "sha256"));
      std::cout << (s.isOk() ? "imported to " + mm.pathFor(*spec) + "\n" : "error: " + s.message() + "\n");
      return s.isOk() ? 0 : 1;
    }
    signal(SIGINT, onSigint);
    const core::Status s = mm.download(*spec, flag(o, "sha256"), [](const ai::DownloadProgress& p) {
      if (p.bytesTotal != 0) std::cerr << "\rdownloading: " << p.bytesDone / (1024 * 1024) << " / " << p.bytesTotal / (1024 * 1024) << " MiB   ";
      else std::cerr << "\rdownloading: " << p.bytesDone / (1024 * 1024) << " MiB   ";
    }, &g_cancel);
    std::cerr << "\n";
    std::cout << (s.isOk() ? "downloaded and verified: " + mm.pathFor(*spec) + "\n" : "error: " + s.message() + "\n");
    return s.isOk() ? 0 : 1;
  }
  if (cmd == "run" || cmd == "chat") {
    int ctx = 0;
    auto engine = loadEngine(o, mm, &ctx);
    if (!engine) return 1;
    signal(SIGINT, onSigint);
    ai::TurnOptions to;
    to.sampling = samplingFrom(o);
    to.contextSize = ctx;
    const ai::ConversationStore store(flag(o, "chats-dir", home() + "/.local/share/screw/ai/chats"));
    ai::Conversation conv = store.create("New chat", flag(o, "system"));
    auto turn = [&](const std::string& text) {
      g_cancel.store(false);
      const ai::TurnResult r = ai::runTurn(*engine, conv, text, to, [](std::string_view piece) {
        std::cout << piece << std::flush;
        return true;
      }, &g_cancel);
      std::cout << "\n";
      if (!r.status.isOk()) std::cerr << "error: " << r.status.message() << "\n";
      else std::cerr << "[" << r.generation.generatedTokens << " tokens, " << r.generation.tokensPerSecond << " tok/s, stopped: " << ai::toString(r.generation.stop)
                     << (r.droppedMessages ? ", " + std::to_string(r.droppedMessages) + " old message(s) left out to fit the context" : std::string()) << "]\n";
      return r.status.isOk();
    };
    if (cmd == "run") {
      if (o.positional.empty()) return usage();
      return turn(o.positional[0]) ? 0 : 1;
    }
    std::string line;
    std::cerr << "chat started. /new starts a fresh conversation, /save stores it, /quit exits.\n> " << std::flush;
    while (std::getline(std::cin, line)) {
      if (line == "/quit") break;
      if (line == "/new") {
        conv = store.create("New chat", flag(o, "system"));
        std::cerr << "new conversation\n> ";
        continue;
      }
      if (line == "/save") {
        const core::Status s = store.save(conv);
        std::cerr << (s.isOk() ? "saved " + conv.id : "error: " + s.message()) << "\n> ";
        continue;
      }
      if (!line.empty()) turn(line);
      std::cerr << "> " << std::flush;
    }
    return 0;
  }
  return usage();
}
