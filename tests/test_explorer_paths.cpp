#include "screw/explorer/path_utils.h"
#include "test_framework.h"

using namespace screw::explorer;

namespace {
std::string norm(std::string_view p) { return normalizePath(p).value_or("<invalid>"); }
std::string join(std::string_view d, std::string_view n) { return joinPath(d, n).value_or("<invalid>"); }
}  // namespace

SCREW_TEST(normalizePath_collapsesAndResolves) {
  CHECK_EQ(norm("/"), std::string("/"));
  CHECK_EQ(norm("//a///b/"), std::string("/a/b"));
  CHECK_EQ(norm("/a/./b/../c"), std::string("/a/c"));
  CHECK_EQ(norm("/../../x"), std::string("/x"));
  CHECK_EQ(norm("/a/.."), std::string("/"));
}

SCREW_TEST(normalizePath_rejectsInvalid) {
  CHECK(!normalizePath("").has_value());
  CHECK(!normalizePath("relative/path").has_value());
  CHECK(!normalizePath(std::string_view("/a\0b", 4)).has_value());
}

SCREW_TEST(joinPath_validatesName) {
  CHECK_EQ(join("/a", "b"), std::string("/a/b"));
  CHECK_EQ(join("/", "b"), std::string("/b"));
  CHECK(!joinPath("/a", "").has_value());
  CHECK(!joinPath("/a", ".").has_value());
  CHECK(!joinPath("/a", "..").has_value());
  CHECK(!joinPath("/a", "b/c").has_value());
}

SCREW_TEST(parentAndBaseName) {
  CHECK_EQ(parentPath("/a/b"), std::string("/a"));
  CHECK_EQ(parentPath("/a"), std::string("/"));
  CHECK_EQ(parentPath("/"), std::string("/"));
  CHECK_EQ(baseName("/a/b.txt"), std::string("b.txt"));
  CHECK_EQ(baseName("/"), std::string("/"));
}

SCREW_TEST(breadcrumbs_runFromRoot) {
  const auto crumbs = breadcrumbs("/usr/local/bin");
  CHECK_EQ(crumbs.size(), static_cast<std::size_t>(4));
  CHECK_EQ(crumbs[0].path, std::string("/"));
  CHECK_EQ(crumbs[1].label, std::string("usr"));
  CHECK_EQ(crumbs[3].path, std::string("/usr/local/bin"));
  CHECK(breadcrumbs("nope").empty());
}

SCREW_TEST(naturalCompare_ordersNumbersNumerically) {
  CHECK(naturalCompare("file2", "file10") < 0);
  CHECK(naturalCompare("file10", "file2") > 0);
  CHECK(naturalCompare("Apple", "banana") < 0);
  CHECK_EQ(naturalCompare("ABC", "abc"), 0);
  CHECK(naturalCompare("a", "a1") < 0);
  CHECK(naturalCompare("img99999999999999999999", "img100000000000000000000") < 0);
}

SCREW_TEST(navigationHistory_backForwardUp) {
  NavigationHistory nav("/home/u");
  CHECK(!nav.canGoBack());
  CHECK(nav.navigate("docs").isOk());
  CHECK_EQ(nav.current(), std::string("/home/u/docs"));
  CHECK(nav.navigate("/tmp").isOk());
  CHECK(nav.back());
  CHECK_EQ(nav.current(), std::string("/home/u/docs"));
  CHECK(nav.canGoForward());
  CHECK(nav.forward());
  CHECK_EQ(nav.current(), std::string("/tmp"));
  CHECK(nav.up());
  CHECK_EQ(nav.current(), std::string("/"));
  CHECK(!nav.up());
}

SCREW_TEST(navigationHistory_newNavigationDropsForward) {
  NavigationHistory nav("/a");
  CHECK(nav.navigate("/b").isOk());
  CHECK(nav.back());
  CHECK(nav.navigate("/c").isOk());
  CHECK(!nav.canGoForward());
}

SCREW_TEST(navigationHistory_sameLocationIsNoop_andBounded) {
  NavigationHistory nav("/a");
  CHECK(nav.navigate("/a").isOk());
  CHECK(!nav.canGoBack());
  for (int i = 0; i < 300; ++i) CHECK(nav.navigate("/d" + std::to_string(i)).isOk());
  int steps = 0;
  while (nav.back()) ++steps;
  CHECK_EQ(steps, static_cast<int>(NavigationHistory::kMaxEntries) - 1);
  NavigationHistory bad("not-absolute");
  CHECK_EQ(bad.current(), std::string("/"));
}
