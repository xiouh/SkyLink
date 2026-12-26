#include "music.h"

#include <windows.h>
#include <shlobj.h>

#include <string>

#include "game.h"
#include "miniaudio.h"

namespace fs = std::filesystem;

namespace skylink {
namespace {

fs::path Known(REFKNOWNFOLDERID id) {
  PWSTR folder = nullptr;
  fs::path path;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &folder))) path = folder;
  CoTaskMemFree(folder);
  return path;
}

}  // namespace

struct Music::Sound {
  ma_engine engine{};
  ma_decoder decoder{};
  ma_sound tune{}, theme{};
  bool has_engine = false, has_decoder = false, has_tune = false, has_theme = false, quiet = true;
  ~Sound() {
    if (has_theme) ma_sound_uninit(&theme);
    if (has_tune) ma_sound_uninit(&tune);
    if (has_decoder) ma_decoder_uninit(&decoder);
    if (has_engine) ma_engine_uninit(&engine);
  }
};

Music::Music() : sound_(std::make_unique<Sound>()) { sound_->has_engine = ma_engine_init(nullptr, &sound_->engine) == MA_SUCCESS; }

Music::~Music() {
  stop_ = true;
  if (worker_.joinable()) worker_.join();
}

bool Music::theme() const { return sound_->has_theme; }
bool Music::works() const { return sound_->has_engine; }

void Music::Play(const fs::path& file) {
  Sound& s = *sound_;
  if (!s.has_engine || s.has_theme) return;
  if (ma_sound_init_from_file_w(&s.engine, file.c_str(), MA_SOUND_FLAG_STREAM | MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, nullptr, &s.theme) != MA_SUCCESS) return;
  s.has_theme = true;
  ma_sound_set_looping(&s.theme, MA_TRUE);
  if (s.has_tune) ma_sound_stop_with_fade_in_milliseconds(&s.tune, 1200);
  s.quiet = true;  // Update fades it in
}

void Music::Start(const uint8_t* tune, size_t size, const fs::path& game) {
  Sound& s = *sound_;
  if (!s.has_engine) return;
  std::error_code error;
  const fs::path ours = Known(FOLDERID_LocalAppData) / L"SkyLink" / L"title_music.wav";
  for (const fs::path& file : {Known(FOLDERID_Documents) / L"Skylanders" / L"Pictures" / L"Spyro's Adventure" / L"title_music.wav", ours}) {
    if (fs::exists(file, error)) Play(file);
    if (s.has_theme) return;
  }
  const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 2, 44100);
  s.has_decoder = ma_decoder_init_memory(tune, size, &config, &s.decoder) == MA_SUCCESS;
  s.has_tune = s.has_decoder && ma_sound_init_from_data_source(&s.engine, &s.decoder, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &s.tune) == MA_SUCCESS;
  if (s.has_tune) ma_sound_set_looping(&s.tune, MA_TRUE);

  // The game is here but its theme isn't yet: ask the port for it. It writes the file from the disc and ends, with no window.
  const fs::path folder = game.empty() ? fs::path() : GameFolder(game);
  if (folder.empty()) return;
  exporting_ = ours;
  worker_ = std::thread([this, game, folder, ours] {
    std::error_code e;
    fs::create_directories(ours.parent_path(), e);
    std::wstring command = L"\"" + game.wstring() + L"\" \"--export_title_music=" + ours.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(game.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup, &info)) return;
    DWORD done = WAIT_TIMEOUT;
    for (int i = 0; i < 150 && done == WAIT_TIMEOUT && !stop_; ++i) done = WaitForSingleObject(info.hProcess, 200);
    if (done == WAIT_TIMEOUT) TerminateProcess(info.hProcess, 1);  // an older port that doesn't know the option starts the game: not wanted
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    if (done == WAIT_OBJECT_0 && fs::exists(ours, e)) exported_ = true;
  });
}

void Music::SetVolume(float volume, bool muted) {
  // Squared: the ear hears the lower half of a straight scale as nearly full.
  if (sound_->has_engine) ma_engine_set_volume(&sound_->engine, muted ? 0.0f : volume * volume);
}

void Music::Update(bool quiet) {
  Sound& s = *sound_;
  if (!s.has_engine) return;
  if (exported_.exchange(false)) Play(exporting_);
  ma_sound* now = s.has_theme ? &s.theme : s.has_tune ? &s.tune : nullptr;
  if (!now || quiet == s.quiet) return;
  s.quiet = quiet;
  if (quiet) {
    ma_sound_set_fade_in_milliseconds(now, -1, 0, 900);
  } else {
    if (!ma_sound_is_playing(now)) ma_sound_set_fade_in_milliseconds(now, 0, 1, 1800);
    else ma_sound_set_fade_in_milliseconds(now, -1, 1, 1800);
    ma_sound_start(now);
  }
}

}  // namespace skylink
