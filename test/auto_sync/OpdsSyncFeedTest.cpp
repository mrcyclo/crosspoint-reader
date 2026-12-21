#include <gtest/gtest.h>

#include <string>

#include "OpdsSyncFeed.h"

using namespace autosync;

namespace {

const std::string SAMPLE_FEED = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:dc="http://purl.org/dc/terms/" xmlns:opds="http://opds-spec.org/2010/catalog">
    <id>urn:example:opds:books</id>
    <title>My Books</title>
    <updated>2026-11-19T20:07:19+07:00</updated>
    <author><name>example.com</name></author>
    <link rel="self" href="http://library.example.com/api/opds" type="application/atom+xml;profile=opds-catalog;kind=acquisition"/>
    <link rel="start" href="http://library.example.com/api/opds" type="application/atom+xml;profile=opds-catalog;kind=acquisition"/>
    <link rel="search" href="http://library.example.com/api/opds/search.xml" type="application/opensearchdescription+xml"/>
    <entry>
        <id>urn:example:book:1</id>
        <title>Sample Book</title>
        <author><name>Sample Author</name></author>
        <updated>2026-11-19T20:07:19+07:00</updated>
        <link rel="http://opds-spec.org/acquisition" href="http://library.example.com/api/opds/books/1/file" type="application/epub+zip" length="428448"/>
    </entry>
</feed>
)";

void expectSampleEntry(const OpdsSyncFeedParser& p) {
  ASSERT_EQ(p.entries().size(), 1u);
  const FeedEntry& e = p.entries()[0];
  EXPECT_EQ(e.id, "urn:example:book:1");
  EXPECT_EQ(e.title, "Sample Book");
  EXPECT_EQ(e.author, "Sample Author");
  EXPECT_EQ(e.updated, "2026-11-19T20:07:19+07:00");
  EXPECT_EQ(e.href, "http://library.example.com/api/opds/books/1/file");
  EXPECT_EQ(e.length, 428448u);
}

FeedEntry entryWith(const char* updated, const size_t length = 0) {
  FeedEntry e;
  e.updated = updated;
  e.length = length;
  return e;
}

}  // namespace

TEST(OpdsSyncFeedTest, ParsesSampleFeed) {
  OpdsSyncFeedParser p;
  ASSERT_TRUE(p.feed(SAMPLE_FEED.data(), SAMPLE_FEED.size()));
  ASSERT_TRUE(p.finish());
  expectSampleEntry(p);
  EXPECT_TRUE(p.nextHref().empty());
}

TEST(OpdsSyncFeedTest, ChunkBoundaryIndependent) {
  OpdsSyncFeedParser p;
  for (char c : SAMPLE_FEED) {
    ASSERT_TRUE(p.feed(&c, 1));
  }
  ASSERT_TRUE(p.finish());
  expectSampleEntry(p);
}

TEST(OpdsSyncFeedTest, ReadsNextLink) {
  const std::string xml =
      R"(<feed xmlns="http://www.w3.org/2005/Atom"><link rel="next" href="/api/opds?page=2"/></feed>)";
  OpdsSyncFeedParser p;
  ASSERT_TRUE(p.feed(xml.data(), xml.size()));
  ASSERT_TRUE(p.finish());
  EXPECT_EQ(p.nextHref(), "/api/opds?page=2");
}

TEST(OpdsSyncFeedTest, SkipsIncompleteEntries) {
  const std::string xml = R"(<feed xmlns="http://www.w3.org/2005/Atom">
<entry><title>a</title><updated>u</updated>
 <link rel="http://opds-spec.org/acquisition" href="/a" type="application/epub+zip"/></entry>
<entry><id>b</id><title>b</title>
 <link rel="http://opds-spec.org/acquisition" href="/b" type="application/epub+zip"/></entry>
<entry><id>c</id><title>c</title><updated>u</updated>
 <link rel="http://opds-spec.org/acquisition" href="/c" type="application/pdf"/></entry>
</feed>)";
  OpdsSyncFeedParser p;
  ASSERT_TRUE(p.feed(xml.data(), xml.size()));
  ASSERT_TRUE(p.finish());
  EXPECT_TRUE(p.entries().empty());
}

TEST(OpdsSyncFeedTest, MalformedXmlFails) {
  const std::string xml = "<feed><entry></feed>";
  OpdsSyncFeedParser p;
  EXPECT_FALSE(p.feed(xml.data(), xml.size()) && p.finish());
}

