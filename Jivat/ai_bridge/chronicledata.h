#pragma once

#include <rapidjson/document.h>

#include <string_view>

#include "game/chronicle.h"

// Display text, identifiers and paths retain UTF-8.
ChronicleData parseChronicle(const rapidjson::Value& doc);
ChronicleData parseChronicle(std::string_view json);
FateCard parseFateCard(const rapidjson::Value& doc);
FateCard parseFateCard(std::string_view json);
