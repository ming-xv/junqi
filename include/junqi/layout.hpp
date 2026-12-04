#pragma once
#include "junqi/budget.hpp"
#include <random>
#include <string>
#include <vector>

namespace jq {

// Returns a small set of valid baseline deployments (used as safe fallback).
std::vector<std::string> defaultLayouts();

// Horizontally mirrors a valid 25-character own deployment string.
std::string mirrorLayout(const std::string& layout);

// Generates a uniformly valid random deployment respecting all Junqi rules
// (Flag in HQ, Mines in last two rows, Bombs not in front row).
std::string generateRandomLayout(std::mt19937_64& rng, Budget* budget = nullptr);

} // namespace jq