TEST(ResolveHrefTest, Variants) {
  const std::string base = "http://h/api/opds";
  EXPECT_EQ(resolveHref(base, "/api/opds?page=2"), "http://h/api/opds?page=2");
  EXPECT_EQ(resolveHref(base, "http://x/y"), "http://x/y");
  EXPECT_EQ(resolveHref(base, "books/1/file"), "http://h/api/books/1/file");
  EXPECT_EQ(resolveHref("http://h/api/opds?page=2", "books/1"), "http://h/api/books/1");
  EXPECT_EQ(resolveHref("http://h", "x"), "http://h/x");
  EXPECT_EQ(resolveHref("h/api/opds", "x"), "x");
}

TEST(SyncStateTest, RoundTrip) {
  const std::vector<SyncedBook> books = {
      {"urn:b:1", "2026-11-19T20:07:19+07:00", "/Books/Sách mẫu - Tác giả mẫu.epub"},
      {"urn:b:2", "2026-11-20T01:00:00+07:00", "/Books/b.epub"},
  };
  const auto parsed = parseSyncState(serializeSyncState(books));
  ASSERT_EQ(parsed.size(), 2u);
  for (size_t i = 0; i < books.size(); i++) {
    EXPECT_EQ(parsed[i].id, books[i].id);
    EXPECT_EQ(parsed[i].updated, books[i].updated);
    EXPECT_EQ(parsed[i].path, books[i].path);
  }
}

TEST(PlanBookTest, NoPreviousAndMissingSkips) {
  const FeedEntry e = entryWith("u1", 100);
  EXPECT_EQ(planBook(e, nullptr, std::nullopt, false, false), BookAction::Skip);
}

TEST(PlanBookTest, NoPreviousAndSameSizeAdopts) {
  const FeedEntry e = entryWith("u1", 100);
  EXPECT_EQ(planBook(e, nullptr, 100, false, false), BookAction::Adopt);
}

TEST(PlanBookTest, NoPreviousAndDifferentSizeRedownloads) {
  const FeedEntry e = entryWith("u1", 100);
  EXPECT_EQ(planBook(e, nullptr, 99, false, false), BookAction::Redownload);
}

TEST(PlanBookTest, NoPreviousAndUnknownLengthAdopts) {
  const FeedEntry e = entryWith("u1");
  EXPECT_EQ(planBook(e, nullptr, 100, false, false), BookAction::Adopt);
}

TEST(PlanBookTest, PreviousFileDeletedForgets) {
  const FeedEntry e = entryWith("u2");
  const SyncedBook prev{"id", "u1", "/a.epub"};
  EXPECT_EQ(planBook(e, &prev, std::nullopt, false, false), BookAction::Forget);
}

TEST(PlanBookTest, UpdatedChangedRedownloads) {
  const FeedEntry e = entryWith("u2");
  const SyncedBook prev{"id", "u1", "/a.epub"};
  EXPECT_EQ(planBook(e, &prev, 100, true, false), BookAction::Redownload);
}

TEST(PlanBookTest, UnchangedSkips) {
  const FeedEntry e = entryWith("u1");
  const SyncedBook prev{"id", "u1", "/a.epub"};
  EXPECT_EQ(planBook(e, &prev, 100, true, false), BookAction::Skip);
}

TEST(PlanBookTest, BrowserRecordedSameSizeAdopts) {
  const FeedEntry e = entryWith("u1", 100);
  const SyncedBook prev{"id", "", "/server-name.epub"};
  EXPECT_EQ(planBook(e, &prev, 100, true, false), BookAction::Adopt);
}

TEST(PlanBookTest, BrowserRecordedUnknownLengthAdopts) {
  const FeedEntry e = entryWith("u1");
  const SyncedBook prev{"id", "", "/server-name.epub"};
  EXPECT_EQ(planBook(e, &prev, 100, true, false), BookAction::Adopt);
}

TEST(PlanBookTest, BrowserRecordedDifferentSizeRedownloads) {
  const FeedEntry e = entryWith("u1", 120);
  const SyncedBook prev{"id", "", "/server-name.epub"};
  EXPECT_EQ(planBook(e, &prev, 100, true, false), BookAction::Redownload);
}

TEST(TsvSafeTest, RejectsSeparators) {
  EXPECT_TRUE(tsvSafe("/Books/a b.epub"));
  EXPECT_FALSE(tsvSafe("a\tb"));
  EXPECT_FALSE(tsvSafe("a\nb"));
  EXPECT_FALSE(tsvSafe("a\rb"));
}

