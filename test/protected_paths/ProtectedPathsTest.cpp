#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>

#include "network/ProtectedPaths.h"

using protectedpaths::isHiddenFromListing;
using protectedpaths::isPluginPath;
using protectedpaths::isSensitivePath;

TEST(ProtectedPaths, CredentialStoresAreSensitive) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/opds.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/koreader.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json.tmp"));
  EXPECT_TRUE(isSensitivePath("/.CrossPoint/WIFI.json"));
}

TEST(ProtectedPaths, SpellingVariantsCannotDodgeTheMatch) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/./wifi.json"));
  EXPECT_TRUE(isSensitivePath("//.crosspoint//wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/plugins/../wifi.json"));
  EXPECT_TRUE(isSensitivePath(".crosspoint/opds.json"));
}

TEST(ProtectedPaths, NamesSdFatWouldTrimOrAliasStillMatch) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json."));
  EXPECT_TRUE(isSensitivePath("/.crosspoint./wifi.json"));
  EXPECT_TRUE(isSensitivePath("/ .crosspoint/ wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint ./opds.json"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/WIFI~1.JSO"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/WIFI~1.JSO"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1"));                 // WebDAV PROPFIND would list the stores
  EXPECT_FALSE(isSensitivePath("/Books/Photos/IMG~1.JPG"));  // too deep to reach a store
  EXPECT_FALSE(isSensitivePath("/Books/a~b.epub"));
}

TEST(ProtectedPaths, EverythingElseStaysReachable) {
  EXPECT_FALSE(isSensitivePath("/.crosspoint/settings.json"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/library.idx"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/month-wallpaper.json"));
  EXPECT_FALSE(isSensitivePath("/.fonts/Noto/Noto_14.cpfont"));
  EXPECT_FALSE(isSensitivePath("/Books/wifi.json"));
}

TEST(ProtectedPaths, PluginPathRules) {
  EXPECT_FALSE(isPluginPath("/.crosspoint/plugins/../wifi.json"));
  EXPECT_FALSE(isPluginPath("/.crosspoint/./koreader.json"));
  EXPECT_FALSE(isPluginPath("relative/path"));
  EXPECT_FALSE(isPluginPath("/"));
  EXPECT_TRUE(isPluginPath("/.crosspoint/month-wallpaper.json"));
  EXPECT_TRUE(isPluginPath("/Books/new.epub"));
}

TEST(ProtectedPaths, FirmwareStagingDirIsSensitiveAtAnyDepth) {
  EXPECT_STREQ(protectedpaths::FW_STAGE_DIR, "/.crosspoint/fwstage");
  for (const char* path : {"/.crosspoint/fwstage", "/.crosspoint/fwstage/", "/.crosspoint/fwstage/firmware.bin",
                           "/.crosspoint/fwstage/firmware.bin.part", "/.crosspoint/fwstage/a/b/c/firmware.bin",
                           "/.crosspoint/fwstage.tmp"}) {
    EXPECT_TRUE(isSensitivePath(path)) << path;
    EXPECT_FALSE(isPluginPath(path)) << path;
  }
}

TEST(ProtectedPaths, FirmwareStagingDirSpellingVariantsStillMatch) {
  for (const char* path : {"//.crosspoint//fwstage//firmware.bin", "/.crosspoint/./fwstage/./firmware.bin",
                           "/.crosspoint/plugins/../fwstage/firmware.bin", "/.crosspoint/fwstage/x/../firmware.bin",
                           "/Books/../.crosspoint/fwstage/firmware.bin", "/../.crosspoint/fwstage/firmware.bin",
                           ".crosspoint/fwstage/firmware.bin", "/.CROSSPOINT/FwStage/FIRMWARE.BIN",
                           "/.crosspoint./fwstage. ./firmware.bin", "/ .crosspoint / fwstage /firmware.bin"}) {
    EXPECT_TRUE(isSensitivePath(path)) << path;
  }
}

TEST(ProtectedPaths, FirmwareStagingDirShortAliasesStillMatch) {
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/fwstage/firmware.bin"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/FWSTAG~1/FIRMWA~1.BIN"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/FWSTAG~1/firmware.bin"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/fwstage/FIRMWA~1.BIN"));
  EXPECT_TRUE(isSensitivePath("/Books/../CROSSP~1/fwstage/firmware.bin"));
  // SdFat writes "~" and four hex digits when "~1" is already taken.
  EXPECT_TRUE(isSensitivePath("/CRO~A3F2/fwstage/firmware.bin"));
  EXPECT_TRUE(isSensitivePath("/cro~beef/wifi.json"));
  EXPECT_FALSE(isSensitivePath("/abc~wxyz.txt"));
  EXPECT_FALSE(isSensitivePath("/abcd~cafe.txt"));
  EXPECT_FALSE(isSensitivePath("/ab~cafe.txt"));
  EXPECT_FALSE(isSensitivePath("/a~b.txt"));
}

