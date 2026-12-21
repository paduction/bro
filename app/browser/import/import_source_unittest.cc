#include "bro/browser/import/import_source.h"

#include <algorithm>
#include <string>
#include <vector>

#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/test/scoped_command_line.h"
#include "bro/browser/spaces/import_root.h"
#include "sql/database.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace bro::importer {
namespace {

class ImportSourceTest : public testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(home_.CreateUniqueTempDir());
    command_line_.GetProcessCommandLine()->AppendSwitchPath(
        spaces::kImportRootSwitch, home_.GetPath());
  }

  // Writes a file of ~/Library, making its folder.
  void Write(const char* path, const std::string& content = "x") {
    const base::FilePath file = home_.GetPath().Append("Library").Append(path);
    ASSERT_TRUE(base::CreateDirectory(file.DirName()));
    ASSERT_TRUE(base::WriteFile(file, content));
  }

  base::ScopedTempDir home_;
  base::test::ScopedCommandLine command_line_;
};

TEST_F(ImportSourceTest, NothingThere) {
  EXPECT_TRUE(DetectImportSources().empty());
}

TEST_F(ImportSourceTest, FindsBrowsers) {
  Write("Application Support/Arc/StorableSidebar.json");
  Write("Application Support/Arc/User Data/Default/History");
  Write("Application Support/Google/Chrome/Local State",
        R"({"profile": {"last_used": "Profile 1", "info_cache": {
            "Default": {"name": "Maison"}, "Profile 1": {"name": "Travail"},
            "Profile 2": {"name": "Vide"}, "../Ailleurs": {"name": "X"}}}})");
  Write("Application Support/Google/Chrome/Default/History");
  Write("Application Support/Google/Chrome/Profile 1/Bookmarks");
  Write("Application Support/Google/Ailleurs/History");
  // A profile in its folder itself, and no list of profiles.
  Write("Application Support/com.operasoftware.Opera/Login Data");
  Write("Application Support/zen/profiles.ini",
        "[Profile0]\nPath=Profiles/a\nDefault=1\n");
  Write("Application Support/zen/Profiles/a/places.sqlite");
  // Its profile is gone.
  Write("Application Support/Firefox/profiles.ini",
        "[Profile0]\nPath=Profiles/a\n");

  const std::vector<ImportSource> sources = DetectImportSources();
  EXPECT_TRUE(sources[0].profile_names.empty());
  ASSERT_EQ(5u, sources.size());
  EXPECT_EQ("Arc", sources[0].name);
  ASSERT_EQ(1u, sources[0].profiles.size());
  // The last used first.
  EXPECT_EQ("Chrome (Travail)", sources[1].name);
  EXPECT_EQ("Chrome (Maison)", sources[2].name);
  EXPECT_EQ("Chrome Safe Storage", sources[1].keychain_service);
  EXPECT_EQ("Opera", sources[3].name);
  EXPECT_EQ("Zen", sources[4].name);
  EXPECT_TRUE(sources[4].keychain_service.empty());
  EXPECT_EQ(SourceKind::kZen, sources[4].kind);
}

// The sign-ins of the first Space's profile, not of the last one used.
TEST_F(ImportSourceTest, ArcProfiles) {
  Write("Application Support/Arc/StorableSidebar.json",
        R"({"sidebar": {"containers": [{"items": [], "spaces": [
            "S1", {"id": "S1", "title": "A", "profile": {"custom":
                {"_0": {"directoryBasename": "Profile 1"}}}},
            "S2", {"id": "S2", "title": "B"}]}]}})");
  Write("Application Support/Arc/User Data/Local State",
        R"({"profile": {"last_used": "Default", "info_cache": {
            "Default": {"name": "Perso"},
            "Profile 1": {"name": "Bureau"}}}})");
  Write("Application Support/Arc/User Data/Default/Cookies");
  Write("Application Support/Arc/User Data/Profile 1/Cookies");
  const std::vector<ImportSource> sources = DetectImportSources();
  ASSERT_EQ(1u, sources.size());
  EXPECT_EQ((std::vector<std::string>{"Perso", "Bureau"}),
            sources[0].profile_names);
  EXPECT_EQ(1u, sources[0].cookies_profile);
}

