# SCREW AI - offline inference (Phase 2 of the AI/OS plan)

Qt-free library `screw::ai` (`ai/`) plus the `screw-ai` command line tool.

| Part | What it does |
|---|---|
| `InferenceEngine` / llama.cpp backend | Loads a GGUF model on the CPU (mmap, thread count, batch size, context size), applies the model's own chat template, streams tokens, stops on end of text / token limit / full context / cancel flag / callback. |
| `ModelManager` | Model directory, import of a local `.gguf`, resumable `curl` download (https only) to `<file>.part`, renamed into place only after size + SHA-256 match. |
| `ConversationStore` | One atomic JSON file per chat; corrupt files are reported, never overwritten; ids cannot escape the directory. |
| `buildPrompt` / `runTurn` | Context management: keeps the system prompt and newest messages that fit the context minus the reply allowance, reports dropped messages, keeps stopped replies marked `incomplete`. |

## Building with llama.cpp
```
git clone --depth 1 https://github.com/ggml-org/llama.cpp third_party/llama.cpp
cmake -S third_party/llama.cpp -B third_party/llama.cpp/build -DBUILD_SHARED_LIBS=OFF -DGGML_NATIVE=ON -DLLAMA_CURL=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build third_party/llama.cpp/build -j
cmake -S . -B build/ai -G Ninja -DSCREW_BUILD_GUI=OFF -DSCREW_LLAMA_DIR=$PWD/third_party/llama.cpp
cmake --build build/ai && (cd build/ai && ctest)
```
Without `SCREW_LLAMA_DIR` everything else still builds and `llamaBackendAvailable()` is false.

## Getting Gemma 3 270M (NOT done in this environment)
The weights are not hosted on GitHub (llama.cpp is only the engine); they are distributed through Hugging Face.
The session that built this had no network route to Hugging Face (blocked by policy), so **no Gemma weights were
downloaded or tested**. SCREW never ships a URL or digest it has not been given. On your machine:

1. Open the model's official page on Hugging Face, choose a quantisation (e.g. Q4_K_M or Q8_0), copy the file URL and the
   SHA-256 shown on the file's page.
2. Create `~/.config/screw/ai/models.json`:
```
{"models":[{"id":"gemma-3-270m-it","name":"Gemma 3 270M (instruct)","file":"gemma-3-270m-it-Q4_K_M.gguf",
  "url":"https://huggingface.co/<repo>/resolve/main/<file>.gguf","sha256":"<64 hex from the page>",
  "license":"Gemma terms of use"}]}
```
3. `screw-ai download gemma-3-270m-it` (progress, resumable, refused without a digest), `screw-ai verify gemma-3-270m-it`,
   then `screw-ai chat --model gemma-3-270m-it --ctx 2048`.
   Gemma requires accepting Google's licence terms; if the repo is gated, download the file in a browser and use
   `screw-ai import gemma-3-270m-it FILE.gguf --sha256 HEX`.

## Tests
`tests/test_ai.cpp` (7 tests): catalogue validation, import digest/magic checks, tamper detection, download refusal
without digest or https, conversation persistence and id safety, engine load/stream/determinism/cancel/context limits,
bad-model rejection, history trimming and cancelled-turn handling. The engine tests use `tests/data/tiny-random.gguf`
(159 KB, RANDOM weights, made by `tests/tools/make_tiny_gguf.py`): it proves the pipeline, its text is meaningless and it
says nothing about Gemma's quality or speed. Passing in the plain, RelWithDebInfo+llama and Clang ASan/UBSan+llama trees.

## Not done yet
Real-model verification (answer quality, speed, memory on the target i5-10210U), the GUI chat and side panel, AI tools
(filesystem/terminal/process/window), permission modes and confirmations, the AI cursor, app builder, Windows/Linux/macOS
compatibility layers. Prompt-injection defence will be part of the tool layer (file contents must be treated as data).


## The SCREW AI window
SCREW AI is a normal window (Start menu -> SCREW AI): **Chat** (model box, Load, Unload, Load GGUF..., Download when the
catalogue lists a model, conversation list with New/Delete, white transcript with plain "You:/SCREW AI:" text, Attach file,
Send/Stop, statistics line with tokens, tok/s and stop reason), **Task** (a real activity log; task mode itself needs the
AI tool layer, which is not built) and **Settings** (context, threads, max tokens, temperature, system prompt).
The service lives in the shell, so closing the window does not unload the model, and finished replies are saved by the
service even if the window is closed. Output is filtered by `TextFilter` (strict UTF-8, control characters, special tokens)
and old saved chats are cleaned when displayed. Verified with a tiny random-weight GGUF only; Gemma has not been run here.
