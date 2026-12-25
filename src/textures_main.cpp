// SkyTextures: makes an HD texture pack for Spyro's Adventure from the player's own disc, on their own graphics card.
//   SkyTextures <rom folder> [<pack folder>] [--test | --all] [--upscaler=<folder>]
// Can be stopped at any time: finished textures stay, and the next run goes on from there.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#endif

#include "stb_image.h"
#include "stb_image_write.h"
#include "texture_work.h"

namespace fs = std::filesystem;
using namespace skylink::tex;
using Clock = std::chrono::steady_clock;

namespace {

constexpr char kUrl[] = "https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip";
constexpr char kSha256[] = "abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d";
constexpr size_t kBatch = 48;
#ifdef _WIN32
constexpr char kExe[] = "realesrgan-ncnn-vulkan.exe";
#else
constexpr char kExe[] = "realesrgan-ncnn-vulkan";
#endif

struct Job {
  Texture texture;
  Image image;
  bool alpha = false;
  fs::path name;  // the hash, 16 digits
};

std::string Utf8(const fs::path& p) { const auto s = p.u8string(); return std::string(s.begin(), s.end()); }

// Runs a program without a window of its own; `poll` is called while it runs. Its exit code, or -1.
int Run(const std::vector<fs::path>& words, bool quiet, const std::function<void()>& poll = {}) {
#ifdef _WIN32
  std::wstring line;
  for (const fs::path& w : words) line += (line.empty() ? L"\"" : L" \"") + w.wstring() + L"\"";
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE nothing = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  if (quiet) {
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = start.hStdError = nothing;
  }
  PROCESS_INFORMATION info{};
  const BOOL ok = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &start, &info);
  CloseHandle(nothing);
  if (!ok) return -1;
  while (WaitForSingleObject(info.hProcess, 500) == WAIT_TIMEOUT) if (poll) poll();
  DWORD code = 1;
  GetExitCodeProcess(info.hProcess, &code);
  CloseHandle(info.hThread);
  CloseHandle(info.hProcess);
  return int(code);
#else
  std::string line;
  for (const fs::path& w : words) line += "'" + w.string() + "' ";
  if (quiet) line += ">/dev/null 2>&1";
  const int code = std::system(line.c_str());
  if (poll) poll();
  return code;
#endif
}

#ifdef _WIN32
fs::path Known(REFKNOWNFOLDERID id) {
  PWSTR path = nullptr;
  fs::path out;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) out = path;
  CoTaskMemFree(path);
  return out;
}

bool Ask(const char* question) {
  std::printf("%s [Y/N] ", question);
  std::string answer;
  std::getline(std::cin, answer);
  return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

// The upscaler, fetched from its makers' own release after asking, and used only when it is exactly the file I checked.
bool GetUpscaler(const fs::path& folder) {
  std::printf("The upscaler Real-ESRGAN isn't here yet. It is a free program (BSD licence) that runs on your graphics card.\n"
              "It comes from its makers' page:\n  %s\n  45 MB, into %s\n\n", kUrl, Utf8(folder).c_str());
  if (!Ask("Download it now?")) return false;
  std::error_code error;
  fs::create_directories(folder, error);
  const fs::path system = Known(FOLDERID_System), zip = folder / L"download.zip", sum = folder / L"sum.txt";
  if (Run({system / L"curl.exe", L"-L", L"--fail", L"--progress-bar", L"-o", zip, kUrl}, false) != 0) {
    std::printf("The download didn't work. Check the internet connection and try again.\n");
    return false;
  }
  // certutil prints the sum on its second line.
  const std::wstring hash = L"cmd.exe /c \"\"" + (system / L"certutil.exe").wstring() + L"\" -hashfile \"" + zip.wstring() + L"\" SHA256 > \"" + sum.wstring() + L"\"\"";
  STARTUPINFOW start{};
  start.cb = sizeof(start);
  PROCESS_INFORMATION info{};
  std::wstring line = hash;
  if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &info)) {
    WaitForSingleObject(info.hProcess, INFINITE);
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
  }
  std::string text, part;
  { std::ifstream in(sum); while (std::getline(in, part)) text += part + "\n"; }
  text.erase(std::remove(text.begin(), text.end(), ' '), text.end());
  fs::remove(sum, error);
  if (text.find(kSha256) == std::string::npos) {
    fs::remove(zip, error);
    std::printf("The downloaded file isn't the expected one, so it was deleted.\n");
    return false;
  }
  const int code = Run({system / L"tar.exe", L"-xf", zip, L"-C", folder}, false);
  fs::remove(zip, error);
  return code == 0 && fs::exists(folder / kExe, error);
}
#endif

