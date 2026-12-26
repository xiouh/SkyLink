#include "bundle.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

namespace skylink::bundle {
namespace {

constexpr char kMagic[8] = {'S', 'K', 'Y', 'B', 'U', 'N', 'D', 'L'};
constexpr uint32_t kVersion = 1;
constexpr uint64_t kTrailer = 8 + 4 + 8 + 8 + 8;
constexpr size_t kChunk = 4u << 20;

void PutU16(std::vector<uint8_t>& out, uint16_t v) {
  for (int i = 0; i < 2; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
void PutU32(std::vector<uint8_t>& out, uint32_t v) {
  for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
void PutU64(std::vector<uint8_t>& out, uint64_t v) {
  for (int i = 0; i < 8; ++i) out.push_back(uint8_t(v >> (8 * i)));
}
uint16_t GetU16(const uint8_t* p) { return uint16_t(uint16_t(p[0]) | uint16_t(p[1]) << 8); }
uint32_t GetU32(const uint8_t* p) {
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i) v |= uint32_t(p[i]) << (8 * i);
  return v;
}
uint64_t GetU64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= uint64_t(p[i]) << (8 * i);
  return v;
}

std::string Utf8(const fs::path& p) {
  const auto s = p.u8string();
  return std::string(s.begin(), s.end());
}

struct Entry {
  std::string name;
  uint64_t size = 0, at = 0;
};

// The name as it goes in: '/' between the parts, nothing that could climb out again.
std::string NameOf(const fs::path& folder, const fs::path& file) {
  std::string name;
  for (const fs::path& part : file.lexically_relative(folder)) {
    const std::string text = Utf8(part);
    if (text.empty() || text == "." || text == "..") return {};
    if (!name.empty()) name += '/';
    name += text;
  }
  return name;
}

// ...and back. Empty for anything that would land outside `into`.
fs::path PathOf(const fs::path& into, const std::string& name) {
  if (name.empty() || name.find('\\') != std::string::npos || name.find(':') != std::string::npos) return {};
  fs::path out = into;
  for (size_t start = 0;;) {
    const size_t slash = name.find('/', start);
    const std::string part = name.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part.empty() || part == "." || part == "..") return {};
    out /= fs::path(std::u8string(part.begin(), part.end()));
    if (slash == std::string::npos) return out;
    start = slash + 1;
  }
}

uint64_t FileSize(const fs::path& file) {
  std::error_code error;
  const auto size = fs::file_size(file, error);
  return error ? 0 : uint64_t(size);
}

// The trailer and, with it, the index. An empty string, or why not.
std::string ReadIndex(const fs::path& archive, std::ifstream& in, std::vector<Entry>& entries, uint64_t& total) {
  const uint64_t file_size = FileSize(archive);
  in.open(archive, std::ios::binary);
  if (!in) return "Can't read " + Utf8(archive) + ".";
  if (file_size < kTrailer) return Utf8(archive.filename()) + " carries nothing.";

  std::array<uint8_t, size_t(kTrailer)> trailer{};
  in.seekg(std::streamoff(file_size - kTrailer));
  if (!in.read(reinterpret_cast<char*>(trailer.data()), std::streamsize(kTrailer))) return "Can't read the end of " + Utf8(archive.filename()) + ".";
  if (std::memcmp(trailer.data(), kMagic, sizeof(kMagic)) != 0) return Utf8(archive.filename()) + " carries nothing.";
  if (GetU32(trailer.data() + 8) != kVersion) return Utf8(archive.filename()) + " was made by another version of SkyLink.";

  const uint64_t files = GetU64(trailer.data() + 12), index_at = GetU64(trailer.data() + 20);
  total = GetU64(trailer.data() + 28);
  if (index_at > file_size - kTrailer) return Utf8(archive.filename()) + " is damaged (the index is past its end).";
  if (files > (1u << 24)) return Utf8(archive.filename()) + " is damaged (too many files).";

  std::vector<uint8_t> index(size_t(file_size - kTrailer - index_at));
  if (!index.empty()) {
    in.seekg(std::streamoff(index_at));
    if (!in.read(reinterpret_cast<char*>(index.data()), std::streamsize(index.size()))) return Utf8(archive.filename()) + " is damaged (the index is short).";
  }

  entries.clear();
  entries.reserve(size_t(files));
  size_t at = 0;
  for (uint64_t i = 0; i < files; ++i) {
    if (at + 2 > index.size()) return Utf8(archive.filename()) + " is damaged (the index is short).";
    const uint16_t length = GetU16(index.data() + at);
    at += 2;
    if (at + length + 16 > index.size()) return Utf8(archive.filename()) + " is damaged (the index is short).";
    Entry entry;
    entry.name.assign(reinterpret_cast<const char*>(index.data() + at), length);
    at += length;
    entry.size = GetU64(index.data() + at);
    entry.at = GetU64(index.data() + at + 8);
    at += 16;
    if (entry.at > index_at || entry.size > index_at - entry.at) return Utf8(archive.filename()) + " is damaged (" + entry.name + " is past the index).";
    entries.push_back(std::move(entry));
  }
  return {};
}

// `count` bytes from `in` to `out`, telling `progress` as it goes.
std::string Pour(std::ifstream& in, std::ofstream& out, uint64_t count, const Progress& progress, uint64_t& done, uint64_t total) {
  std::vector<char> buffer(kChunk);
  while (count) {
    const std::streamsize want = std::streamsize(std::min<uint64_t>(count, kChunk));
    if (!in.read(buffer.data(), want)) return "A file ended sooner than it said it would.";
    if (!out.write(buffer.data(), want)) return "The disk wouldn't take it: it may be full.";
    count -= uint64_t(want);
    done += uint64_t(want);
    if (progress && !progress(done, total)) return "Stopped.";
  }
  return {};
}

}  // namespace

uint64_t FolderSize(const fs::path& folder, uint64_t* files) {
  if (files) *files = 0;
  std::error_code error;
  uint64_t total = 0;
  for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (!it->is_regular_file(error)) continue;
    total += FileSize(it->path());
    if (files) ++*files;
  }
  return error ? 0 : total;
}

