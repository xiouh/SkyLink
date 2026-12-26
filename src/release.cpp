#include "release.h"

#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <optional>
#include <sstream>
#include <vector>

#include "game.h"
#include "update.h"

namespace fs = std::filesystem;

namespace skylink {
namespace {

// Fixed when SkyLink is built, so that nothing on the player's PC can point it somewhere else.
#ifndef SKYLINK_RELEASES
#define SKYLINK_RELEASES "https://github.com/xiouh/SkyLink/releases/"
#endif
constexpr size_t kMost = 64u << 20;

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII only

// The whole answer, or nothing when it isn't a plain 200. WinHTTP checks the certificate and refuses to go from https to http.
std::optional<std::vector<uint8_t>> Get(const std::string& url, const std::atomic<bool>& stop) {
  const std::wstring wide = Wide(url);
  URL_COMPONENTS parts{};
  parts.dwStructSize = sizeof(parts);
  wchar_t host[256], path[2048];
  parts.lpszHostName = host;
  parts.dwHostNameLength = 256;
  parts.lpszUrlPath = path;
  parts.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) return std::nullopt;
  struct Handle {
    HINTERNET h = nullptr;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
  } session, connection, request;  // closed in the opposite order
  session.h = WinHttpOpen(L"SkyLink", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
  if (!session.h) return std::nullopt;
  WinHttpSetTimeouts(session.h, 8000, 8000, 15000, 15000);
  connection.h = WinHttpConnect(session.h, host, parts.nPort, 0);
  if (!connection.h) return std::nullopt;
  request.h = WinHttpOpenRequest(connection.h, L"GET", path, nullptr, nullptr, nullptr,
                                 parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (!request.h || !WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr))
    return std::nullopt;
  DWORD status = 0, size = sizeof(status);
  if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) || status != 200)
    return std::nullopt;
  std::vector<uint8_t> out;
  for (;;) {
    if (stop) return std::nullopt;
    uint8_t buffer[16384];
    DWORD got = 0;
    if (!WinHttpReadData(request.h, buffer, sizeof(buffer), &got)) return std::nullopt;
    if (!got) return out;
    out.insert(out.end(), buffer, buffer + got);
    if (out.size() > kMost) return std::nullopt;
  }
}

struct Release {
  std::string version;
  std::string sum_of(const std::string& file) const {
    std::istringstream in(rest);
    for (std::string sum, name; in >> sum >> name;) if (name == file) return sum;
    return {};
  }
  std::string rest;
};

// The newest release, or the one of that version.
std::optional<Release> Find(const std::string& version, const std::atomic<bool>& stop) {
  const auto data = Get(version.empty() ? std::string(SKYLINK_RELEASES "latest/download/version.txt")
                                        : SKYLINK_RELEASES "download/v" + version + "/version.txt", stop);
  if (!data || data->size() > 4096) return std::nullopt;
  std::istringstream in(std::string(data->begin(), data->end()));
  Release r;
  in >> r.version;
  if (!NewerVersion(r.version, "0.0.0") || (!version.empty() && r.version != version)) return std::nullopt;
  std::getline(in, r.rest, '\0');
  return r;
}

// One file of that release, only when its check sum is right.
std::optional<std::vector<uint8_t>> Fetch(const Release& r, const std::string& file, const std::atomic<bool>& stop) {
  const std::string sum = r.sum_of(file);
  if (sum.size() != 64) return std::nullopt;
  auto data = Get(SKYLINK_RELEASES "download/v" + r.version + "/" + file, stop);
  if (!data || Sha256(*data) != sum) return std::nullopt;
  return data;
}

bool Write(const fs::path& file, const std::vector<uint8_t>& data) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
  out.close();
  return bool(out);
}

}  // namespace

std::string Sha256(const std::vector<uint8_t>& data) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  std::array<uint8_t, 32> sum{};
  bool ok = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
            BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0 &&
            BCryptHashData(hash, const_cast<PUCHAR>(data.data()), ULONG(data.size()), 0) == 0 &&
            BCryptFinishHash(hash, sum.data(), ULONG(sum.size()), 0) == 0;
  if (hash) BCryptDestroyHash(hash);
  if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
  if (!ok) return {};
  std::string text;
  for (uint8_t b : sum) {
    char two[3];
    std::snprintf(two, sizeof(two), "%02x", b);
    text += two;
  }
  return text;
}