bool SavePng(const fs::path& file, const Image& image) {  // the colours only
  std::vector<uint8_t> rgb(image.px.size() / 4 * 3);
  for (size_t i = 0; i < image.px.size() / 4; ++i) std::memcpy(&rgb[i * 3], &image.px[i * 4], 3);
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  const auto write = [](void* to, void* data, int size) { static_cast<std::ofstream*>(to)->write(static_cast<char*>(data), size); };
  return stbi_write_png_to_func(write, &out, image.width, image.height, 3, rgb.data(), image.width * 3) != 0 && out.good();
}

Image LoadPng(const fs::path& file) {
  std::ifstream in(file, std::ios::binary | std::ios::ate);
  if (!in) return {};
  std::vector<uint8_t> data(size_t(std::max<std::streamoff>(0, in.tellg())));
  in.seekg(0);
  in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size()));
  Image image;
  int channels = 0;
  stbi_uc* px = stbi_load_from_memory(data.data(), int(data.size()), &image.width, &image.height, &channels, 4);
  if (!px) return {};
  image.px.assign(px, px + size_t(image.width) * size_t(image.height) * 4);
  stbi_image_free(px);
  return image;
}

// Some graphics drivers make the upscaler give black or garbled pictures: far from the input on average.
bool Plausible(const Image& in, const Image& out) {
  if (out.width != in.width * 4 || out.height != in.height * 4) return false;
  double sum = 0;
  long count = 0;
  for (int y = 0; y < in.height; y += 2) for (int x = 0; x < in.width; x += 2) {
    for (int k = 0; k < 3; ++k) {
      int average = 0;
      for (int v = 0; v < 4; ++v) for (int u = 0; u < 4; ++u) average += out.at(x * 4 + u, y * 4 + v)[k];
      sum += std::abs(average / 16 - int(in.at(x, y)[k]));
    }
    count += 3;
  }
  return sum / double(count) < 30;
}

template <class F> void Parallel(size_t n, F f) {
  std::atomic<size_t> next{0};
  std::vector<std::thread> threads;
  const size_t workers = std::min<size_t>(n, std::max(1u, std::thread::hardware_concurrency() / 2));
  for (size_t w = 0; w < workers; ++w) threads.emplace_back([&] { for (size_t i; (i = next++) < n;) f(i); });
  for (std::thread& t : threads) t.join();
}

std::string Time(double seconds) {
  const int minutes = int(seconds / 60 + 0.5);
  if (minutes < 1) return "less than a minute";
  if (minutes < 60) return std::to_string(minutes) + " min";
  return std::to_string(minutes / 60) + " h " + std::to_string(minutes % 60) + " min";
}

class Maker {
 public:
  Maker(fs::path pack, fs::path upscaler, fs::path work) : pack_(std::move(pack)), upscaler_(std::move(upscaler)), work_(std::move(work)) {}

  bool Archives(const std::vector<fs::path>& files) {
    double total = 0, done = 0;
    std::error_code error;
    for (const fs::path& f : files) total += double(fs::file_size(f, error));
    start_ = Clock::now();
    for (size_t i = 0; i < files.size(); ++i) {
      where_ = std::to_string(i + 1) + " of " + std::to_string(files.size()) + ": " + Utf8(files[i].parent_path().filename() / files[i].filename());
      share_ = total > 0 ? done / total : 0;
      Line();
      if (!ReadArchive(files[i], [&](Texture&& t) { Add(std::move(t)); })) std::printf("\nSkipped, can't be read: %s\n", Utf8(files[i]).c_str());
      if (!Flush(false)) return false;
      done += double(fs::file_size(files[i], error));
    }
    where_ = "the last ones";
    share_ = 1;
    return Flush(true);
  }
  size_t made() const { return made_; }
  size_t had() const { return had_; }
  size_t failed() const { return failed_; }

