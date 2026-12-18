// Used when the build has no llama.cpp: the AI library still builds, and says so honestly.
#include "screw/ai/engine.h"

namespace screw::ai {
bool llamaBackendAvailable() noexcept { return false; }
std::unique_ptr<InferenceEngine> createLlamaEngine() { return nullptr; }
}  // namespace screw::ai