bool NewerVersion(const std::string& a, const std::string& b) {
  int x[3], y[3], end = 0;
  if (std::sscanf(a.c_str(), "%d.%d.%d%n", &x[0], &x[1], &x[2], &end) != 3 || size_t(end) != a.size()) return false;
  if (std::sscanf(b.c_str(), "%d.%d.%d%n", &y[0], &y[1], &y[2], &end) != 3 || size_t(end) != b.size()) return false;
  return std::lexicographical_compare(y, y + 3, x, x + 3);
}

fs::path Releases::ToolFile() {
  const fs::path root = PortableRoot();
  if (!root.empty()) return root / L"SkyTextures.exe";  // on the stick, beside SkyLink.exe
  PWSTR folder = nullptr;
  fs::path path;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder))) path = fs::path(folder) / L"SkyLink" / L"SkyTextures.exe";
  CoTaskMemFree(folder);
  return path;
}

void Releases::Start() {
  if (HasSource() || update_.joinable()) return;
  update_ = std::thread([this] { Work(); });
}

void Releases::Work() {
  const auto release = Find({}, stop_);
  if (!release) return;
  std::error_code error;
  // An older texture program is dropped with its version: the next click fetches the new one.
  if (fs::exists(ToolFile(), error)) {
    std::ifstream in(ToolFile(), std::ios::binary);
    const std::vector<uint8_t> have((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const std::string sum = release->sum_of("SkyTextures.exe");
    if (!sum.empty() && Sha256(have) != sum) fs::remove(ToolFile(), error);
  }
  if (NewerVersion(release->version, SKYLINK_VERSION)) Take(release->version);
}

bool Releases::Take(const std::string& version) {
  std::lock_guard one(taking_);
  const std::string have = ready();
  if (have == version || NewerVersion(have, version)) return true;
  const auto release = Find(version, stop_);
  const auto data = release ? Fetch(*release, "SkyLink.exe", stop_) : std::nullopt;
  if (!data) return false;
  const fs::path self = SelfPath(), incoming = self.wstring() + L".new";
  std::error_code error;
  if (!Write(incoming, *data)) { fs::remove(incoming, error); return false; }
  // The one waiting already isn't running, so it can simply go; the running one is under its old name then.
  if (!have.empty() ? !MoveFileExW(incoming.c_str(), self.c_str(), MOVEFILE_REPLACE_EXISTING) : !Replace(self, incoming)) return false;
  std::lock_guard lock(mutex_);
  ready_ = version;
  return true;
}

void Releases::Want(const std::string& version) {
  if (wanted_ == Wanted::kFetching || HasSource() || !NewerVersion(version, SKYLINK_VERSION)) return;
  if (want_.joinable()) want_.join();
  wanted_ = Wanted::kFetching;
  want_ = std::thread([this, version] { wanted_ = Take(version) ? Wanted::kReady : Wanted::kFailed; });
}

std::string Releases::ready() const {
  std::lock_guard lock(mutex_);
  return ready_;
}

bool Releases::Restart() {
  const fs::path self = SelfPath();
  std::wstring command = L"\"" + self.wstring() + L"\"";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &info)) return false;
  CloseHandle(info.hThread);
  CloseHandle(info.hProcess);
  return true;
}

void Releases::FetchTool() {
  if (tool_ == Tool::kFetching) return;
  if (fetch_.joinable()) fetch_.join();
  tool_ = Tool::kFetching;
  fetch_ = std::thread([this] {
    const auto release = Find({}, stop_);
    const auto data = release ? Fetch(*release, "SkyTextures.exe", stop_) : std::nullopt;
    const fs::path file = ToolFile(), part = file.wstring() + L".part";
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    const bool ok = data && Write(part, *data) && MoveFileExW(part.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (!ok) fs::remove(part, error);
    tool_ = ok ? Tool::kReady : Tool::kFailed;
  });
}

Releases::~Releases() {
  stop_ = true;
  if (update_.joinable()) update_.join();
  if (fetch_.joinable()) fetch_.join();
  if (want_.joinable()) want_.join();
}

}  // namespace skylink
