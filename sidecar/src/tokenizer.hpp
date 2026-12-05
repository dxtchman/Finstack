// GPT-2's byte-pair tokenizer (tiktoken's r50k_base), as CLAP2's text half reads sentences.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace sidecar {

class BpeTokenizer {
public:
    // The .tiktoken file: one "<base64 bytes> <rank>" per line.
    bool load(const std::string& path);
    bool loaded() const { return !ranks_.empty(); }
    // The text's token ids (no start, end or padding).
    std::vector<int64_t> encode(const std::string& text) const;

private:
    void bytePairs(const std::string& piece, std::vector<int64_t>& out) const;
    std::unordered_map<std::string, int64_t> ranks_;
};

} // namespace sidecar