bool HasPayload(const fs::path& file) {
  uint64_t files = 0;
  PayloadSize(file, &files);
  return files > 0;
}

uint64_t PayloadSize(const fs::path& file, uint64_t* files) {
  if (files) *files = 0;
  std::ifstream in;
  std::vector<Entry> entries;
  uint64_t total = 0;
  if (!ReadIndex(file, in, entries, total).empty()) return 0;
  if (files) *files = entries.size();
  return total;
}

uint64_t Needed(const fs::path& archive, const fs::path& into) {
  std::ifstream in;
  std::vector<Entry> entries;
  uint64_t total = 0;
  if (!ReadIndex(archive, in, entries, total).empty()) return 0;
  uint64_t needed = 0;
  for (const Entry& entry : entries) {
    const fs::path file = PathOf(into, entry.name);
    if (file.empty() || FileSize(file) != entry.size) needed += entry.size;
  }
  return needed;
}

std::string Pack(const fs::path& folder, const fs::path& stub, const fs::path& out, const Progress& progress) {
  std::error_code error;
  if (!fs::is_directory(folder, error)) return Utf8(folder) + " isn't a folder.";
  if (!stub.empty() && !fs::exists(stub, error)) return Utf8(stub) + " isn't there.";
  if (!stub.empty() && HasPayload(stub)) return Utf8(stub.filename()) + " already carries a bundle. Pack with a freshly built one.";

  // Everything under the folder, in a settled order so the same stick makes the same bundle twice.
  std::vector<Entry> entries;
  uint64_t total = 0;
  for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (!it->is_regular_file(error)) continue;
    Entry entry;
    entry.name = NameOf(folder, it->path());
    if (entry.name.empty()) return "Can't put " + Utf8(it->path()) + " in a bundle.";
    if (entry.name.size() > 0xFFFF) return Utf8(it->path()) + " has too long a name.";
    entry.size = FileSize(it->path());
    total += entry.size;
    entries.push_back(std::move(entry));
  }
  if (error) return "Can't read " + Utf8(folder) + ": " + error.message();
  if (entries.empty()) return Utf8(folder) + " is empty.";
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });

  std::ofstream writing(out, std::ios::binary | std::ios::trunc);
  if (!writing) return "Can't write " + Utf8(out) + ".";

  // The stub first, where there is one, so the bundle is itself a program that runs.
  uint64_t done = 0;
  if (!stub.empty()) {
    std::ifstream in(stub, std::ios::binary);
    if (!in) return "Can't read " + Utf8(stub) + ".";
    const std::string why = Pour(in, writing, FileSize(stub), nullptr, done, total);
    if (!why.empty()) return why;
  }

  done = 0;
  for (Entry& entry : entries) {
    entry.at = uint64_t(std::streamoff(writing.tellp()));
    std::ifstream in(folder / PathOf({}, entry.name), std::ios::binary);
    if (!in) return "Can't read " + entry.name + " any more.";
    const std::string why = Pour(in, writing, entry.size, progress, done, total);
    if (!why.empty()) return why;
  }

  const uint64_t index_at = uint64_t(std::streamoff(writing.tellp()));
  std::vector<uint8_t> index;
  for (const Entry& entry : entries) {
    PutU16(index, uint16_t(entry.name.size()));
    index.insert(index.end(), entry.name.begin(), entry.name.end());
    PutU64(index, entry.size);
    PutU64(index, entry.at);
  }
  std::vector<uint8_t> trailer(kMagic, kMagic + sizeof(kMagic));
  PutU32(trailer, kVersion);
  PutU64(trailer, entries.size());
  PutU64(trailer, index_at);
  PutU64(trailer, total);
  if (!writing.write(reinterpret_cast<const char*>(index.data()), std::streamsize(index.size())) ||
      !writing.write(reinterpret_cast<const char*>(trailer.data()), std::streamsize(trailer.size()))) {
    return "The disk wouldn't take the index: it may be full.";
  }
  writing.close();
  return writing ? std::string() : "The bundle didn't finish writing: the disk may be full.";
}

