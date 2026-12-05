// One ONNX Runtime environment for the whole Sidecar (the runtime wants a single one per process).
#pragma once

#ifdef SIDECAR_HAS_ONNX
#include <memory>
#include <string>

#include <onnxruntime_cxx_api.h>

namespace sidecar {

Ort::Env& ortEnv();
// A CPU session for a model file: threads for one run, memory arena off so a finished run gives memory back.
std::unique_ptr<Ort::Session> openSession(const std::string& path, int threads);

} // namespace sidecar
#endif