// Installing a plugin file over a directory renames the directory away, which
// would take the staging directory with it.
TEST(ProtectedPaths, PluginsCannotReplaceAParentDirectory) {
  for (const char* path :
       {"/.crosspoint", "/.crosspoint/", "//.CROSSPOINT.", "/ .crosspoint", "/./.crosspoint/.", "//", "/./", "/ "}) {
    EXPECT_FALSE(isPluginPath(path)) << path;
  }
  EXPECT_FALSE(isSensitivePath("/.crosspoint"));  // still browsable
  EXPECT_TRUE(isPluginPath("/.crosspoint/plugins/x/a.json"));
  EXPECT_TRUE(isPluginPath("/.crosspoint/plugins"));
  EXPECT_TRUE(isPluginPath("/.cross"));
  EXPECT_TRUE(isPluginPath("/.crosspoint.json"));
  EXPECT_TRUE(isPluginPath("/Books"));
}

TEST(ProtectedPaths, StagingNameElsewhereStaysReachable) {
  EXPECT_FALSE(isSensitivePath("/fwstage/firmware.bin"));
  EXPECT_FALSE(isSensitivePath("/Books/.crosspoint/fwstage/firmware.bin"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/plugins/fwstage/main.js"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/fwstage/../settings.json"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/fwstag"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint"));
  EXPECT_FALSE(isSensitivePath("/"));
}

TEST(ProtectedPaths, ListingHidesProtectedEntriesOnly) {
  EXPECT_TRUE(isHiddenFromListing("/.crosspoint/fwstage"));
  EXPECT_TRUE(isHiddenFromListing("/.crosspoint/FWSTAGE"));
  EXPECT_TRUE(isHiddenFromListing("/.crosspoint/wifi.json"));
  EXPECT_FALSE(isHiddenFromListing("/.crosspoint"));
  EXPECT_FALSE(isHiddenFromListing("/.crosspoint/settings.json"));
  // A real file whose own name looks like an alias must not vanish.
  EXPECT_FALSE(isHiddenFromListing("/REPORT~1.PDF"));
}

namespace {

// The web handlers do not build on the host, so check their source: inside
// `function`, `guard` must come before the first `use` of the path.
void expectGuardedBefore(const std::string& file, const std::string& function, const std::string& guard,
                         const std::string& use) {
  SCOPED_TRACE(file + ": " + function);
  const std::string here = __FILE__;
  std::ifstream in(here.substr(0, here.rfind("test/protected_paths/")) + "src/network/" + file);
  const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const size_t begin = source.find(function);
  ASSERT_NE(begin, std::string::npos);
  const std::string body = source.substr(begin, source.find("\n}\n", begin) - begin);
  const size_t guardAt = body.find(guard);
  const size_t useAt = body.find(use);
  ASSERT_NE(guardAt, std::string::npos);
  ASSERT_NE(useAt, std::string::npos);
  EXPECT_LT(guardAt, useAt);
}

}  // namespace

TEST(ProtectedPaths, WebServerEntryPointsCheckBeforeTouchingTheCard) {
  const std::string web = "CrossPointWebServer.cpp";
  const std::string item = "isSensitivePath(itemPath.c_str())";
  const std::string itemOrNew = item + " || protectedpaths::isSensitivePath(newPath.c_str())";
  expectGuardedBefore(web, "::handleUpload(UploadState& state)", "isSensitivePath(filePath.c_str())",
                      "Storage.openFileForWrite(");
  expectGuardedBefore(web, "::onWebSocketEvent(uint8_t", "isSensitivePath(filePath.c_str())",
                      "Storage.openFileForWrite(");
  expectGuardedBefore(web, "::handleCreateFolder()", "isSensitivePath(folderPath.c_str())", "Storage.");
  expectGuardedBefore(web, "::handleRename()", itemOrNew, "ClippingStore::moveBook(");
  expectGuardedBefore(web, "::handleMove()", itemOrNew, "ClippingStore::moveBook(");
  expectGuardedBefore(web, "::handleDelete()", item, "Storage.");
  expectGuardedBefore(web, "::handleDownload()", item, "Storage.");
  expectGuardedBefore(web, "::handleFileListData()", "isSensitivePath(currentPath.c_str())", "scanFiles(");
  expectGuardedBefore(web, "::scanFiles(", "isHiddenFromListing(", "callback(info)");
  expectGuardedBefore(web, "::handleFetch()", "isPluginPath(dest)", "Storage.");
  expectGuardedBefore(web, "::handlePluginFsUpload()", "isPluginPath(st.path)", "Storage.openFileForWrite(");
  expectGuardedBefore(web, "::handleBookKey()", "isPluginPath(path)", "bookkey::write(");
}

TEST(ProtectedPaths, WebDavMethodsCheckBeforeTouchingTheCard) {
  const std::string dav = "WebDAVHandler.cpp";
  const std::string both = "isProtectedPath(srcPath) || isProtectedPath(dstPath)";
  expectGuardedBefore(dav, "::isProtectedPath(", "isSensitivePath(path.c_str())", "return false;");
  expectGuardedBefore(dav, "::raw(", "isProtectedPath(_putPath)", "Storage.");
  for (const char* method :
       {"::handlePropfind(", "::handleGet(", "::handleHead(", "::handlePut(", "::handleDelete(", "::handleMkcol("}) {
    expectGuardedBefore(dav, method, "isProtectedPath(path)", "Storage.");
  }
  expectGuardedBefore(dav, "::handleMove(", both, "Storage.");
  expectGuardedBefore(dav, "::handleCopy(", both, "Storage.");
}
