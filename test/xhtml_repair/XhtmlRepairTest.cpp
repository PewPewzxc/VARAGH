#include <expat.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <string>

#include "XhtmlRepairStream.h"

namespace {

struct StringPrint final : Print {
  std::string text;
  size_t write(uint8_t c) override {
    text += static_cast<char>(c);
    return 1;
  }
  size_t write(const uint8_t* data, size_t length) override {
    text.append(reinterpret_cast<const char*>(data), length);
    return length;
  }
};

std::string repair(const std::string& input, const size_t chunk = 7) {
  StringPrint out;
  XhtmlRepairStream stream(out);
  for (size_t i = 0; i < input.size(); i += chunk) {
    const size_t length = std::min(chunk, input.size() - i);
    EXPECT_EQ(stream.write(reinterpret_cast<const uint8_t*>(input.data()) + i, length), length);
  }
  EXPECT_TRUE(stream.finish());
  return out.text;
}

// Elements, attributes and text as expat reports them; "ERROR" when it cannot read the file.
std::string events(const std::string& xml) {
  std::string log;
  XML_Parser parser = XML_ParserCreate(nullptr);
  XML_SetUserData(parser, &log);
  XML_SetElementHandler(
      parser,
      [](void* user, const char* name, const char** atts) {
        auto& text = *static_cast<std::string*>(user);
        text += std::string("<") + name;
        for (; *atts; atts += 2) text += std::string(" ") + atts[0] + "=" + atts[1];
        text += ">";
      },
      [](void* user, const char* name) { *static_cast<std::string*>(user) += std::string("</") + name + ">"; });
  XML_SetCharacterDataHandler(parser, [](void* user, const char* s, int len) {
    static_cast<std::string*>(user)->append(s, static_cast<size_t>(len));
  });
  XML_SetDefaultHandlerExpand(parser, [](void* user, const char* s, int len) {
    if (s[0] == '&') static_cast<std::string*>(user)->append(s, static_cast<size_t>(len));
  });
  if (XML_Parse(parser, xml.data(), static_cast<int>(xml.size()), XML_TRUE) != XML_STATUS_OK) {
    log = std::string("ERROR ") + XML_ErrorString(XML_GetErrorCode(parser)) + " in " + xml;
  }
  XML_ParserFree(parser);
  return log;
}

std::string body(const std::string& content) { return events(repair("<html><body>" + content + "</body></html>")); }
std::string expected(const std::string& content) { return "<html><body>" + content + "</body></html>"; }

}  // namespace

TEST(XhtmlRepair, SoundChapterStaysTheSame) {
  const std::string chapter =
      "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" \"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\">\n"
      "<html xmlns=\"http://www.w3.org/1999/xhtml\" xml:lang=\"fa\"><head><title/></head>\n<body class='a b'>"
      "<p id=\"x\" title=\"a &amp; b\">Größe &nbsp;سلام &#x200c;می‌روم<br/>1 &lt; 2 &gt; 0</p><img src=\"a.jpg\"></img>"
      "<p><![CDATA[a<b]]></p><svg viewbox=\"0 0 1 1\"><image xlink:href=\"c.jpg\"/></svg></body></html>\n";
  for (const size_t chunk : {1u, 5u, 1000u}) EXPECT_EQ(events(repair(chapter, chunk)), events(chapter));
}

TEST(XhtmlRepair, MissingAndCrossedEndTags) {
  EXPECT_EQ(body("<div><p>a</p>"), expected("<div><p>a</p></div>"));
  EXPECT_EQ(body("a</div>b</p>"), expected("ab"));
  EXPECT_EQ(body("<b><i>a</b>b</i>"), expected("<b><i>a</i></b>b"));
  EXPECT_EQ(body("a<br>b<hr><img src=\"x.jpg\" alt=\"y\">"),
            expected("a<br></br>b<hr></hr><img src=x.jpg alt=y></img>"));
  EXPECT_EQ(body("<p>a<p>b<ul><li>1<li>2</ul>"), expected("<p>a</p><p>b<ul><li>1</li><li>2</li></ul></p>"));
  EXPECT_EQ(events(repair("<html><body><p>cut off <a href=\"no")),
            "<html><body><p>cut off <a href=no></a></p></body></html>");
}

TEST(XhtmlRepair, StrayCharacters) {
  EXPECT_EQ(body("Tom & Jerry, AT&T; 1 < 2 <3"), expected("Tom & Jerry, AT&T; 1 < 2 <3"));
  EXPECT_EQ(body("a\x01" "b&#1;&#xD800;&#x41;"), expected("abA"));
  EXPECT_EQ(body("caf\xE9 \x93q\x94 \xD8\xB3"), expected("café “q” س"));
  EXPECT_EQ(events(repair("<?xml version='1.0' encoding='windows-1252'?><html>\xC3\xA4</html>")), "<html>Ã¤</html>");
}

TEST(XhtmlRepair, AttributesAndOldHtml) {
  EXPECT_EQ(body("<TD NOWRAP width=50% Class=\"a\" class=\"b\" title='x & <y'>t</td>"),
            expected("<td nowrap= width=50% class=a title=x & <y>t</td>"));
  EXPECT_EQ(body("<!-- a -- b --><style>p > a {}</style><script>if (a<b && c) x('</p>');</script>t"),
            expected("<style></style><script></script>t"));
  EXPECT_EQ(events(repair("<p>one</p><p>two</p>")), "<html><p>one</p><p>two</p></html>");
  EXPECT_EQ(events(repair("")), "<html></html>");
}

TEST(XhtmlRepair, AnyDamageStillGivesReadableXml) {
  const std::string chapter =
      "<?xml version=\"1.0\"?><!DOCTYPE html><html><head><style>a{}</style></head><body><div class=\"x\">"
      "<p>text &amp; more <b>bold</b><br/>سلام</p><!-- note --><img src='a.jpg'/><![CDATA[x]]></div></body></html>";
  std::mt19937 random(7);
  const std::string bytes = "<>&;\"'/=! -[]?ab\xD8\xFF";
  for (int round = 0; round < 20000; ++round) {
    std::string damaged = chapter;
    for (int i = 0; i < 1 + round % 6; ++i) {
      const size_t at = random() % damaged.size();
      if (random() % 3 == 0) {
        damaged.erase(at, 1 + random() % 12);
      } else {
        damaged[at] = bytes[random() % bytes.size()];
      }
      if (damaged.empty()) break;
    }
    if (damaged.empty() || damaged[0] == '\xFF') continue;
    ASSERT_NE(events(repair(damaged)).substr(0, 5), "ERROR") << damaged << "\n" << events(repair(damaged));
  }
}