std::string Unpack(const fs::path& archive, const fs::path& into, const Progress& progress, const fs::path& protect) {
  std::ifstream in;
  std::vector<Entry> entries;
  uint64_t total = 0;
  const std::string why = ReadIndex(archive, in, entries, total);
  if (!why.empty()) return why;

  std::error_code error;
  fs::create_directories(into, error);
  uint64_t done = 0;
  for (const Entry& entry : entries) {
    const fs::path file = PathOf(into, entry.name);
    if (file.empty()) return "A file in the bundle has a name that doesn't belong in a folder: " + entry.name;
    // A bundle, or the program reading it, named like one of the files it carries would be asked to write over itself.
    for (const fs::path& keep : {archive, protect}) {
      if (keep.empty()) continue;
      if (file.lexically_normal() == keep.lexically_normal() || (fs::exists(file, error) && fs::equivalent(file, keep, error))) {
        return "This bundle is named like a file it carries (" + entry.name + "). Give it another name and open it again.";
      }
    }
    // Already laid out: leave it, so opening the stick again is quick.
    if (FileSize(file) == entry.size && fs::exists(file, error)) {
      done += entry.size;
      if (progress && !progress(done, total)) return "Stopped.";
      continue;
    }
    fs::create_directories(file.parent_path(), error);
    fs::path part = file;
    part += ".part";
    {
      std::ofstream writing(part, std::ios::binary | std::ios::trunc);
      if (!writing) return "Can't write " + Utf8(file) + ".";
      in.seekg(std::streamoff(entry.at));
      const std::string trouble = Pour(in, writing, entry.size, progress, done, total);
      if (!trouble.empty()) {
        writing.close();
        fs::remove(part, error);
        return trouble;
      }
      writing.close();
      if (!writing) {
        fs::remove(part, error);
        return "Can't finish writing " + Utf8(file) + ": the disk may be full.";
      }
    }
    fs::rename(part, file, error);
    if (error) {
      fs::remove(part, error);
      return "Can't put " + Utf8(file) + " in place: " + error.message();
    }
  }
  return {};
}

}  // namespace skylink::bundle
