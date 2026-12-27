#pragma once
#include <string>

#include <nlohmann/json.hpp>

// The meaning of an English word, from the dictionary beside the program. Works
// without internet. Returns {"word": ..., "entries": [{"word", "kinds", "old"}]};
// a form such as "vacated" is found under "vacate".
nlohmann::json meaning_of(const std::string& word);