TEST(DropUnlistedUndatedTest, DropsOnlyUndatedRowsTheFeedDoesNotList) {
  std::vector<SyncedBook> books{
      {"listed", "", "/a.epub"},
      {"unlisted", "", "/b.epub"},
      {"dated", "u1", "/c.epub"},
  };
  const std::vector<std::string> listed{"listed"};
  EXPECT_TRUE(dropUnlistedUndated(books, listed));
  ASSERT_EQ(books.size(), 2u);
  EXPECT_EQ(books[0].id, "listed");
  EXPECT_EQ(books[1].id, "dated");
  EXPECT_FALSE(dropUnlistedUndated(books, listed));
}

TEST(SyncedBookTest, UpsertAddsThenReplaces) {
  std::vector<SyncedBook> books;
  upsertSyncedBook(books, "id", "", "/a.epub");
  upsertSyncedBook(books, "id", "u1", "/b.epub");
  ASSERT_EQ(books.size(), 1u);
  EXPECT_EQ(books[0].updated, "u1");
  EXPECT_EQ(books[0].path, "/b.epub");
  EXPECT_EQ(findSyncedBook(books, "id"), &books[0]);
  EXPECT_EQ(findSyncedBook(books, "other"), nullptr);
}

TEST(SyncedBookTest, ForgetRemovesOnlyThatBook) {
  std::vector<SyncedBook> books{{"a", "u", "/a.epub"}, {"b", "u", "/b.epub"}};
  forgetSyncedBook(books, "a");
  forgetSyncedBook(books, "missing");
  ASSERT_EQ(books.size(), 1u);
  EXPECT_EQ(books[0].id, "b");
}

TEST(SyncStateTest, SkipsMalformedRows) {
  const auto books =
      parseSyncState("no-tabs\nid\tonly-one\n\tu\t/p.epub\nid\tu\t\nok\tu\t/ok.epub\r\nlast\tu\t/last.epub");
  ASSERT_EQ(books.size(), 2u);
  EXPECT_EQ(books[0].id, "ok");
  EXPECT_EQ(books[0].path, "/ok.epub");
  EXPECT_EQ(books[1].id, "last");
}

TEST(OpdsSyncFeedTest, TrimsEntryText) {
  const std::string xml = R"(<feed xmlns="http://www.w3.org/2005/Atom"><entry>
    <id>
      urn:x:1
    </id>
    <title> Padded </title>
    <updated> u1 </updated>
    <link rel="http://opds-spec.org/acquisition" href="/b.epub" type="application/epub+zip"/>
  </entry></feed>)";
  OpdsSyncFeedParser p;
  ASSERT_TRUE(p.feed(xml.data(), xml.size()) && p.finish());
  ASSERT_EQ(p.entries().size(), 1u);
  EXPECT_EQ(p.entries()[0].id, "urn:x:1");
  EXPECT_EQ(p.entries()[0].title, "Padded");
  EXPECT_EQ(p.entries()[0].updated, "u1");
}

TEST(OpdsSyncFeedTest, LongTextKeepsLaterFields) {
  const std::string longTitle(3000, 't');
  const std::string longSummary(5000, 's');
  const std::string xml = "<feed xmlns=\"http://www.w3.org/2005/Atom\"><entry><id>urn:x:1</id><title>" + longTitle +
                          "</title><summary>" + longSummary +
                          "</summary><author><name>A</name></author><updated>u1</updated>"
                          "<link rel=\"http://opds-spec.org/acquisition\" href=\"/a.epub\" "
                          "type=\"application/epub+zip\"/></entry></feed>";
  OpdsSyncFeedParser p;
  ASSERT_TRUE(p.feed(xml.data(), xml.size()) && p.finish());
  ASSERT_EQ(p.entries().size(), 1u);
  EXPECT_EQ(p.entries()[0].title.size(), 1024u);
  EXPECT_EQ(p.entries()[0].author, "A");
  EXPECT_EQ(p.entries()[0].updated, "u1");
}

TEST(PlanBookTest, NoPreviousAndUnknownLengthEmptyCopyRedownloads) {
  const FeedEntry e = entryWith("u1");
  EXPECT_EQ(planBook(e, nullptr, 0, false, false), BookAction::Redownload);
}

TEST(PlanBookTest, NoPreviousAndFileOfAnotherBookSkips) {
  EXPECT_EQ(planBook(entryWith("u1", 120), nullptr, 100, false, true), BookAction::Skip);
  EXPECT_EQ(planBook(entryWith("u1"), nullptr, 100, false, true), BookAction::Skip);
}

TEST(PlanBookTest, NoPreviousAndSameBookUnderNewIdAdopts) {
  EXPECT_EQ(planBook(entryWith("u1", 100), nullptr, 100, false, true), BookAction::Adopt);
}
