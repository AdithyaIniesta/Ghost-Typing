#pragma once
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// Pairs of positions (in `before`, in `after`) that stayed the same, in order.
std::vector<std::pair<std::size_t, std::size_t>> unchanged_items(const std::vector<std::string>& before,
                                                                 const std::vector<std::string>& after);

// 0 = nothing in common, 1 = the same text.
double similarity(const std::string& first, const std::string& second);