TEST_F(ImportSourceTest, MozillaProfiles) {
  Write("Application Support/Firefox/profiles.ini",
        "[Profile0]\nName=un\nPath=Profiles/a\nStoreID=ab12\n"
        "[Profile1]\nName=vide\nPath=Profiles/vide\n"
        "[Profile2]\nName=ailleurs\nPath=../x\n");
  Write("Application Support/Firefox/Profiles/a/places.sqlite");
  Write("Application Support/Firefox/Profiles/b/places.sqlite");
  EXPECT_EQ("Firefox", DetectImportSources()[0].name);
  // With the ones of Firefox's new profiles menu.
  Write("Application Support/Firefox/Profile Groups/x");
  sql::Database db{sql::DatabaseOptions(), sql::Database::Tag("Test")};
  ASSERT_TRUE(db.Open(home_.GetPath().Append(
      "Library/Application Support/Firefox/Profile Groups/ab12.sqlite")));
  ASSERT_TRUE(
      db.Execute("CREATE TABLE Profiles(id INTEGER, path TEXT, name TEXT)"));
  ASSERT_TRUE(db.Execute(
      "INSERT INTO Profiles VALUES (1, 'Profiles/a', 'Maison'), "
      "(2, 'Profiles/b', 'Travail')"));
  const std::vector<ImportSource> sources = DetectImportSources();
  ASSERT_EQ(2u, sources.size());
  EXPECT_EQ("Firefox (Maison)", sources[0].name);
  EXPECT_EQ("Firefox (Travail)", sources[1].name);
}

TEST(ImportSourceTypesTest, ByKind) {
  ImportSource source{.kind = SourceKind::kFile};
  source.profiles = {base::FilePath("/x/mots de passe.CSV")};
  EXPECT_EQ(std::vector<DataType>{DataType::kPasswords}, TypesOf(source));
  source.profiles = {base::FilePath("/x/Safari.zip")};
  EXPECT_EQ(3u, TypesOf(source).size());
  source.kind = SourceKind::kChromium;
  EXPECT_TRUE(std::ranges::contains(TypesOf(source), DataType::kCookies));
  source.kind = SourceKind::kFirefox;
  EXPECT_TRUE(std::ranges::contains(TypesOf(source), DataType::kPasswords));
  EXPECT_FALSE(std::ranges::contains(TypesOf(source), DataType::kExtensions));
  // Arc, with its Spaces but no profile to read.
  source.kind = SourceKind::kArc;
  EXPECT_TRUE(std::ranges::contains(TypesOf(source), DataType::kCookies));
  source.profiles.clear();
  EXPECT_EQ((std::vector<DataType>{DataType::kSpaces, DataType::kArchive}),
            TypesOf(source));
}

TEST(ImportSourceProfilesTest, MozillaOrder) {
  const MozillaIni ini = ParseMozillaIni(
      "[Profile1]\r\nName=a\r\nPath=Profiles/a\r\n"
      "[Profile0]\r\nPath=Profiles/b\r\nDefault=1\r\nStoreID=x1\r\n"
      "[Profile2]\r\nName=c\r\nPath=Profiles/install\r\nStoreID=x1\r\n"
      "[General]\r\nVersion=2\r\n"
      "[Install12]\r\nDefault=Profiles/install");
  ASSERT_EQ(3u, ini.profiles.size());
  EXPECT_EQ("Profiles/install", ini.profiles[0].path);
  EXPECT_EQ("c", ini.profiles[0].name);
  EXPECT_EQ("Profiles/b", ini.profiles[1].path);
  EXPECT_EQ("Profiles/a", ini.profiles[2].path);
  EXPECT_EQ(std::vector<std::string>{"x1"}, ini.groups);
  EXPECT_TRUE(ParseMozillaIni("n'importe quoi").profiles.empty());
}

}  // namespace
}  // namespace bro::importer
