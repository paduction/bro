#include "bro/browser/webkit/webkit_sites.h"

#include "testing/gtest/include/gtest/gtest.h"
#include "url/gurl.h"

namespace bro::webkit {

TEST(WebKitSitesTest, Players) {
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.netflix.com/browse")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://netflix.com/")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.disneyplus.com/fr-fr")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://open.spotify.com/playlist/1")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://music.amazon.fr/")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.deezer.com/fr/")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://play.hbomax.com/")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.canalplus.com/")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.tf1.fr/tf1/direct")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://tv.youtube.com/")));
}

TEST(WebKitSitesTest, NotPlayers) {
  // Other sites sign in through them: they stay where they are.
  EXPECT_FALSE(IsWebKitSite(GURL("https://accounts.spotify.com/authorize")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://login.tidal.com/authorize")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.youtube.com/watch?v=1")));
  // They play without protection.
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.arte.tv/fr/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.bbc.co.uk/iplayer")));
  EXPECT_FALSE(IsWebKitSite(GURL("file:///netflix.com")));
  EXPECT_FALSE(IsWebKitSite(GURL("chrome://netflix.com/")));
  EXPECT_FALSE(IsWebKitSite(GURL("http://127.0.0.1/")));
  EXPECT_FALSE(IsWebKitSite(GURL()));
}

TEST(WebKitSitesTest, MisleadingHosts) {
  EXPECT_FALSE(IsWebKitSite(GURL("https://netflix.com.example.org/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://notnetflix.com/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://netflix.com@example.org/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://music.amazon.example.org/")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://music.amazon.com.example.org/")));
  EXPECT_FALSE(
      IsWebKitSite(GURL("https://amazon.fr.example.org/gp/video/home")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://example.org/www.netflix.com")));
  // Not a trick: the same host, written whole.
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.netflix.com./browse")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://WWW.NETFLIX.COM/browse")));
}

TEST(WebKitSitesTest, PartsOfSites) {
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.amazon.fr/gp/video")));
  EXPECT_TRUE(
      IsWebKitSite(GURL("https://www.amazon.co.uk/gp/video/storefront?a=b")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://amazon.de/Prime-Video/b?node=1")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.amazon.com/prime-video")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.amazon.fr/-/en/gp/video/home")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/-/en")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/-/en/gp/cart")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/gp/videogames")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/dp/gp/video")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.amazon.fr/s?k=/gp/video")));
  // Its sign-in and its other hosts.
  EXPECT_FALSE(IsWebKitSite(GURL("https://aws.amazon.com/gp/video")));
  EXPECT_TRUE(IsWebKitSite(GURL("https://www.itv.com/watch/news/1")));
  EXPECT_FALSE(IsWebKitSite(GURL("https://www.itv.com/news")));
}

TEST(WebKitSitesTest, Names) {
  EXPECT_EQ(WebKitSiteName(GURL("https://listen.tidal.com/a")), "tidal.com");
  EXPECT_EQ(WebKitSiteName(GURL("https://www.deezer.com/fr/")), "deezer.com");
  EXPECT_EQ(WebKitSiteName(GURL("https://www.amazon.fr/gp/video")),
            "amazon.fr");
  EXPECT_EQ(WebKitSiteName(GURL("https://www.example.org/a")), "example.org");
  EXPECT_EQ(WebKitSiteName(GURL("https://a.example.org/")), "a.example.org");
  EXPECT_EQ(WebKitSiteName(GURL("about:blank")), "");
}

TEST(WebKitSitesTest, SharedSignIns) {
  EXPECT_TRUE(IsSharedSignIn(GURL("https://accounts.google.com/o/oauth2")));
  EXPECT_TRUE(IsSharedSignIn(GURL("https://appleid.apple.com/auth")));
  EXPECT_TRUE(
      IsSharedSignIn(GURL("https://www.facebook.com/v19.0/dialog/oauth")));
  EXPECT_FALSE(IsSharedSignIn(GURL("https://www.facebook.com/netflix")));
  EXPECT_FALSE(
      IsSharedSignIn(GURL("https://accounts.google.com.example.org/")));
  EXPECT_FALSE(IsSharedSignIn(GURL("http://accounts.google.com/")));
}

}  // namespace bro::webkit
