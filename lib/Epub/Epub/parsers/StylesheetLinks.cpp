#include "StylesheetLinks.h"

#include <FsHelpers.h>
#include <expat.h>
#include <strings.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {
constexpr size_t MAX_LINKS = 64;

struct LinkScan {
  XML_Parser parser;
  std::string base;
  std::vector<std::string> paths;

  static void XMLCALL start(void* userData, const XML_Char* name, const XML_Char** atts) {
    auto& self = *static_cast<LinkScan*>(userData);
    if (strcasecmp(name, "body") == 0 || self.paths.size() >= MAX_LINKS) {
      XML_StopParser(self.parser, XML_FALSE);
      return;
    }
    if (strcasecmp(name, "link") != 0) return;
    const char* rel = "";
    std::string href;
    for (; atts && atts[0]; atts += 2) {
      if (strcasecmp(atts[0], "rel") == 0) rel = atts[1];
      if (strcasecmp(atts[0], "href") == 0) href = atts[1];
    }
    // "alternate stylesheet" is one the reader would have to choose.
    if (strcasecmp(rel, "stylesheet") != 0) return;
    href.resize(std::min(href.size(), href.find_first_of("?#")));
    if (href.empty()) return;
    self.paths.push_back(FsHelpers::normalisePath(FsHelpers::decodeUriEscapes(self.base + href)));
  }
};
}  // namespace

std::vector<std::string> readStylesheetLinks(HalFile& html, const std::string& chapterHref) {
  LinkScan scan{XML_ParserCreate(nullptr), chapterHref.substr(0, chapterHref.rfind('/') + 1), {}};
  if (!scan.parser) return {};
  XML_SetUserData(scan.parser, &scan);
  XML_SetStartElementHandler(scan.parser, LinkScan::start);
  char buffer[512];
  int length;
  while ((length = html.read(buffer, sizeof(buffer))) > 0 &&
         XML_Parse(scan.parser, buffer, length, XML_FALSE) == XML_STATUS_OK) {
  }
  XML_ParserFree(scan.parser);
  return std::move(scan.paths);
}

std::vector<std::string> chapterOnlyStylesheets(const std::vector<std::string>& links, const std::string& catalog) {
  std::vector<std::string> result;
  std::vector<unsigned long> groups;
  for (const auto& link : links) {
    const size_t at = catalog.find("\t" + link + "\n");
    if (at == std::string::npos) continue;
    const size_t line = at == 0 ? 0 : catalog.rfind('\n', at - 1) + 1;
    const unsigned long group = strtoul(catalog.c_str() + line, nullptr, 10);
    if (std::find(groups.begin(), groups.end(), group) != groups.end()) continue;
    groups.push_back(group);
    result.push_back(link);
  }

  std::vector<unsigned long> bookGroups;
  for (size_t tab = catalog.find('\t'); tab != std::string::npos; tab = catalog.find('\t', tab + 1)) {
    const size_t line = tab == 0 ? 0 : catalog.rfind('\n', tab - 1) + 1;
    const unsigned long group = strtoul(catalog.c_str() + line, nullptr, 10);
    if (std::find(bookGroups.begin(), bookGroups.end(), group) == bookGroups.end()) bookGroups.push_back(group);
  }
  if (groups.size() == bookGroups.size()) result.clear();
  return result;
}
