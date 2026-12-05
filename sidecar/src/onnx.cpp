#include "onnx.hpp"

#include <cstdlib>

#ifdef SIDECAR_HAS_ONNX
namespace sidecar {

Ort::Env& ortEnv() {
    static Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "finstack-sidecar"};
    return env;
}

std::unique_ptr<Ort::Session> openSession(const std::string& path, int threads) {
    Ort::SessionOptions so;
    so.SetIntraOpNumThreads(threads);
    so.SetInterOpNumThreads(1);
    // Tuning knobs for trying out memory and speed (SIDECAR_ORT_LEVEL 0-3, SIDECAR_ORT_PREPACK 0/1, SIDECAR_ORT_PATTERN 0/1).
    const char* level = std::getenv("SIDECAR_ORT_LEVEL");
    const int lv = level ? std::atoi(level) : 3;
    so.SetGraphOptimizationLevel(lv <= 0 ? GraphOptimizationLevel::ORT_DISABLE_ALL
                                 : lv == 1 ? GraphOptimizationLevel::ORT_ENABLE_BASIC
                                 : lv == 2 ? GraphOptimizationLevel::ORT_ENABLE_EXTENDED
                                           : GraphOptimizationLevel::ORT_ENABLE_ALL);
    if (const char* p = std::getenv("SIDECAR_ORT_PREPACK"); p && std::string(p) == "0") so.AddConfigEntry("session.disable_prepacking", "1");
    if (const char* p = std::getenv("SIDECAR_ORT_PATTERN"); p && std::string(p) == "0") so.DisableMemPattern();
    so.DisableCpuMemArena();
    return std::make_unique<Ort::Session>(ortEnv(), path.c_str(), so);
}

} // namespace sidecar
#endif