 private:
  void Add(Texture&& t) {
    if (stopped_ || !seen_.insert(t.hash).second) return;
    char name[17];
    std::snprintf(name, sizeof(name), "%016llX", static_cast<unsigned long long>(t.hash));
    std::error_code error;
    if (fs::exists(pack_ / (std::string(name) + ".dds"), error)) { ++had_; return; }
    Job job;
    job.image = Decode(t);
    if (!Worth(t, job.image)) return;
    job.texture = std::move(t);
    job.name = name;
    jobs_.push_back(std::move(job));
    if (jobs_.size() >= kBatch && !Batch()) stopped_ = true;
  }

  bool Flush(bool rest) {
    if (rest && !stopped_ && !jobs_.empty() && !Batch()) stopped_ = true;
    return !stopped_;
  }

  void Line() {
    const double seconds = std::chrono::duration<double>(Clock::now() - start_).count();
    std::string left = share_ > 0.02 && share_ < 1 && made_ ? ", about " + Time(seconds / share_ * (1 - share_)) + " left" : "";
    std::string text = std::to_string(int(share_ * 100)) + " %, " + std::to_string(made_ + now_) + " textures made" + left + "  (" + where_ + ")";
    text.resize(std::max<size_t>(text.size(), 110), ' ');
    std::printf("\r%.118s", text.c_str());
    std::fflush(stdout);
  }

  bool Batch() {
    std::vector<Job> jobs;
    jobs.swap(jobs_);
    const fs::path in = work_ / "in", out = work_ / "out";
    std::error_code error;
    for (const fs::path& f : {in, out}) { fs::remove_all(f, error); fs::create_directories(f, error); }
    std::vector<Prepared> prepared(jobs.size());
    std::atomic<bool> saved{true};
    Parallel(jobs.size(), [&](size_t i) {
      prepared[i] = Prepare(jobs[i].texture, jobs[i].image);
      jobs[i].alpha = !prepared[i].alpha.px.empty();
      if (!SavePng(in / (jobs[i].name.string() + ".png"), prepared[i].color)) saved = false;
      if (jobs[i].alpha && !SavePng(in / (jobs[i].name.string() + "_a.png"), prepared[i].alpha)) saved = false;
    });
    if (!saved) { std::printf("\nThe working files couldn't be written. Is the disk full?\n"); return false; }
    size_t pictures = 0;
    for (const Job& j : jobs) pictures += j.alpha ? 2 : 1;
    const int code = Run({upscaler_ / kExe, "-i", in, "-o", out, "-n", "realesrgan-x4plus", "-m", upscaler_ / "models", "-s", "4", "-f", "png"}, true, [&] {
      size_t there = 0;
      std::error_code e;
      for (fs::directory_iterator it(out, e), end; !e && it != end; it.increment(e)) ++there;
      now_ = pictures ? there * jobs.size() / pictures : 0;
      Line();
    });
    now_ = 0;
    std::atomic<size_t> good{0};
    std::atomic<bool> written{true};
    Parallel(jobs.size(), [&](size_t i) {
      const Image color = LoadPng(out / (jobs[i].name.string() + ".png"));
      const Image alpha = jobs[i].alpha ? LoadPng(out / (jobs[i].name.string() + "_a.png")) : Image{};
      if (!Plausible(prepared[i].color, color) || (jobs[i].alpha && !Plausible(prepared[i].alpha, alpha))) return;
      const std::vector<uint8_t> dds = Finish(jobs[i].texture, jobs[i].image, color, alpha);
      if (dds.empty()) return;
      // Under another name first: a stop in the middle leaves no half texture behind.
      const fs::path file = pack_ / (jobs[i].name.string() + ".dds"), part = pack_ / (jobs[i].name.string() + ".part");
      {
        std::ofstream f(part, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(dds.data()), std::streamsize(dds.size()));
        f.close();
        if (!f) { written = false; return; }
      }
      std::error_code e;
      fs::rename(part, file, e);
      if (e) written = false; else ++good;
    });
    made_ += good;
    failed_ += jobs.size() - good;
    Line();
    if (!written) { std::printf("\nThe pack couldn't be written. Is the disk full?\n"); return false; }
    if (good * 2 < jobs.size()) {
      std::printf("\nThe upscaler gave no usable pictures (code %d). Update the graphics driver and try again.\n", code);
      return false;
    }
    return true;
  }

  fs::path pack_, upscaler_, work_;
  std::vector<Job> jobs_;
  std::unordered_set<uint64_t> seen_;
  std::string where_;
  Clock::time_point start_;
  double share_ = 0;
  size_t made_ = 0, had_ = 0, failed_ = 0, now_ = 0;
  bool stopped_ = false;
};

