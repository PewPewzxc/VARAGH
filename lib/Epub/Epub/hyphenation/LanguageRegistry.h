#pragma once

#include <cstddef>
#include <string>

#include "LanguageHyphenator.h"

// Returns the Liang-backed hyphenator for a given primary language tag (e.g., "en", "fr").
const LanguageHyphenator* getLanguageHyphenatorForPrimaryTag(const std::string& primaryTag);

// True when this language's table is a download (CROSSINK_HYPHENATION_SD) that is not on the card yet.
bool isHyphenationTableMissing(const std::string& primaryTag);
