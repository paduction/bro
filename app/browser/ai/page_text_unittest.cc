#include "bro/browser/ai/page_text.h"

#include <string>

#include "testing/gtest/include/gtest/gtest.h"

namespace bro::ai {
namespace {

TEST(PageTextTest, TitleDescriptionImage) {
  const PageText page = ReadPage(R"(<!doctype html><html><head>
<meta charset="UTF-8"><title>
  Casque &amp; micro | Boutique</title>
<META NAME=description CONTENT="L&#39;essentiel">
<meta property="og:title" content="Casque &eacute;toil&#xE9;">
<meta content='https://example.com/a.jpg?w=1&amp;h=2' property='og:image'>
</head><body><p>Bonjour</p></body></html>)");
  EXPECT_EQ("Casque étoilé", page.title);
  EXPECT_EQ("L'essentiel", page.description);
  EXPECT_EQ("https://example.com/a.jpg?w=1&h=2", page.image);
  EXPECT_EQ("utf-8", page.charset);
  EXPECT_EQ("Bonjour", page.text);
  EXPECT_FALSE(page.asks_password);

  EXPECT_EQ("Casque & micro", ReadPage("<title>Casque &amp; micro").title);
}

TEST(PageTextTest, TextWithoutScriptsNorDrawings) {
  const PageText page = ReadPage(
      "<style>p{color:red}</style><h1>Prix</h1><p>Il   vaut\n <b>12</b>&nbsp;€"
      "</p><script>if (a < b) { '</p>' }</script><!-- caché -->"
      "<svg><title>logo</title><text>x</text></svg><ul><li>un<li>deux</ul>"
      "<template><p>non</p></template>3 < 4");
  EXPECT_EQ("Prix\nIl vaut 12 €\nun\ndeux\n3 < 4", page.text);
  EXPECT_EQ("", page.title);
}

TEST(PageTextTest, MenusLeftOut) {
  const std::string article(300, 'a');
  EXPECT_EQ(article, ReadPage("<nav>Accueil</nav><main>" + article +
                              "</main><footer>Mentions</footer>")
                         .text);
  // Little outside of them, or one never closed: all is kept.
  EXPECT_EQ("Accueil\ncourt",
            ReadPage("<nav>Accueil</nav><main>court</main>").text);
  EXPECT_EQ("Accueil\n" + article,
            ReadPage("<nav>Accueil<main>" + article).text);
}

TEST(PageTextTest, Password) {
  EXPECT_TRUE(ReadPage("<form><input type=password></form>").asks_password);
  EXPECT_TRUE(ReadPage("<INPUT name=p TYPE='Password'/>").asks_password);
  EXPECT_FALSE(ReadPage("<input type=text>").asks_password);
}

TEST(PageTextTest, BrokenPages) {
  for (const char* html :
       {"", "<", "</", "<!", "<!--", "<a", "<a b", "<a b=", "<a b='", "<a b=c",
        "<meta content=\"", "<script>", "<script", "</script", "&", "&#",
        "&#x;", "&#99999999999;", "&;", "<title>", "<p/", "<>", "\xC2",
        "<svg></svg></svg><", "<meta charset"}) {
    ReadPage(html);
    DeclaredCharset(html);
  }
  EXPECT_EQ("a & b &c; &#0; &inconnu;",
            DecodeEntities("a &amp; b &c; &#0; &inconnu;"));
}

TEST(PageTextTest, LongPagesAreCut) {
  std::string html = "<p>";
  for (int i = 0; i < 100'000; ++i) {
    html += "é";
  }
  const PageText page = ReadPage(html);
  EXPECT_LE(page.text.size(), 60'000u);
  EXPECT_GT(page.text.size(), 59'000u);
}

TEST(PageTextTest, Charset) {
  EXPECT_EQ("iso-8859-1",
            DeclaredCharset("<meta http-equiv='Content-Type' "
                            "content='text/html; charset=ISO-8859-1'>"));
  EXPECT_EQ("", DeclaredCharset("<title>a</title>"));
}

}  // namespace
}  // namespace bro::ai
