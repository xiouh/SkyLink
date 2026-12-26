// The one-file bundle: a stick goes in, the same stick comes out beside it, and a second opening wants nothing.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "bundle.h"

namespace fs = std::filesystem;
namespace bundle = skylink::bundle;

static int g_failed = 0;
#define CHECK(x) do { if (x) std::printf("  ok    %s\n", #x); else { ++g_failed; std::printf("  FAIL  %s\n", #x); } std::fflush(stdout); } while (0)

static void Write(const fs::path& file, const std::string& text) {
  std::error_code error;
  fs::create_directories(file.parent_path(), error);
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(text.data(), std::streamsize(text.size()));
}

static std::string Read(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

int main() {
  std::error_code error;
  const fs::path work = fs::temp_directory_path() / "skylink_bundle_test";
  fs::remove_all(work, error);
  const fs::path stick = work / "stick", one = work / "one.exe", laid = work / "laid", stub = work / "stub.bin";

  // A stick about the shape of a real one, with a file big enough to need more than one read.
  const std::string xex(3 * (4u << 20) + 7777, '\x7f');
  Write(stick / "SkyLink.exe", "stands in for the launcher");
  Write(stick / "skylink.ini", "game=Game\\ssarecompiled.exe\nwelcomed=1\n");
  Write(stick / "Game" / "ssarecompiled.exe", "stands in for the port");
  Write(stick / "Game" / "rom" / "default.xex", xex);
  Write(stick / "Game" / "rom" / "levels" / "a_level.lsa", "a level");
  Write(stick / "UserData" / "empty.txt", "");
  Write(stub, "MZ, near enough" + std::string(5000, 'S'));

  uint64_t expected = 0, expected_files = 0;
  for (fs::recursive_directory_iterator it(stick, error), end; it != end; it.increment(error)) {
    if (!it->is_regular_file(error)) continue;
    expected += uint64_t(it->file_size(error));
    ++expected_files;
  }

  // A copy of the stub on its own carries nothing, and there is nothing to lay out.
  CHECK(!bundle::HasPayload(stub));
  CHECK(bundle::PayloadSize(stub) == 0);
  CHECK(!bundle::Unpack(stub, laid, nullptr).empty());

  // Packing.
  uint64_t seen = 0;
  bool ordered = true;
  const bundle::Progress watch = [&](uint64_t done, uint64_t total) {
    ordered = ordered && done >= seen && done <= total;
    seen = done;
    return true;
  };
  CHECK(bundle::Pack(stick, stub, one, watch).empty());
  uint64_t files = 0;
  const uint64_t total = bundle::PayloadSize(one, &files);
  CHECK(bundle::HasPayload(one));
  CHECK(files == expected_files && total == expected);
  CHECK(ordered && seen == total);
  CHECK(uint64_t(fs::file_size(one, error)) > uint64_t(fs::file_size(stub, error)) + total);

  // Laying it out.
  CHECK(bundle::Needed(one, laid) == total);
  CHECK(bundle::Unpack(one, laid, nullptr).empty());
  CHECK(Read(laid / "SkyLink.exe") == "stands in for the launcher");
  CHECK(Read(laid / "Game" / "ssarecompiled.exe") == "stands in for the port");
  CHECK(Read(laid / "Game" / "rom" / "default.xex") == xex);
  CHECK(Read(laid / "Game" / "rom" / "levels" / "a_level.lsa") == "a level");
  CHECK(fs::exists(laid / "UserData" / "empty.txt", error) && fs::file_size(laid / "UserData" / "empty.txt", error) == 0);
  CHECK(!fs::exists(laid / "Game" / "rom" / "default.xex.part", error));  // nothing half-written left behind

  // A second opening wants nothing and changes nothing.
  CHECK(bundle::Needed(one, laid) == 0);
  CHECK(bundle::Unpack(one, laid, nullptr).empty());
  CHECK(Read(laid / "Game" / "rom" / "default.xex") == xex);

  // A file that went missing or came out the wrong length is fetched again.
  Write(laid / "Game" / "rom" / "levels" / "a_level.lsa", "truncated");
  fs::remove(laid / "SkyLink.exe", error);
  CHECK(bundle::Needed(one, laid) == std::string("a level").size() + std::string("stands in for the launcher").size());
  CHECK(bundle::Unpack(one, laid, nullptr).empty());
  CHECK(Read(laid / "Game" / "rom" / "levels" / "a_level.lsa") == "a level");
  CHECK(Read(laid / "SkyLink.exe") == "stands in for the launcher");

  // Size is the whole check: same length, left alone. Deliberate - hashing 7.5 GB at every start would cost minutes.
  Write(laid / "Game" / "ssarecompiled.exe", "STANDS IN FOR THE PORT");
  CHECK(bundle::Needed(one, laid) == 0);

  // Measuring a folder, which is how the packer chooses between one file and two.
  CHECK(bundle::FolderSize(stick) == expected);
  uint64_t counted = 0;
  CHECK(bundle::FolderSize(stick, &counted) == expected && counted == expected_files);
  CHECK(bundle::FolderSize(work / "no_such", &counted) == 0 && counted == 0);

  // The other shape: no stub, so the payload is a file of its own, for a game too big to live inside a program.
  const fs::path data = work / "two.dat", beside = work / "beside";
  CHECK(bundle::Pack(stick, {}, data, nullptr).empty());
  CHECK(bundle::HasPayload(data));
  CHECK(uint64_t(fs::file_size(data, error)) < uint64_t(fs::file_size(one, error)));  // no program in front of it
  CHECK(bundle::PayloadSize(data) == total);
  CHECK(bundle::Unpack(data, beside, nullptr).empty());
  CHECK(Read(beside / "Game" / "rom" / "default.xex") == xex);
  CHECK(Read(beside / "SkyLink.exe") == "stands in for the launcher");

  // A payload must not be allowed to write over the program reading it, or over itself.
  fs::remove(beside / "SkyLink.exe", error);
  CHECK(!bundle::Unpack(data, beside, nullptr, beside / "SkyLink.exe").empty());
  CHECK(!fs::exists(beside / "SkyLink.exe", error));  // it stopped instead of overwriting
  CHECK(bundle::Unpack(data, beside, nullptr, beside / "something else.exe").empty());

  // What packing won't do.
  CHECK(!bundle::Pack(stick, one, work / "twice.exe", nullptr).empty());   // the stub already carries a bundle
  CHECK(!bundle::Pack(work / "no_such", stub, work / "x.exe", nullptr).empty());
  fs::create_directories(work / "empty_folder", error);
  CHECK(!bundle::Pack(work / "empty_folder", stub, work / "y.exe", nullptr).empty());

  fs::remove_all(work, error);
  std::printf(g_failed ? "%d FAILED\n" : "all passed\n", g_failed);
  return g_failed ? 1 : 0;
}