std::vector<fs::path> Archives(const fs::path& rom, bool all) {
  std::vector<fs::path> files;
  std::error_code error;
  const auto add = [&](const fs::path& f) { if (fs::exists(f, error)) files.push_back(f); };
  add(rom / "global.str");
  if (!all) { add(rom / "levels" / "level_027" / "mission.str"); return files; }
  // The menus' pictures are left out: the port sharpens those itself.
  std::vector<fs::path> rest;
  for (const char* part : {"levels", "models"})
    for (fs::recursive_directory_iterator it(rom / part, error), end; !error && it != end; it.increment(error))
      if (it->path().extension() == ".str") rest.push_back(it->path());
  std::sort(rest.begin(), rest.end());
  files.insert(files.end(), rest.begin(), rest.end());
  return files;
}

int Work(fs::path rom, fs::path pack, fs::path upscaler, char mode) {
  std::error_code error;
  std::printf("SkyTextures: sharper textures for Spyro's Adventure, made from your own disc.\n\n");
  if (rom.empty() || !fs::exists(rom / "global.str", error)) {
    std::printf("The game's files weren't found in %s.\n", Utf8(rom).c_str());
    return 1;
  }
  if (!fs::exists(upscaler / kExe, error)) {
#ifdef _WIN32
    if (!GetUpscaler(upscaler)) return 1;
    std::printf("\n");
#else
    return 1;
#endif
  }
  if (!mode) {
    std::printf("What shall be made?\n  1  A test: the first level, Shattered Island\n  2  The whole game. This can take hours and many GB.\n\nType 1 or 2: ");
    std::string answer;
    std::getline(std::cin, answer);
    if (answer != "1" && answer != "2") return 1;
    mode = answer[0];
  }
  fs::create_directories(pack, error);
  const auto space = fs::space(pack, error);
  const uint64_t need = (mode == '2' ? 20ull : 3ull) << 30;
  if (!error && space.available < need) {
    std::printf("Not enough free space: about %d GB are needed on that drive.\n", int(need >> 30));
    return 1;
  }
  std::printf("\nInto %s\nThe graphics card is busy now, so don't play meanwhile. You can close this window at any time;\nthe next run goes on from there.\n\n",
              Utf8(pack).c_str());
  const fs::path work = pack / "working";
  Maker maker(pack, upscaler, work);
  const bool ok = maker.Archives(Archives(rom, mode == '2'));
  fs::remove_all(work, error);
  std::printf("\n\n%s %zu new textures", ok ? "Done:" : "Stopped after", maker.made());
  if (maker.had()) std::printf(", %zu were there already", maker.had());
  if (maker.failed()) std::printf(", %zu didn't work and stay as they are", maker.failed());
  std::printf(".\n");
  if (ok) std::printf("Start the game to see them. F4 > Graphics > HD textures switches them off and on.\n");
  return ok ? 0 : 1;
}

}  // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleTitleW(L"SkyTextures");
  fs::path upscaler = Known(FOLDERID_LocalAppData) / L"SkyLink" / L"Real-ESRGAN";
  const wchar_t* const upscaler_option = L"--upscaler=";
#else
int main(int argc, char** argv) {
  fs::path upscaler;
  const char* const upscaler_option = "--upscaler=";
#endif
  std::vector<fs::path> paths;
  char mode = 0;
  for (int i = 1; i < argc; ++i) {
    const std::basic_string<fs::path::value_type> word = argv[i];
    if (fs::path(word) == "--test") mode = '1';
    else if (fs::path(word) == "--all") mode = '2';
    else if (word.rfind(upscaler_option, 0) == 0) upscaler = word.substr(11);
    else paths.emplace_back(word);
  }
  fs::path pack = paths.size() > 1 ? paths[1] : fs::path();
#ifdef _WIN32
  if (pack.empty()) pack = Known(FOLDERID_Documents) / L"Skylanders" / L"Textures" / L"Spyro's Adventure";
#endif
  const int code = Work(paths.empty() ? fs::path() : paths[0], pack, upscaler, mode);
#ifdef _WIN32
  std::printf("\nPress Enter to close.");
  std::string wait;
  std::getline(std::cin, wait);
#endif
  return code;
}
