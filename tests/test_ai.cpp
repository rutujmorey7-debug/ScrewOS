#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>

#include "screw/ai/conversation.h"
#include "screw/ai/engine.h"
#include "screw/ai/model_manager.h"
#include "screw/ai/text_filter.h"
#include "screw/core/sha256.h"
#include "test_framework.h"

using namespace screw::ai;
namespace fs = std::filesystem;

namespace {
struct Tmp {
  fs::path dir;
  Tmp() {
    dir = fs::temp_directory_path() / ("screw-test-ai-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
  }
  ~Tmp() { fs::remove_all(dir); }
};

const std::string kModel = std::string(SCREW_TEST_DATA_DIR) + "/tiny-random.gguf";

ModelSpec spec(const std::string& sha = {}) {
  ModelSpec s;
  s.id = "tiny";
  s.displayName = "Tiny";
  s.fileName = "tiny.gguf";
  s.sha256 = sha;
  return s;
}
}  // namespace

SCREW_TEST(ai_textFilterRemovesGarbage) {
  CHECK_EQ(cleanModelText("plain text\nnext\tline"), std::string("plain text\nnext\tline"));
  CHECK_EQ(cleanModelText("a\x01\x10\x1b[31mb\x7f"), std::string("a[31mb"));            // control characters and ESC
  CHECK_EQ(cleanModelText("x\r\ny"), std::string("x\ny"));                              // carriage return
  CHECK_EQ(cleanModelText(std::string("a\0b", 3)), std::string("ab"));                    // NUL
  CHECK_EQ(cleanModelText("ok\x8d\xff\xfe!"), std::string("ok!"));                      // stray / invalid bytes
  CHECK_EQ(cleanModelText("\xc0\xaf"), std::string(""));                                 // overlong '/'
  CHECK_EQ(cleanModelText("\xed\xa0\x80"), std::string(""));                            // UTF-16 surrogate
  CHECK_EQ(cleanModelText("\xf4\x90\x80\x80"), std::string(""));                       // above U+10FFFF
  CHECK_EQ(cleanModelText("a\xef\xbf\xbd" "b"), std::string("ab"));                        // U+FFFD
  CHECK_EQ(cleanModelText("a\xe2\x80\xae" "b"), std::string("ab"));                        // right-to-left override
  CHECK_EQ(cleanModelText("a\xe2\x80\x8b" "b"), std::string("ab"));                        // zero width space
  CHECK_EQ(cleanModelText("caf\xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x99\x82"), std::string("caf\xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x99\x82"));  // real text survives
  // A character split across pieces is reassembled; an unfinished one at the very end is dropped.
  TextFilter f;
  std::string out = f.feed("caf\xc3");
  CHECK_EQ(out, std::string("caf"));
  out += f.feed("\xa9!");
  CHECK_EQ(out, std::string("caf\xc3\xa9!"));
  CHECK_EQ(f.feed("\xe2\x9c"), std::string(""));
  f.finish();
  CHECK_EQ(f.feed("z"), std::string("z"));
  CHECK(f.removed() > 0);
}

SCREW_TEST(ai_catalogParsing) {
  std::vector<ModelSpec> out;
  const std::string good = R"({"models":[{"id":"m1","name":"M","file":"m.gguf","url":"https://example.org/m.gguf","sha256":")" + std::string(64, 'a') + R"("}]})";
  CHECK(parseCatalog(good, &out).isOk());
  CHECK_EQ(out.size(), static_cast<std::size_t>(1));
  CHECK(!parseCatalog(R"({"models":[{"id":"m","name":"M","file":"../x.gguf"}]})", &out).isOk());
  CHECK(!parseCatalog(R"({"models":[{"id":"m","name":"M","file":"m.gguf","url":"http://x/m"}]})", &out).isOk());
  CHECK(!parseCatalog(R"({"models":[{"id":"m","name":"M","file":"m.gguf","sha256":"xyz"}]})", &out).isOk());
  CHECK(!parseCatalog("not json", &out).isOk());
  CHECK(isSafeFileName("a.gguf") && !isSafeFileName("a/b") && !isSafeFileName("..") && !isSafeFileName(".hidden"));
}

SCREW_TEST(ai_importChecksDigestAndMagic) {
  Tmp t;
  ModelManager mm((t.dir / "a" / "b" / "models").string());  // parents do not exist yet
  const auto digest = screw::core::sha256File(kModel);
  CHECK(digest.has_value());
  // Wrong digest: refused, nothing installed.
  CHECK(!mm.importFile(spec(), kModel, std::string(64, '0')).isOk());
  CHECK(mm.status(spec()).state == ModelState::NotInstalled);
  // Not a GGUF: refused even without a digest.
  std::ofstream(t.dir / "fake.gguf") << "this is not a model";
  CHECK(!mm.importFile(spec(), (t.dir / "fake.gguf").string(), {}).isOk());
  // Right digest: installed and verified.
  CHECK(mm.importFile(spec(), kModel, *digest).isOk());
  CHECK(mm.verify(spec(*digest)).state == ModelState::Verified);
  // No pinned digest: present but never reported as verified.
  CHECK(mm.verify(spec()).state == ModelState::Installed);
  // Tampering is detected.
  { std::ofstream(mm.pathFor(spec()), std::ios::app) << "x"; }
  CHECK(mm.verify(spec(*digest)).state == ModelState::Corrupt);
  CHECK(mm.remove(spec()).isOk());
  CHECK(mm.status(spec()).state == ModelState::NotInstalled);
}

SCREW_TEST(ai_downloadRefusedWithoutDigestOrHttps) {
  Tmp t;
  ModelManager mm(t.dir.string());
  ModelSpec s = spec();
  s.url = "https://example.invalid/m.gguf";
  CHECK(!mm.download(s, {}, nullptr, nullptr).isOk());  // no digest: never trusted blindly
  s.url = "http://example.invalid/m.gguf";
  CHECK(!mm.download(s, std::string(64, 'a'), nullptr, nullptr).isOk());
  s.url.clear();
  CHECK(!mm.download(s, std::string(64, 'a'), nullptr, nullptr).isOk());
  CHECK(!fs::exists(t.dir / "tiny.gguf"));
}

SCREW_TEST(ai_conversationStoreRoundTrip) {
  Tmp t;
  ConversationStore store((t.dir / "x" / "y" / "chats").string());  // parents do not exist yet
  Conversation c = store.create("Hello", "be brief");
  CHECK(isValidConversationId(c.id));
  c.messages.push_back({"user", "hi \"there\"\n", false});
  c.messages.push_back({"assistant", "partial", true});
  CHECK(store.save(c).isOk());
  Conversation back;
  CHECK(store.load(c.id, &back).isOk());
  CHECK_EQ(back.title, std::string("Hello"));
  CHECK_EQ(back.messages.size(), static_cast<std::size_t>(2));
  CHECK_EQ(back.messages[0].content, std::string("hi \"there\"\n"));
  CHECK(back.messages[1].incomplete);
  CHECK_EQ(store.list().size(), static_cast<std::size_t>(1));
  // A corrupt file is reported, not silently replaced.
  std::ofstream(t.dir / "x" / "y" / "chats" / "bad.json") << "{oops";
  std::vector<std::string> skipped;
  CHECK_EQ(store.list(&skipped).size(), static_cast<std::size_t>(1));
  CHECK_EQ(skipped.size(), static_cast<std::size_t>(1));
  // Ids cannot escape the directory.
  CHECK(!isValidConversationId("../etc/passwd"));
  Conversation evil = c;
  evil.id = "../evil";
  CHECK(!store.save(evil).isOk());
  CHECK(store.remove(c.id).isOk());
}

#ifdef SCREW_HAVE_LLAMA
SCREW_TEST(ai_engineLoadGenerateCancel) {
  CHECK(llamaBackendAvailable());
  auto engine = createLlamaEngine();
  EngineConfig cfg;
  cfg.modelPath = kModel;
  cfg.contextSize = 256;
  CHECK(engine->load(cfg).isOk());
  CHECK(engine->isLoaded());
  CHECK(engine->countTokens("hello world") > 0);

  std::string prompt;
  CHECK(engine->formatChat({{"user", "hi", false}}, &prompt).isOk());
  SamplingParams sp;
  sp.maxTokens = 30;
  sp.seed = 7;
  std::string streamed;
  const GenerationResult r = engine->generate(prompt, sp, [&](std::string_view p) { streamed.append(p); return true; }, nullptr);
  CHECK(r.status.isOk());
  CHECK_EQ(r.text, streamed);  // what was streamed is exactly what was returned
  CHECK_EQ(cleanModelText(r.text), r.text);  // and it is already clean: valid UTF-8, no control characters
  CHECK(r.generatedTokens > 0 && r.generatedTokens <= 30);

  // Same seed, same output.
  const GenerationResult r2 = engine->generate(prompt, sp, nullptr, nullptr);
  CHECK_EQ(r.text, r2.text);

  // Callback returning false stops generation.
  int pieces = 0;
  const GenerationResult r3 = engine->generate(prompt, sp, [&](std::string_view) { return ++pieces < 3; }, nullptr);
  CHECK(r3.stop == StopReason::Cancelled);
  CHECK_EQ(pieces, 3);  // asked to stop at the third piece; no piece is delivered after that
  CHECK(r3.generatedTokens >= 3 && r3.generatedTokens < sp.maxTokens);

  // Cancel flag already set: nothing meaningful is generated.
  std::atomic<bool> cancel{true};
  const GenerationResult r4 = engine->generate(prompt, sp, nullptr, &cancel);
  CHECK(r4.stop == StopReason::Cancelled);

  // An oversized reply allowance ends cleanly when the context is full (buildPrompt refuses it up front).
  SamplingParams big = sp;
  big.maxTokens = 100000;
  const GenerationResult r5 = engine->generate(prompt, big, nullptr, nullptr);
  CHECK(r5.status.isOk());
  CHECK(r5.stop == StopReason::ContextFull || r5.stop == StopReason::EndOfText);
  CHECK(r5.promptTokens + r5.generatedTokens <= 256);

  // A prompt longer than the context is rejected, not truncated silently.
  CHECK(!engine->generate(std::string(5000, 'a'), sp, nullptr, nullptr).status.isOk());

  engine->unload();
  CHECK(!engine->isLoaded());
  CHECK(engine->countTokens("x") == -1);
}

SCREW_TEST(ai_engineRejectsBadModels) {
  Tmp t;
  auto engine = createLlamaEngine();
  EngineConfig cfg;
  cfg.modelPath = (t.dir / "missing.gguf").string();
  CHECK(!engine->load(cfg).isOk());
  std::ofstream(t.dir / "junk.gguf") << "GGUFjunkjunkjunk";
  cfg.modelPath = (t.dir / "junk.gguf").string();
  CHECK(!engine->load(cfg).isOk());
  CHECK(!engine->isLoaded());
}

SCREW_TEST(ai_runTurnKeepsHistoryAndTrimsContext) {
  auto engine = createLlamaEngine();
  EngineConfig cfg;
  cfg.modelPath = kModel;
  cfg.contextSize = 256;
  CHECK(engine->load(cfg).isOk());
  Conversation c;
  c.id = "t1";
  c.systemPrompt = "be brief";
  TurnOptions o;
  o.contextSize = 256;
  o.sampling.maxTokens = 20;
  o.sampling.seed = 1;
  for (int i = 0; i < 12; ++i) {
    const TurnResult r = runTurn(*engine, c, "message number " + std::to_string(i) + " with some extra words to fill the window", o, nullptr, nullptr);
    CHECK(r.status.isOk());
  }
  CHECK_EQ(c.messages.size(), static_cast<std::size_t>(24));  // full history is kept...
  const TurnResult last = runTurn(*engine, c, "one more", o, nullptr, nullptr);
  CHECK(last.droppedMessages > 0);  // ...but the oldest turns no longer fit the prompt

  // A cancelled turn keeps the partial reply, marked incomplete.
  std::atomic<bool> cancel{false};
  int n = 0;
  const std::size_t before = c.messages.size();
  const TurnResult cut = runTurn(*engine, c, "stop me", o, [&](std::string_view) { if (++n == 2) cancel = true; return true; }, &cancel);
  CHECK(cut.generation.stop == StopReason::Cancelled);
  CHECK_EQ(c.messages.size(), before + 2);
  CHECK(c.messages.back().incomplete);

  // A single message larger than the whole context fails and leaves the conversation unchanged.
  const std::size_t sz = c.messages.size();
  CHECK(!runTurn(*engine, c, std::string(5000, 'a'), o, nullptr, nullptr).status.isOk());
  CHECK_EQ(c.messages.size(), sz);
}
#endif
