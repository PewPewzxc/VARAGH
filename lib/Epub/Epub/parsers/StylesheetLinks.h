#pragma once

#include <HalStorage.h>

#include <string>
#include <vector>

// Every chapter follows only the style sheets it links; books joined from several volumes often use
// one class name for different things.

// The style sheets linked in the <head> of a chapter, as paths inside the book.
std::vector<std::string> readStylesheetLinks(HalFile& html, const std::string& chapterHref);

// The linked sheets to compile for this chapter alone. Empty: use the rules of the whole book, because
// the chapter links all of its sheets or none that is known. `catalog` has a line "<group>\t<path>" for
// each sheet of the book; files with the same content share a group.
std::vector<std::string> chapterOnlyStylesheets(const std::vector<std::string>& links, const std::string& catalog);
