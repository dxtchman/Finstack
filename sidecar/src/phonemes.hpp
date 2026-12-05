// Turning a DJ line into the sounds the voice model says, without eSpeak: a pronunciation dictionary (Kokoro's own
// English dictionaries: "word sound sound ...", one word a line), with numbers, years, times and common abbreviations
// read out first, and letters spelled for words it doesn't know.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

namespace sidecar {

class Phonemizer {
public:
    // False when the dictionary file couldn't be read.
    bool load(const std::string& lexiconPath);
    bool loaded() const { return !words_.empty(); }

    // The line as sentences, each a list of sounds (the dictionary's symbols, with punctuation kept as its own symbol
    // so the voice pauses), ready for the model's token table.
    std::vector<std::vector<std::string>> sentences(const std::string& text) const;

    // The line as plain words, numbers and abbreviations spelled out ("Track 2 by AC/DC" → "track two by a c d c"):
    // exposed for tests.
    static std::vector<std::string> words(const std::string& text);

private:
    void say(const std::string& word, std::vector<std::string>& out) const;
    std::unordered_map<std::string, std::vector<std::string>> words_;
};

} // namespace sidecar
