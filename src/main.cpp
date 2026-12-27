// SkyLink: the launcher's window. Play alone, host, or join a friend.
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "bundle.h"
#include "coop.h"
#include "game.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "local_pad.h"
#include "music.h"
#include "stb_image.h"
#include "release.h"
#include "update.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

using namespace skylink;

namespace {

// ---- The window and Direct3D ------------------------------------------------------------------------------------------

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_new_width = 0, g_new_height = 0;

void MakeTarget() {
  ID3D11Texture2D* back = nullptr;
  if (SUCCEEDED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back)))) {
    g_device->CreateRenderTargetView(back, nullptr, &g_target);
    back->Release();
  }
}

void DropTarget() {
  if (g_target) g_target->Release();
  g_target = nullptr;
}

bool MakeDevice(HWND window) {
  DXGI_SWAP_CHAIN_DESC d{};
  d.BufferCount = 2;
  d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  d.OutputWindow = window;
  d.SampleDesc.Count = 1;
  d.Windowed = TRUE;
  d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
  for (D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
    D3D_FEATURE_LEVEL got;
    if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &d, &g_swap,
                                                &g_device, &got, &g_context))) {
      MakeTarget();
      return g_target != nullptr;
    }
  }
  return false;
}

LRESULT WINAPI WindowProc(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (ImGui_ImplWin32_WndProcHandler(window, message, w, l)) return 1;
  switch (message) {
    case WM_SIZE:
      if (w != SIZE_MINIMIZED) { g_new_width = LOWORD(l); g_new_height = HIWORD(l); }
      return 0;
    case WM_GETMINMAXINFO: {
      const float s = float(GetDpiForWindow(window)) / 96.0f;
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {LONG(1000 * s), LONG(700 * s)};
      return 0;
    }
    case WM_SYSCOMMAND:
      if ((w & 0xFFF0) == SC_KEYMENU) return 0;
      break;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      break;
  }
  return DefWindowProcW(window, message, w, l);
}

// ---- The look ---------------------------------------------------------------------------------------------------------

constexpr ImU32 kInk = IM_COL32(255, 255, 255, 255), kSoft = IM_COL32(190, 214, 243, 255), kPanel = IM_COL32(32, 40, 104, 246),
                kPanelOver = IM_COL32(40, 92, 168, 255), kLine = IM_COL32(120, 170, 228, 255), kBrass = IM_COL32(255, 194, 54, 255),
                kBrassOver = IM_COL32(255, 214, 104, 255), kDark = IM_COL32(9, 28, 66, 255), kGood = IM_COL32(140, 240, 150, 255),
                kBad = IM_COL32(255, 176, 156, 255);
ImFont* g_font = nullptr;
ImFont* g_bold = nullptr;
float g_scale = 1;
float S(float v) { return v * g_scale; }

void Text(ImU32 color, float size, bool bold, const std::string& text, float wrap = 0) {
  ImGui::PushFont(bold ? g_bold : g_font, size);
  ImGui::PushStyleColor(ImGuiCol_Text, color);
  if (wrap > 0) ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
  ImGui::TextUnformatted(text.c_str(), text.c_str() + text.size());
  if (wrap > 0) ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

// A raised slab: lighter at the top, a pale rim and a soft shadow.
void Slab(ImDrawList* d, ImVec2 p, ImVec2 q, ImU32 low, ImU32 high, ImU32 rim, float round) {
  for (int i = 3; i > 0; --i) d->AddRectFilled(ImVec2(p.x - S(float(i)), p.y + S(1)), ImVec2(q.x + S(float(i)), q.y + S(float(i) * 1.6f)), IM_COL32(4, 16, 44, 26), round + S(float(i)));
  const int first = d->VtxBuffer.Size;
  d->AddRectFilled(p, q, high, round);
  ImGui::ShadeVertsLinearColorGradientKeepAlpha(d, first, d->VtxBuffer.Size, p, ImVec2(p.x, q.y), high, low);
  d->AddRect(p, q, rim, round, 0, S(2));
}

// White on blue, or dark on gold for the one thing to do next.
bool SlabButton(const char* label, bool main, ImVec2 size, float font, bool enabled = true) {
  const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + size.x, p.y + size.y);
  ImGui::BeginDisabled(!enabled);
  const bool pressed = ImGui::InvisibleButton(label, size);
  const bool over = ImGui::IsItemHovered(), down = ImGui::IsItemActive();
  ImGui::EndDisabled();
  if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float move = down ? S(1.5f) : 0;
  const ImVec2 a(p.x, p.y + move), b(q.x, q.y + move);
  if (!enabled) Slab(d, a, b, IM_COL32(48, 78, 124, 255), IM_COL32(58, 90, 138, 255), IM_COL32(98, 130, 176, 255), S(9));
  else if (main) Slab(d, a, b, over ? IM_COL32(255, 186, 40, 255) : IM_COL32(248, 170, 24, 255), over ? IM_COL32(255, 224, 124, 255) : IM_COL32(255, 206, 82, 255), IM_COL32(255, 244, 206, 255), S(9));
  else Slab(d, a, b, over ? IM_COL32(36, 98, 186, 255) : IM_COL32(24, 74, 152, 255), over ? IM_COL32(62, 132, 222, 255) : IM_COL32(42, 104, 188, 255), over ? IM_COL32(255, 255, 255, 255) : IM_COL32(170, 206, 246, 255), S(9));
  if (font <= 0) return pressed;  // the caller writes on it
  ImGui::PushFont(g_bold, font);
  const ImVec2 t = ImGui::CalcTextSize(label);
  const ImVec2 at(a.x + (size.x - t.x) / 2, a.y + (size.y - t.y) / 2);
  if (!main && enabled) d->AddText(ImVec2(at.x, at.y + S(1.5f)), IM_COL32(6, 24, 62, 190), label);
  d->AddText(at, !enabled ? IM_COL32(176, 198, 228, 255) : main ? IM_COL32(58, 32, 4, 255) : kInk, label);
  ImGui::PopFont();
  return pressed;
}

bool Button(const char* label, bool main, float width = 0, bool enabled = true) {
  return SlabButton(label, main, ImVec2(S(width), S(42)), 17, enabled);
}

// Text over the sky: with a dark edge, so that it reads on clouds too.
void SkyText(ImDrawList* d, ImVec2 middle, float size, bool bold, ImU32 color, const std::string& text) {
  ImGui::PushFont(bold ? g_bold : g_font, size);
  const ImVec2 t = ImGui::CalcTextSize(text.c_str());
  const ImVec2 at(middle.x - t.x / 2, middle.y - t.y / 2);
  for (int i = 0; i < 12; ++i) {
    const float a = float(i) * 0.5236f, r = S(size > 30 ? 2.6f : 1.6f);
    d->AddText(ImVec2(at.x + std::cos(a) * r, at.y + std::sin(a) * r + S(1)), IM_COL32(10, 40, 98, 150), text.c_str());
  }
  d->AddText(at, color, text.c_str());
  ImGui::PopFont();
}

// A picture out of the exe on the graphics card.
struct Picture {
  ID3D11ShaderResourceView* view = nullptr;
  ImVec2 size{16, 10};
};
enum { kDay, kDusk, kFly, kCourt, kTilePlay, kTileHost, kTileJoin, kStand, kTitle, kPictures };
// The player's own files for them in LookFolder(), without the ending; null: not to be changed.
constexpr const wchar_t* kOwnNames[kPictures] = {L"play", L"host", L"join", L"other", nullptr, nullptr, nullptr, L"stand", L"title"};

// Fills the box, cut where the shapes differ. `anchor` 0 keeps the left end, 1 the right.
void Cover(ImDrawList* d, const Picture& p, ImVec2 a, ImVec2 b, float alpha = 1, float round = 0, float anchor = 0.5f) {
  if (!p.view || alpha <= 0) return;
  const float box = (b.x - a.x) / (b.y - a.y), own = p.size.x / p.size.y;
  const float u = std::min(1.0f, box / own), v = std::min(1.0f, own / box);
  d->AddImageRounded(ImTextureRef(ImTextureID(reinterpret_cast<intptr_t>(p.view))), a, b, ImVec2((1 - u) * anchor, (1 - v) / 2), ImVec2((1 - u) * anchor + u, (1 + v) / 2),
                     IM_COL32(255, 255, 255, int(255 * alpha)), round);
}

// The stand in the sky: one place for each player, lit when somebody is there. The picture is seen from above so that its
// circles are 0.36 as high as wide, 2.4 times its radius across.
void Stand(ImDrawList* d, const Picture& picture, ImVec2 c, float r, const bool (&here)[4], float time) {
  const float flat = 0.36f, high = picture.size.y / picture.size.x * 1.2f;
  c.y += std::sin(time * 0.8f) * S(3);  // it floats
  for (int i = 5; i > 0; --i) d->AddEllipseFilled(ImVec2(c.x, c.y + r * 0.34f), ImVec2(r * (0.72f + float(i) * 0.05f), r * (0.72f + float(i) * 0.05f) * 0.20f), IM_COL32(40, 28, 84, 16), 0, 64);
  if (picture.view) d->AddImage(ImTextureRef(ImTextureID(reinterpret_cast<intptr_t>(picture.view))), ImVec2(c.x - r * 1.2f, c.y - r * high), ImVec2(c.x + r * 1.2f, c.y + r * high));
  const float beat = 0.5f + 0.5f * std::sin(time * 1.6f);
  d->AddEllipse(c, ImVec2(r * 0.70f, r * 0.70f * flat), IM_COL32(170, 240, 255, int(110 * beat)), 0, 80, S(5));
  const char* names[4] = {"You", "2", "3", "4"};
  const int order[4] = {3, 1, 2, 0};  // back to front
  for (int i : order) {
    const float a = 1.5708f + float(i == 0 ? 0 : i == 1 ? 2 : i == 2 ? 1 : 3) * 1.5708f;
    const ImVec2 at(c.x + std::cos(a) * r * 0.50f, c.y + std::sin(a) * r * 0.50f * flat);
    const float o = r * 0.115f;
    if (here[i]) {
      // A column of light, soft at the sides and fading upwards.
      for (int g = 1; g <= 7; ++g) {
        const float half = o * 0.16f * float(g);
        const ImU32 light = IM_COL32(255, 236, 176, 26), none = IM_COL32(255, 236, 176, 0);
        d->AddRectFilledMultiColor(ImVec2(at.x - half, at.y - o * 6), ImVec2(at.x + half, at.y - o * 1.2f), none, none, light, light);
        d->AddRectFilledMultiColor(ImVec2(at.x - half, at.y - o * 1.2f), ImVec2(at.x + half, at.y + o * 0.15f), light, light, none, none);
      }
      const float up = o * (1.25f + 0.10f * std::sin(time * 1.8f + float(i)));
      for (int g = 4; g > 0; --g) d->AddCircleFilled(ImVec2(at.x, at.y - up), o * (1 + float(g) * 0.16f), IM_COL32(255, 214, 104, 30), 40);
      d->AddCircleFilled(ImVec2(at.x, at.y - up), o, IM_COL32(248, 170, 24, 255), 40);
      d->AddCircleFilled(ImVec2(at.x - o * 0.18f, at.y - up - o * 0.22f), o * 0.70f, IM_COL32(255, 214, 104, 255), 40);
      ImGui::PushFont(g_bold, i ? 18.0f : 15.0f);
      const ImVec2 t = ImGui::CalcTextSize(names[i]);
      d->AddText(ImVec2(at.x - t.x / 2, at.y - up - t.y / 2), IM_COL32(58, 32, 4, 255), names[i]);
      ImGui::PopFont();
    }
  }
}

// A window onto the islands: the page behind it, with its name.
bool PictureButton(const char* label, const Picture& picture, ImVec2 size, float font, bool main, bool enabled = true) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  ImGui::BeginDisabled(!enabled);
  const bool pressed = ImGui::InvisibleButton(label, size), over = ImGui::IsItemHovered(), down = ImGui::IsItemActive();
  ImGui::EndDisabled();
  if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  ImDrawList* d = ImGui::GetWindowDrawList();
  const float move = down ? S(1.5f) : 0, round = S(11);
  const ImVec2 a(p.x, p.y + move), b(p.x + size.x, p.y + size.y + move);
  const float beat = main ? 0.75f + 0.25f * std::sin(float(ImGui::GetTime()) * 2.2f) : over ? 1.0f : 0.0f;
  for (int i = 6; i > 0 && beat > 0; --i) d->AddRect(ImVec2(a.x - S(float(i)), a.y - S(float(i))), ImVec2(b.x + S(float(i)), b.y + S(float(i))), IM_COL32(255, 214, 104, int(46 * beat)), round + S(float(i)), 0, S(2.5f));
  d->AddRectFilled(a, b, IM_COL32(60, 60, 130, 255), round);
  Cover(d, picture, a, b, 1, round, 0);
  // Darker where the words are.
  d->AddRectFilledMultiColor(ImVec2(a.x + size.x * (main ? 0.42f : 0), a.y + S(4)), ImVec2(b.x - S(4), b.y - S(4)), IM_COL32(28, 24, 78, main ? 0 : 90), IM_COL32(28, 24, 78, main ? 150 : 90), IM_COL32(28, 24, 78, main ? 170 : 130), IM_COL32(28, 24, 78, main ? 0 : 130));
  if (!enabled) d->AddRectFilled(a, b, IM_COL32(28, 24, 78, 130), round);
  else if (over) d->AddRectFilled(a, b, IM_COL32(255, 244, 214, 38), round);
  d->AddRect(a, b, main || over ? IM_COL32(255, 222, 128, 255) : IM_COL32(214, 164, 78, 255), round, 0, S(3.5f));
  d->AddRect(ImVec2(a.x + S(3), a.y + S(3)), ImVec2(b.x - S(3), b.y - S(3)), IM_COL32(255, 250, 226, 150), round - S(3), 0, S(1));
  ImGui::PushFont(g_bold, font);
  const float half = ImGui::CalcTextSize(label).x / 2;
  ImGui::PopFont();
  SkyText(d, ImVec2(main ? std::max(a.x + size.x * 0.70f, a.x + half + S(20)) : (a.x + b.x) / 2, (a.y + b.y) / 2), font, true, kInk, label);
  return pressed;
}

// Gold round a card, with a stud in each corner.
void Trim(ImDrawList* d, ImVec2 p, ImVec2 q, float round) {
  d->AddRect(p, q, IM_COL32(206, 154, 70, 255), round, 0, S(4));
  d->AddRect(ImVec2(p.x + S(1), p.y + S(1)), ImVec2(q.x - S(1), q.y - S(1)), IM_COL32(255, 226, 146, 255), round, 0, S(1.2f));
  for (const ImVec2 c : {ImVec2(p.x + S(4), p.y + S(4)), ImVec2(q.x - S(4), p.y + S(4)), ImVec2(p.x + S(4), q.y - S(4)), ImVec2(q.x - S(4), q.y - S(4))}) {
    d->AddCircleFilled(c, S(7), IM_COL32(150, 104, 40, 255), 20);
    d->AddCircleFilled(c, S(5.4f), IM_COL32(236, 184, 92, 255), 20);
    d->AddCircleFilled(ImVec2(c.x - S(1.4f), c.y - S(1.6f)), S(2), IM_COL32(255, 244, 206, 255), 12);
  }
}

// SkyLink's mark: two links of light round a middle.
void Mark(ImDrawList* d, ImVec2 c, float r) {
  for (int side = 0; side < 2; ++side) {
    const float from = side ? 3.55f : 0.41f;
    d->PathArcTo(c, r, from, from + 2.35f, 40);
    d->PathStroke(side ? kBrass : kInk, 0, r * 0.24f);
  }
  d->AddCircleFilled(c, r * 0.36f, kInk, 32);
}


void Dot(ImU32 color) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = S(20);
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + S(6), p.y + h * 0.55f), S(5), color, 20);
  ImGui::Dummy(ImVec2(S(16), h));
  ImGui::SameLine(0, S(4));
}

// ---- The launcher -----------------------------------------------------------------------------------------------------

std::string CodeText(CodeError error, bool wants_invite) {
  switch (error) {
    case CodeError::kNotACode:
      return wants_invite ? "That isn't an invite code. Copy the whole line your friend sent, starting with SKYLINK."
                          : "That isn't a reply code. Your friend gets it after pasting your invite.";
    case CodeError::kDamaged: return "Part of the code is missing. Copy the whole line again.";
    case CodeError::kOtherVersion: return "That code is from another version of SkyLink. Update both launchers.";
    default: return {};
  }
}

class Launcher {
 public:
  Launcher(HWND window, const Picture* art, Music& music) : window_(window), art_(art), music_(music), settings_(Settings::Load()), view_(settings_.welcomed ? View::kPlay : View::kWelcome) {
    releases_.Start();
    StartUnpack();  // a SkyLink.dat next door holds the game: lay it out, once
    shown_ = Scene(view_);
  }
  ~Launcher() {
    unpack_stop_ = true;  // closed in the middle: the part it was writing is dropped, the rest keeps
    if (unpack_.joinable()) unpack_.join();
  }
  const Settings& settings() const { return settings_; }
  bool done() const { return done_; }
  // The pictures change between two frames, never while one is being drawn.
  bool TakeReload() { return std::exchange(reload_, false); }
  void Reloaded(int own) { own_pictures_ = own; }

  void Draw() {
    FinishUnpack();
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(view->Pos);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PopStyleVar();
    // The place behind the page. A new one fades in over the last.
    // Neither of these two has a way out, so neither gets the side bar.
    const bool alone = view_ == View::kWelcome || view_ == View::kUnpacking;
    const float side = alone ? 0 : S(kSide);
    const ImVec2 from(view->Pos.x + side, view->Pos.y), to(view->Pos.x + view->Size.x, view->Pos.y + view->Size.y);
    if (Scene(view_) != shown_) { before_ = shown_; shown_ = Scene(view_); fade_ = 0; }
    fade_ = std::min(1.0f, fade_ + ImGui::GetIO().DeltaTime * 3);
    if (fade_ < 1) Cover(ImGui::GetWindowDrawList(), art_[before_], from, to);
    Cover(ImGui::GetWindowDrawList(), art_[shown_], from, to, fade_);
    music_.Update(game_.Running() || (guest_ && guest_->session.phase() == Phase::kConnected) || (host_ && host_->connected() > 0 && game_.Running()));
    // The friend's keys count only on their own page.
    if (guest_ && view_ != View::kJoin) guest_->keyboard = false;
    if (alone) {
      ImGui::SetCursorPos(ImVec2((view->Size.x - S(700)) / 2, (view->Size.y - S(400)) / 2));
      BeginCard("welcome", ImVec2(S(700), S(400)));
      if (view_ == View::kUnpacking) DrawUnpacking(); else DrawWelcome();
      EndCard();
    } else {
      DrawSide();
      ImGui::SetCursorPos(ImVec2(S(kSide), 0));
      const ImVec2 room(view->Size.x - S(kSide), view->Size.y);
      if (view_ == View::kPlay) {
        DrawPlay(room);
      } else {
        ImGui::SetCursorPos(ImVec2(S(kSide + 24), S(24)));
        // As high as what is on it, so that the place behind shows.
        const View page = view_;
        float& height = page_height_[int(page)];
        BeginCard("page", ImVec2(room.x - S(48), std::clamp(height, S(180), room.y - S(48))));
        if (view_ == View::kHost && host_) DrawHost();
        else if (view_ == View::kJoin && guest_) DrawGuest();
        else if (view_ == View::kTextures) DrawTextures();
        else if (view_ == View::kSetup) DrawSetup();
        else if (view_ == View::kSettings) DrawSettings();
        else view_ = View::kPlay;
        height = ImGui::GetCursorPosY() + S(18);
        EndCard();
        const float under = S(24) + std::clamp(height, S(180), room.y - S(48)), free = room.y - under;
        if (page == View::kJoin && guest_ && guest_->session.phase() != Phase::kConnected && free > S(170)) {  // the stand waits below
          const bool who[4] = {guest_->session.phase() == Phase::kCodeReady, false, false, false};
          Stand(ImGui::GetWindowDrawList(), art_[kStand], ImVec2(from.x + room.x / 2, from.y + under + free * 0.52f), std::min(S(210), free * 0.85f), who, float(ImGui::GetTime()));
        }
      }
    }
    ImGui::End();
  }

 private:
  enum class View { kPlay, kHost, kJoin, kTextures, kSetup, kSettings, kWelcome, kUnpacking };
  static constexpr float kSide = 206;
  static int Scene(View v) { return v == View::kPlay ? kDay : v == View::kHost ? kDusk : v == View::kJoin || v == View::kWelcome ? kFly : kCourt; }

  void BeginCard(const char* id, ImVec2 size, float padding = 24) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + size.x, p.y + size.y);
    Slab(ImGui::GetWindowDrawList(), p, q, IM_COL32(26, 28, 84, 236), IM_COL32(50, 74, 158, 232), IM_COL32(206, 154, 70, 255), S(12));
    Trim(ImGui::GetWindowDrawList(), p, q, S(12));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(padding), S(padding * 0.8f)));
    ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
  }
  void EndCard() { ImGui::EndChild(); }

  Network Net() const {
    Network n;
    if (!settings_.find_internet_address) n.stun_host.clear();
    return n;
  }

  void StartGame() { message_ = game_.Start(settings_.game); }

  void ChooseGame() {
    wchar_t path[4096] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof(o);
    o.hwndOwner = window_;
    o.lpstrFilter = L"The game (ssarecompiled.exe)\0ssarecompiled.exe\0Programs (*.exe)\0*.exe\0";
    o.lpstrFile = path;
    o.nMaxFile = 4096;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&o)) return;
    settings_.game = path;
    settings_.Save();
    message_.clear();
    setup_ = CheckSetup(settings_.game);
    if (view_ != View::kSetup && setup_ == Setup::kNoDisc) message_ = "No rom folder with default.xex was found at or above that folder.";
  }

  void Heading(const char* title, const char* below) {
    Text(kInk, 34, true, title);
    Text(kSoft, 17, false, below, ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(0, S(10)));
  }

  void Message() {
    if (message_.empty()) return;
    ImGui::Dummy(ImVec2(0, S(6)));
    Text(kBad, 17, false, message_, ImGui::GetContentRegionAvail().x);
  }

  bool Choice(const char* id, const char* title, const char* text, bool main, float width, float height) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = SlabButton(id, main, ImVec2(width, height), 0);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddText(g_bold, S(23), ImVec2(p.x + S(22), p.y + S(15)), main ? IM_COL32(58, 32, 4, 255) : kInk, title);
    d->AddText(g_font, S(16), ImVec2(p.x + S(22), p.y + S(49)), main ? IM_COL32(84, 52, 8, 255) : kSoft, text);
    return pressed;
  }

  void Go(View view) {
    message_.clear();
    if (view == View::kHost && !host_) { WantHost(); return; }
    if (view == View::kJoin && !guest_) { OpenGuest(); return; }
    if (view == View::kSetup) setup_ = CheckSetup(settings_.game);
    if (view == View::kTextures) pack_ = TexturePackSize();
    view_ = view;
  }

  void WantHost() {
    setup_ = CheckSetup(settings_.game);
    if (setup_ == Setup::kNoGame || setup_ == Setup::kNoDisc) view_ = View::kSetup;
    else OpenHost();
  }

  bool Nav(const char* label, View view, float y, bool live = false) {
    ImGui::SetCursorPos(ImVec2(S(14), y));
    const ImVec2 p = ImGui::GetCursorScreenPos(), size(S(kSide - 28), S(42)), q(p.x + size.x, p.y + size.y);
    const bool pressed = ImGui::InvisibleButton(label, size), over = ImGui::IsItemHovered(), here = view_ == view;
    if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* d = ImGui::GetWindowDrawList();
    if (here) Slab(d, p, q, IM_COL32(248, 170, 24, 255), IM_COL32(255, 206, 82, 255), IM_COL32(255, 244, 206, 255), S(21));
    else if (over) d->AddRectFilled(p, q, IM_COL32(255, 255, 255, 34), S(21));
    ImGui::PushFont(g_bold, 19);
    d->AddText(ImVec2(p.x + S(20), p.y + (size.y - ImGui::GetTextLineHeight()) / 2), here ? IM_COL32(58, 32, 4, 255) : kInk, label);
    ImGui::PopFont();
    if (live) d->AddCircleFilled(ImVec2(q.x - S(20), (p.y + q.y) / 2), S(5), here ? IM_COL32(20, 120, 50, 255) : kGood, 20);  // somebody is connected there
    if (pressed) Go(view);
    return pressed;
  }

  void DrawSide() {
    const ImVec2 size(S(kSide), ImGui::GetMainViewport()->Size.y);
    ImGui::SetCursorPos(ImVec2(0, 0));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginChild("side", size, 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilledMultiColor(p, ImVec2(p.x + size.x, p.y + size.y), IM_COL32(46, 76, 164, 255), IM_COL32(46, 76, 164, 255), IM_COL32(28, 22, 74, 255), IM_COL32(28, 22, 74, 255));
    d->AddRectFilled(ImVec2(p.x + size.x - S(5), p.y), ImVec2(p.x + size.x, p.y + size.y), IM_COL32(206, 154, 70, 255));
    d->AddRectFilled(ImVec2(p.x + size.x - S(4), p.y), ImVec2(p.x + size.x - S(2.6f), p.y + size.y), IM_COL32(255, 226, 146, 255));
    Mark(d, ImVec2(p.x + size.x / 2, p.y + S(58)), S(27));
    SkyText(d, ImVec2(p.x + size.x / 2, p.y + S(112)), 24, true, kInk, "SkyLink");
    const bool friends = host_ && host_->connected() > 0, joined = guest_ && guest_->session.phase() == Phase::kConnected;
    float y = S(154);
    Nav("Play", View::kPlay, y);
    Nav("Host", View::kHost, y + S(48), friends);
    Nav("Join", View::kJoin, y + S(96), joined);
    Nav("HD textures", View::kTextures, y + S(144));
    DrawMusic(size.y - S(206));
    y = size.y - S(144);
    Nav("Set up", View::kSetup, y);
    Nav("Settings", View::kSettings, y + S(48));
    SkyText(d, ImVec2(p.x + size.x / 2, p.y + size.y - S(20)), 13, false, kSoft, "Version " SKYLINK_VERSION);
    ImGui::EndChild();
  }

  // The loudspeaker switches the sound off and on; the line beside it is how loud.
  void DrawMusic(float y) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    bool changed = false;
    ImGui::SetCursorPos(ImVec2(S(26), y));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("mute", ImVec2(S(34), S(34)))) { settings_.music_muted = !settings_.music_muted; changed = true; settings_.Save(); }
    const bool over = ImGui::IsItemHovered(), silent = settings_.music_muted || settings_.music_volume <= 0 || !music_.works();
    if (over) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); d->AddCircleFilled(ImVec2(p.x + S(17), p.y + S(17)), S(18), IM_COL32(255, 255, 255, 34), 32); }
    const ImVec2 c(p.x + S(13), p.y + S(17));
    const ImU32 ink = silent ? kSoft : kBrass;
    d->AddRectFilled(ImVec2(c.x - S(7), c.y - S(4)), ImVec2(c.x - S(1), c.y + S(4)), ink, S(1));
    d->AddTriangleFilled(ImVec2(c.x - S(5), c.y), ImVec2(c.x + S(4), c.y - S(9)), ImVec2(c.x + S(4), c.y + S(9)), ink);
    if (silent) {
      d->AddLine(ImVec2(c.x + S(8), c.y - S(5)), ImVec2(c.x + S(17), c.y + S(5)), kBad, S(2.4f));
      d->AddLine(ImVec2(c.x + S(17), c.y - S(5)), ImVec2(c.x + S(8), c.y + S(5)), kBad, S(2.4f));
    } else {
      for (int i = 0; i < (settings_.music_volume > 0.5f ? 3 : settings_.music_volume > 0.2f ? 2 : 1); ++i) {
        d->PathArcTo(ImVec2(c.x + S(4), c.y), S(6 + 4 * float(i)), -0.75f, 0.75f, 14);
        d->PathStroke(ink, 0, S(2));
      }
    }
    const float x = S(70), width = S(kSide - 70 - 28);
    ImGui::SetCursorPos(ImVec2(x, y));
    const ImVec2 q = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("volume", ImVec2(width, S(34)));
    if (ImGui::IsItemHovered() || ImGui::IsItemActive()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemActive()) {
      settings_.music_volume = std::clamp((ImGui::GetIO().MousePos.x - q.x) / width, 0.0f, 1.0f);
      settings_.music_muted = false;
      changed = true;
    }
    if (ImGui::IsItemDeactivated()) settings_.Save();
    const float mid = q.y + S(17), at = q.x + width * settings_.music_volume;
    d->AddRectFilled(ImVec2(q.x, mid - S(4)), ImVec2(q.x + width, mid + S(4)), IM_COL32(14, 14, 48, 255), S(4));
    d->AddRectFilled(ImVec2(q.x, mid - S(4)), ImVec2(at, mid + S(4)), settings_.music_muted ? kSoft : kBrass, S(4));
    d->AddCircleFilled(ImVec2(at, mid), S(9), IM_COL32(120, 78, 24, 255), 28);
    d->AddCircleFilled(ImVec2(at, mid), S(7.4f), settings_.music_muted ? kSoft : IM_COL32(255, 226, 146, 255), 28);
    if (changed) music_.SetVolume(settings_.music_volume, settings_.music_muted);
    ImGui::PushFont(g_font, 13);
    const char* what = !music_.works() ? "No sound device" : music_.theme() ? "Theme from your disc" : "SkyLink's own tune";
    d->AddText(ImVec2(p.x + (S(kSide - 52) - ImGui::CalcTextSize(what).x) / 2, p.y + S(36)), kSoft, what);
    ImGui::PopFont();
  }

  void DrawPlay(ImVec2 room) {
    const float now = float(ImGui::GetTime());
    if (now > next_look_) {
      next_look_ = now + 10;
      setup_ = CheckSetup(settings_.game);
      pack_ = TexturePackSize();
    }
    const float cards = S(270), left = room.x - cards - S(24);
    const ImVec2 o(ImGui::GetWindowPos().x + S(kSide), ImGui::GetWindowPos().y);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const float middle = o.x + left / 2, h = room.y;
    if (const Picture& own = art_[kTitle]; own.view) {  // as large as fits above the stand
      const float k = std::min((left - S(60)) / own.size.x, h * 0.22f / own.size.y);
      const ImVec2 half(own.size.x * k / 2, own.size.y * k / 2), at(middle, o.y + S(14) + h * 0.11f);
      d->AddImage(ImTextureRef(ImTextureID(reinterpret_cast<intptr_t>(own.view))), ImVec2(at.x - half.x, at.y - half.y), ImVec2(at.x + half.x, at.y + half.y));
    } else {
      SkyText(d, ImVec2(middle, o.y + h * 0.085f), 46, true, kInk, "Spyro's Adventure");
      SkyText(d, ImVec2(middle, o.y + h * 0.085f + S(40)), 18, false, kInk, "Alone, or with up to three friends");
    }
    bool here[4] = {true, false, false, false};
    for (int i = 0; host_ && i < kFriendSlots; ++i) here[i + 1] = host_->friend_at(i).phase() == Phase::kConnected;
    Stand(d, art_[kStand], ImVec2(middle, o.y + h * 0.43f), std::min(left * 0.31f, h * 0.29f), here, now);

    const float width = std::min(left - S(48), S(500)), x = S(kSide) + (left - width) / 2, y = h * 0.60f;
    const bool runs = game_.Running(), ready = setup_ == Setup::kReady || setup_ == Setup::kOtherDisc;
    ImGui::SetCursorPos(ImVec2(x, y));
    if (PictureButton(runs ? "The game is running" : ready ? "Play" : "Set up the game", art_[kTilePlay], ImVec2(width, S(98)), runs || !ready ? 25.0f : 40.0f, true, !runs)) {
      if (ready) StartGame(); else Go(View::kSetup);
    }
    ImGui::SetCursorPos(ImVec2(x, y + S(114)));
    if (PictureButton(host_ ? "Back to hosting" : "Host a game", art_[kTileHost], ImVec2((width - S(14)) / 2, S(66)), 21, false)) Go(View::kHost);
    ImGui::SetCursorPos(ImVec2(x + (width + S(14)) / 2, y + S(114)));
    if (PictureButton(guest_ && guest_->session.phase() == Phase::kConnected ? "Back to your friend" : "Join a friend", art_[kTileJoin], ImVec2((width - S(14)) / 2, S(66)), 21, false)) Go(View::kJoin);

    const std::string next = releases_.ready();
    if (!next.empty() || !message_.empty()) {
      ImGui::SetCursorPos(ImVec2(x, y + S(194)));
      BeginCard("news", ImVec2(width, S(72)), 16);
      if (!message_.empty()) {
        Text(kBad, 16, false, message_, ImGui::GetContentRegionAvail().x);
      } else {
        if (Button("Restart now", true, 130)) done_ = releases_.Restart();
        ImGui::SameLine(0, S(14));
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(0, S(1)));
        Text(kGood, 18, true, "SkyLink " + next + " is ready");
        ImGui::EndGroup();
      }
      EndCard();
    }

    // What is going on, each with the one thing to do about it.
    const float cx = room.x + S(kSide) - cards - S(24), inner = 270 - 36;
    ImGui::SetCursorPos(ImVec2(cx, S(24)));
    BeginCard("c_players", ImVec2(cards, S(226)), 18);
    Text(kInk, 21, true, "Players");
    PadState unused;
    const bool pad = pad_.Read(unused);
    Dot(kGood);
    Text(kInk, 16, false, pad ? "You, with a controller" : "You, with the keyboard");
    for (int i = 0; i < kFriendSlots; ++i) {
      const bool on = here[i + 1];
      Dot(on ? kGood : IM_COL32(84, 122, 176, 255));
      const double ping = on ? host_->friend_at(i).ping_ms() : -1;
      Text(on ? kInk : kSoft, 16, false, "Player " + std::to_string(i + 2) + (on ? (ping < 0 ? ", connected" : ", " + std::to_string(int(std::lround(ping))) + " ms") : ": free"));
    }
    if (Button(host_ ? "Manage" : "Invite friends", false, inner)) Go(View::kHost);
    EndCard();

    ImGui::SetCursorPos(ImVec2(cx, S(264)));
    BeginCard("c_game", ImVec2(cards, S(164)), 18);
    Text(kInk, 21, true, "Your game");
    Dot(ready ? kGood : kBrass);
    Text(kInk, 16, false, setup_ == Setup::kReady ? "Ready to play" : setup_ == Setup::kOtherDisc ? "Another disc version" : setup_ == Setup::kNoDisc ? "Disc files are missing" : "Not set up yet");
    Text(kSoft, 15, false, ready ? "Only this PC needs it." : "Not needed to join a friend.");
    if (Button(ready ? "Check it" : "Set up", false, inner)) Go(View::kSetup);
    EndCard();

    ImGui::SetCursorPos(ImVec2(cx, S(442)));
    BeginCard("c_textures", ImVec2(cards, S(164)), 18);
    Text(kInk, 21, true, "HD textures");
    Dot(pack_ ? kGood : IM_COL32(84, 122, 176, 255));
    Text(kInk, 16, false, pack_ ? std::to_string(pack_) + " made" : "None yet");
    Text(kSoft, 15, false, "Sharper, from your own disc.");
    if (Button(pack_ ? "Make more" : "Make them", false, inner)) Go(View::kTextures);
    EndCard();
  }

  void DrawTextures() {
    Heading("HD textures", "Makes the game's textures four times as wide and tall, on your own graphics card.");
    const float width = std::min(S(760), ImGui::GetContentRegionAvail().x);
    Dot(pack_ ? kGood : kLine);
    Text(kInk, 18, true, pack_ ? std::to_string(pack_) + " textures made so far" : "None made yet");
    Text(kSoft, 17, false, "It reads your own disc files and uses Real-ESRGAN, a free AI upscaler. A window opens and asks whether to do the first level as a "
                           "test or the whole game. You can stop at any time and go on later.", width);
    ImGui::Dummy(ImVec2(0, S(8)));
    const bool fetching = releases_.tool() == Releases::Tool::kFetching;
    if (Button(fetching ? "Downloading..." : pack_ ? "Make more" : "Make them", true, 200, !fetching)) {
      message_.clear();
      if (!TextureTool().empty() || HasSource()) message_ = StartTextureTool(settings_.game);
      else { releases_.FetchTool(); tool_wanted_ = true; }
    }
    if (tool_wanted_ && releases_.tool() == Releases::Tool::kReady) { tool_wanted_ = false; message_ = StartTextureTool(settings_.game); }
    if (tool_wanted_ && releases_.tool() == Releases::Tool::kFailed) { tool_wanted_ = false; message_ = "SkyTextures couldn't be downloaded. Check the internet connection."; }
    Message();
    ImGui::Dummy(ImVec2(0, S(8)));
    Text(kSoft, 16, false, "In the game, F4 > Graphics > HD textures switches them off and on. Close the game while they are being made. "
                           "Keep the textures to yourself: they are made from Activision's art.", width);
  }

  void DrawSettings() {
    Heading("Settings", "Kept on this PC.");
    const float width = std::min(S(760), ImGui::GetContentRegionAvail().x);
    Text(kInk, 19, true, "The game");
    const auto path = settings_.game.u8string();
    Text(kSoft, 16, false, settings_.game.empty() ? "Not chosen yet." : std::string(path.begin(), path.end()), width);
    if (Button("Choose the game", false, 190)) ChooseGame();
    ImGui::Dummy(ImVec2(0, S(8)));
    Text(kInk, 19, true, "Connection");
    ImGui::PushFont(g_font, 17);
    if (ImGui::Checkbox("Connect over the internet", &settings_.find_internet_address)) settings_.Save();
    ImGui::PopFont();
    Text(kSoft, 16, false, settings_.find_internet_address ? "Asks a public Google server for this PC's internet address. Counts from the next invite."
                                                           : "Off: works in the same home network or over a VPN only. Counts from the next invite.", width);
    ImGui::Dummy(ImVec2(0, S(8)));
    Text(kInk, 19, true, "Your own pictures");
    Text(kSoft, 16, false, own_pictures_ ? std::to_string(own_pictures_) + " of yours in use. They stay on this PC." : "Put your own backgrounds, title and stand into a folder. They stay on this PC.", width);
    if (Button("Open the folder", false, 180)) OpenLookFolder();
    ImGui::SameLine();
    if (Button("Load my pictures", false, 190)) reload_ = true;
    ImGui::Dummy(ImVec2(0, S(8)));
    Text(kInk, 19, true, "About");
    Text(kSoft, 16, false, "SkyLink " SKYLINK_VERSION ", developed by prodbyxiouh. Fan project, not affiliated with Activision.", width);
    const std::string next = releases_.ready();
    if (!next.empty()) { if (Button(("Restart into " + next).c_str(), true, 210)) done_ = releases_.Restart(); }
    else if (Button("Release page", false, 190)) OpenPage(Page::kReleases);
    Message();
  }

  void OpenHost() {
    if (guest_ && guest_->session.phase() == Phase::kConnected) { view_ = View::kJoin; message_ = "Leave your friend's game before you host one."; return; }
    guest_.reset();
    view_ = View::kHost;
    message_.clear();
    host_ = std::make_unique<Host>();
    Invite(0);
  }

  void OpenGuest() {
    if (host_ && host_->connected() > 0) { view_ = View::kHost; message_ = "Stop hosting before you join a friend."; return; }
    host_.reset();
    view_ = View::kJoin;
    message_.clear();
    invite_.clear();
    guest_ = std::make_unique<Guest>();
    setup_ = CheckSetup(settings_.game);
  }

  // Once, on the first start: a friend who only wants to join shouldn't look for a game they don't need.
  void DrawWelcome() {
    const float width = ImGui::GetContentRegionAvail().x;
    Text(kInk, 38, true, "Welcome to SkyLink");
    Text(kSoft, 19, false, "What would you like to do first?", width);
    ImGui::Dummy(ImVec2(0, S(16)));
    const auto welcomed = [&] { settings_.welcomed = true; settings_.Save(); };
    if (Choice("w_join", "Join a friend", "You don't need the game, only this launcher.", true, width, S(84))) {
      welcomed();
      OpenGuest();
    }
    if (Choice("w_host", "Play or host myself", "You need the PC port and your own Xbox 360 disc of the game.", false, width, S(84))) {
      welcomed();
      setup_ = CheckSetup(settings_.game);
      view_ = View::kSetup;
    }
    ImGui::Dummy(ImVec2(0, S(10)));
    if (Button("Skip", false, 110)) { welcomed(); view_ = View::kPlay; }
  }

  void Step(bool done, const std::string& title, const std::string& text, float width) {
    Dot(done ? kGood : kLine);
    Text(done ? kGood : kInk, 19, true, title);
    ImGui::Indent(S(20));
    Text(kSoft, 16, false, text, width - S(20));
    ImGui::Unindent(S(20));
    ImGui::Dummy(ImVec2(0, S(4)));
  }

  // SkyLink.dat beside the exe is the game. Lay it out next to it, in the background, with the window already up: the
  // launcher is then the only thing on the stick to open.
  void StartUnpack() {
    const std::filesystem::path data = GameData();
    if (data.empty()) return;
    const std::filesystem::path into = SelfPath().parent_path();
    if (bundle::Needed(data, into) == 0) return;  // already laid out: nothing to wait for
    unpack_total_ = bundle::PayloadSize(data);
    unpack_done_ = 0;
    unpack_ready_ = false;
    unpack_failed_ = false;
    view_ = View::kUnpacking;
    unpack_ = std::thread([this, data, into] {
      unpack_why_ = bundle::Unpack(data, into, [this](uint64_t done, uint64_t total) {
        unpack_done_ = done;
        unpack_total_ = total;
        return !unpack_stop_;
      }, SelfPath());
      unpack_ready_ = true;
    });
  }

  // Between two frames, once the thread has said it is done. The join is what makes unpack_why_ safe to read.
  void FinishUnpack() {
    if (!unpack_ready_ || !unpack_.joinable()) return;
    unpack_.join();
    unpack_ready_ = false;
    if (!unpack_why_.empty()) {
      unpack_failed_ = true;  // the page stays up and says so
      return;
    }
    // The settings, and the game, are only there now.
    settings_ = Settings::Load();
    setup_ = CheckSetup(settings_.game);
    pack_ = TexturePackSize();
    view_ = settings_.welcomed ? View::kPlay : View::kWelcome;
  }

  void DrawUnpacking() {
    const float width = S(560);
    if (unpack_failed_) {
      Text(kInk, 26, true, "The game couldn't be set up");
      ImGui::Dummy(ImVec2(0, S(10)));
      Text(kBad, 17, false, unpack_why_, width);
      ImGui::Dummy(ImVec2(0, S(8)));
      Text(kSoft, 16, false, "Nothing was left half-written. Another go carries on where it stopped.", width);
      ImGui::Dummy(ImVec2(0, S(16)));
      if (Button("Try again", true, 180)) { unpack_failed_ = false; unpack_why_.clear(); StartUnpack(); }
      if (Button("Go on without it", false, 200)) { unpack_failed_ = false; view_ = View::kSetup; }
      return;
    }

    const uint64_t done = unpack_done_, total = unpack_total_;
    Text(kInk, 26, true, "Setting the game up");
    ImGui::Dummy(ImVec2(0, S(10)));
    Text(kSoft, 17, false, "The game travels with SkyLink, in SkyLink.dat. It is being laid out beside it, this once: "
                           "after today SkyLink opens straight away.", width);
    ImGui::Dummy(ImVec2(0, S(22)));

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float height = S(20), part = total ? float(double(done) / double(total)) : 0;
    ImDrawList* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(p, ImVec2(p.x + width, p.y + height), IM_COL32(14, 16, 54, 255), height / 2);
    if (part > 0) d->AddRectFilled(p, ImVec2(p.x + width * part, p.y + height), IM_COL32(206, 154, 70, 255), height / 2);
    d->AddRect(p, ImVec2(p.x + width, p.y + height), IM_COL32(50, 74, 158, 232), height / 2, 0, S(1.5f));
    ImGui::Dummy(ImVec2(width, height + S(14)));

    char line[96];
    std::snprintf(line, sizeof(line), "%.1f of %.1f GB", double(done) / (1024.0 * 1024 * 1024), double(total) / (1024.0 * 1024 * 1024));
    Text(kInk, 17, false, line);
    ImGui::Dummy(ImVec2(0, S(6)));
    Text(kSoft, 15, false, "A few minutes. You can close the window and come back to it.", width);
  }

  void DrawSetup() {
    Heading("Set up the game", "You need this to host, to play alone, or to join a friend in your own game.");
    const float width = std::min(S(760), ImGui::GetContentRegionAvail().x);
    const bool disc = setup_ == Setup::kReady || setup_ == Setup::kOtherDisc;
    Step(disc, "Your own disc", "Skylanders: Spyro's Adventure for Xbox 360 (USA, Europe), copied to this PC by you. "
                                "SkyLink and the port don't come with the game.", width);
    Step(setup_ != Setup::kNoGame, "The PC port", "Follow \"Getting started\" on the port's page. It turns your disc into the PC version.", width);
    if (Button("Open the guide", setup_ == Setup::kNoGame, 180)) OpenPage(Page::kGameGuide);
    ImGui::Dummy(ImVec2(0, S(4)));
    Step(disc, "Show SkyLink where it is",
         setup_ == Setup::kNoGame ? "Choose ssarecompiled.exe in the port's folder."
         : setup_ == Setup::kNoDisc ? "The port is there, but not your disc's files: no rom folder with default.xex was found at or above it."
         : setup_ == Setup::kReady ? "Found, and it is the disc version the port is made for."
                                   : "Found, but it isn't the disc version I know. Some others work too: the game says so when it starts.", width);
    if (Button("Choose the game", setup_ == Setup::kNoDisc, 180)) ChooseGame();
    Message();
    if (disc) {
      ImGui::Dummy(ImVec2(0, S(8)));
      if (Button("Host a game", true, 180)) Go(View::kHost);
      ImGui::SameLine();
      if (Button("Join in my game", false, 190)) { OwnGame(true); OpenGuest(); }
      ImGui::SameLine();
      if (Button("Play", false, 110)) { view_ = View::kPlay; StartGame(); }
    }
  }

  void Invite(int slot) {
    std::string why;
    if (!host_->Invite(slot, Net(), why) && !why.empty()) message_ = why;
    copied_[slot] = false;
    seat_message_[slot].clear();
  }

  void DrawHost() {
    const float right = ImGui::GetContentRegionAvail().x - S(150);
    const ImVec2 top = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(top.x + right, top.y));
    const bool back = Button("Stop hosting", false, 150);
    ImGui::SetCursorPos(top);
    Heading("Host a game", "Invite each friend with a code, then start the game. Send a code only to the friend it's for.");
    const float gap = S(14);
    const float width = (ImGui::GetContentRegionAvail().x - gap * 2) / 3;
    for (int slot = 0; slot < kFriendSlots; ++slot) {
      if (slot) ImGui::SameLine(0, gap);
      ImGui::PushID(slot);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(16)));
      ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(18, 18, 62, 190));
      ImGui::BeginChild("seat", ImVec2(width, S(270)), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
      DrawSeat(slot);
      ImGui::EndChild();
      ImGui::PopStyleColor();
      ImGui::PopStyleVar();
      ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, S(10)));
    const bool runs = game_.Running();
    if (Button(runs ? "The game is running" : "Start the game", !runs, 220, !runs)) StartGame();
    ImGui::SameLine(0, S(16));
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, S(1)));
    Text(kSoft, 16, false, host_->together().on ? "Player 2 plays in their own game. Only friends without the game need your screen."
                                                : "Friends without the game need your screen: share it, for example on Discord.", ImGui::GetContentRegionAvail().x);
    ImGui::EndGroup();
    Message();
    if (back) {
      if (host_->connected() > 0) ImGui::OpenPopup("End the session?");
      else Leave();
    }
    if (Confirm("End the session?", "Your friends will be disconnected. The game keeps running.")) Leave();
  }

  void DrawSeat(int slot) {
    Session& s = host_->friend_at(slot);
    const Phase phase = s.phase();
    const float width = ImGui::GetContentRegionAvail().x;
    Text(kInk, 20, true, "Player " + std::to_string(slot + 2));
    switch (phase) {
      case Phase::kIdle:
        if (slot > 0) Text(kSoft, 16, false, "First turn on the third" + std::string(slot > 1 ? " and fourth player" : " player") + " in the game: F4 > Extras.", width);
        else Text(kSoft, 16, false, "This place is free.", width);
        if (Button("Invite a friend", slot == 0, width / g_scale)) Invite(slot);
        break;
      case Phase::kPreparing:
        Text(kSoft, 16, false, "Making the code...", width);
        break;
      case Phase::kCodeReady: {
        Text(kSoft, 16, false, "1. Send your friend this code.", width);
        if (Button(copied_[slot] ? "Copied. Copy again" : "Copy the invite", !copied_[slot], width / g_scale)) {
          ImGui::SetClipboardText(s.code().c_str());
          copied_[slot] = true;
        }
        Text(kSoft, 16, false, "2. Copy the reply they send back.", width);
        if (Button("Paste the reply", copied_[slot], width / g_scale)) {
          const char* text = ImGui::GetClipboardText();
          bool other = false;
          seat_message_[slot] = CodeText(s.AcceptReply(text ? text : "", other), false);
          if (other) seat_message_[slot] = "That reply belongs to another invite. Check which friend got which code.";
        }
        if (!seat_message_[slot].empty()) Text(kBad, 15, false, seat_message_[slot], width);
        else if (settings_.find_internet_address && !s.outside_address())
          Text(kBad, 15, false, "No internet address was found, so this code works in your home network only.", width);
        break;
      }
      case Phase::kConnecting:
        Text(kSoft, 16, false, "Connecting...", width);
        break;
      case Phase::kConnected: {
        Dot(kGood);
        const double ping = s.ping_ms();
        Text(kGood, 17, true, ping < 0 ? "Connected" : "Connected, " + std::to_string(int(std::lround(ping))) + " ms");
        if (const TogetherStatus t = host_->together(); slot == 0 && t.on) {
          Text(kSoft, 16, false, "Plays in their own game.", width);
          Text(t.same ? kGood : kInk, 16, false, !t.their_game ? "Their game isn't running yet." : !t.my_game ? (game_.Running() ? "Your game is starting. If this stays, your port is too old for this." : "Start your game.")
                                                 : t.same ? "You are in the same level." : t.my_level && t.their_level ? "You are in different levels." : "Both of you go to the same level.", width);
        } else {
          Text(kSoft, 16, false, "Their controller works once you are in a level.", width);
        }
        if (Button("Disconnect", false, width / g_scale)) host_->Remove(slot);
        break;
      }
      case Phase::kEnded:
      case Phase::kLost:
      case Phase::kFailed:
        Text(phase == Phase::kEnded ? kSoft : kBad, 16, false, s.reason(), width);
        if (phase == Phase::kFailed) Text(kSoft, 15, false, "Make new codes and try once more. If it fails again, both of you can join the same VPN.", width);
        if (Button("New invite", true, width / g_scale)) Invite(slot);
        if (Button("Clear", false, width / g_scale)) host_->Remove(slot);
        break;
    }
  }

  void DrawGuest() {
    Session& s = guest_->session;
    const Phase phase = s.phase();
    const bool started = phase != Phase::kIdle;
    const ImVec2 top = ImGui::GetCursorPos();
    ImGui::SetCursorPos(ImVec2(top.x + ImGui::GetContentRegionAvail().x - S(150), top.y));
    const bool back = started && Button(phase == Phase::kConnected ? "Leave" : "Start again", false, 150);
    ImGui::SetCursorPos(top);
    const ImVec2 size = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("guest", ImVec2(size.x - S(170), 0), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoBackground);
    const float width = ImGui::GetContentRegionAvail().x;
    switch (phase) {
      case Phase::kIdle:
        if (!invite_.empty()) { DrawVersions(); break; }
        Heading("Join a friend", "Choose how you want to play.");
        if (Way("way_watch", "Watch my friend's screen", "You don't need the game.", !settings_.own_game, (width - S(12)) / 2)) OwnGame(false);
        ImGui::SameLine(0, S(12));
        if (Way("way_own", "Play in my own game", "Smoother. You need the port and your own disc.", settings_.own_game, (width - S(12)) / 2)) OwnGame(true);
        ImGui::Dummy(ImVec2(0, S(6)));
        if (settings_.own_game && setup_ != Setup::kReady && setup_ != Setup::kOtherDisc) {
          Text(kBad, 17, false, "SkyLink hasn't found the game on this PC yet.", width);
          if (Button("Set up the game", true, 200)) Go(View::kSetup);
          break;
        }
        Step(false, "1. Ask for an invite", "Your friend opens SkyLink, chooses Host and sends you a code.", width);
        Step(false, "2. Copy it and paste it here", "Copy the whole line, starting with SKYLINK.", width);
        PasteInvite();
        ImGui::Dummy(ImVec2(0, S(6)));
        Step(false, "3. Send the reply back", "You get a code too. Your friend pastes it, and you are connected.", width);
        break;
      case Phase::kPreparing:
        Heading("Join a friend", "Making your reply...");
        break;
      case Phase::kCodeReady:
      case Phase::kConnecting:
        Heading("Send the reply back", "Your friend pastes it, and you are connected. Keep this window open.");
        if (Button(copied_[0] ? "Copied. Copy again" : "Copy the reply", !copied_[0], 220)) {
          ImGui::SetClipboardText(s.code().c_str());
          copied_[0] = true;
        }
        ImGui::Dummy(ImVec2(0, S(8)));
        if (copied_[0]) Text(kSoft, 17, false, "Waiting for your friend to paste it...", width);
        if (settings_.find_internet_address && !s.outside_address())
          Text(kBad, 16, false, "No internet address was found, so this works in the same home network only.", width);
        break;
      case Phase::kConnected: {
        const double ping = s.ping_ms();
        if (guest_->own_game()) { DrawTogether(guest_->together(), ping, width); break; }
        Heading("You are connected", "Open your friend's screen share next to this window and play.");
        Dot(kGood);
        Text(kGood, 18, true, ping < 0 ? "Connected" : std::to_string(int(std::lround(ping))) + " ms to your friend");
        ImGui::Dummy(ImVec2(0, S(8)));
        if (guest_->has_controller) Text(kInk, 17, false, "Your controller also works while another window is in front.", width);
        else Text(kInk, 17, false, "No controller found. The keyboard works while this window is in front.", width);
        ImGui::Dummy(ImVec2(0, S(8)));
        DrawPad(guest_->shown());
        ImGui::Dummy(ImVec2(0, S(8)));
        Text(kSoft, 16, false, "Keyboard: WASD to move, Space A, Backspace B, L X, P Y, Q and E triggers, 1 and 3 shoulder buttons, "
                               "arrows right stick, Shift + arrows D-pad, Tab Back, Enter Start.", width);
        break;
      }
      default:
        Heading(phase == Phase::kEnded ? "The session is over" : "Not connected", s.reason().c_str());
        if (phase == Phase::kFailed) Text(kSoft, 16, false, "Ask for a new code and try once more. If it fails again, both of you can join the same VPN.", width);
        PasteInvite();
        break;
    }
    Message();
    ImGui::EndChild();
    if (back) {
      if (phase == Phase::kConnected) ImGui::OpenPopup("Leave the game?");
      else { Leave(); OpenGuest(); }
    }
    if (guest_ && Confirm("Leave the game?", "You will be disconnected from your friend.")) Leave();
    // Its keys count for the game only while connected, in front and with no question open.
    if (guest_) guest_->keyboard = phase == Phase::kConnected && GetForegroundWindow() == window_ && !ImGui::IsPopupOpen("Leave the game?");
  }

  // One of two ways to choose from; the chosen one is lit.
  bool Way(const char* id, const char* title, const char* text, bool chosen, float width) { return Choice(id, title, text, chosen, width, S(84)); }

  void OwnGame(bool own) {
    settings_.own_game = own;
    settings_.Save();
    setup_ = CheckSetup(settings_.game);
  }

  // The friend's side of "Both have the game".
  void DrawTogether(const TogetherStatus& t, double ping, float width) {
    const bool playing = t.same && t.friend_here;
    Heading(playing ? "You are playing together" : "You are connected", "Each of you plays in your own game.");
    Dot(kGood);
    Text(kGood, 18, true, ping < 0 ? "Connected" : std::to_string(int(std::lround(ping))) + " ms to your friend");
    ImGui::Dummy(ImVec2(0, S(6)));
    if (t.refused) {
      Text(kBad, 17, false, "Only the friend in the Player 2 place can play in their own game. Ask for an invite from that place.", width);
      return;
    }
    if (!t.on) {
      Text(kSoft, 17, false, "Waiting for your friend's SkyLink...", width);
      return;
    }
    const bool runs = game_.Running();
    Step(t.my_game, "Your game", t.my_game ? "It is running." : runs ? "Starting. If this stays, your port is too old for playing this way: see the guide." : "Start it here.", width);
    if (!runs && !t.my_game && Button("Start the game", true, 200)) StartGame();
    Step(t.their_game, "Your friend's game", t.their_game ? "It is running." : "Your friend starts theirs.", width);
    Step(t.my_figure && t.their_figure, "Your Skylanders", "Each of you puts on your own. Your friend's comes to your game by itself.", width);
    Step(t.same, "The same level", t.same ? "You are in the same level." : t.my_level && t.their_level ? "You are in different levels. Go to the same one." : "Both of you load a save and go to the same level.", width);
  }

  void PasteInvite() {
    if (!Button("Paste the invite", true, 220)) return;
    const char* text = ImGui::GetClipboardText();
    copied_[0] = false;
    const std::string pasted = text ? text : "";
    Code code;
    const CodeError error = DecodeCode(pasted, code);
    if (error == CodeError::kNone && code.kind == CodeKind::kInvite && code.version != SKYLINK_VERSION) {
      guest_->session.Close();  // back to the start of joining, with the question instead
      message_.clear();
      invite_ = pasted;
      host_version_ = code.version;
      can_join_ = code.protocol == kProtocolVersion;
      return;
    }
    guest_->UseOwnGame(settings_.own_game);
    message_ = error == CodeError::kOtherVersion ? "Your friend's SkyLink is older than 0.4.0. Ask them to update it and send a new invite."
                                                 : CodeText(guest_->session.StartGuest(Net(), pasted), true);
  }

  // The invite comes from another version of SkyLink.
  void DrawVersions() {
    const bool newer = NewerVersion(host_version_, SKYLINK_VERSION);
    Heading("Different versions", ("Your friend has SkyLink " + host_version_ + ", you have " SKYLINK_VERSION ".").c_str());
    const float width = ImGui::GetContentRegionAvail().x;
    const Releases::Wanted wanted = releases_.wanted();
    if (!newer) {
      Text(kInk, 17, false, "Yours is newer. Ask your friend to update: their SkyLink offers it when they open it. Then use a new invite.", width);
    } else if (HasSource()) {
      Text(kInk, 17, false, "This copy is built from source: get the new source and open SkyLink again.", width);
    } else if (wanted == Releases::Wanted::kReady || !releases_.ready().empty()) {
      Text(kInk, 17, false, "SkyLink " + releases_.ready() + " is ready. After the restart, paste the invite again.", width);
      if (Button("Restart now", true, 220)) done_ = releases_.Restart();
    } else {
      Text(kInk, 17, false, "Get the same version first, so that you play with the same launcher.", width);
      if (Button(wanted == Releases::Wanted::kFetching ? "Downloading..." : ("Get SkyLink " + host_version_).c_str(), true, 220, wanted != Releases::Wanted::kFetching))
        releases_.Want(host_version_);
      if (wanted == Releases::Wanted::kFailed) {
        Text(kBad, 16, false, "It couldn't be downloaded. Get it from the page instead.", width);
        if (Button("Open the download page", false, 240)) OpenPage(Page::kReleases);
      }
    }
    ImGui::Dummy(ImVec2(0, S(10)));
    if (can_join_) {
      if (Button("Join anyway", false, 150)) {
        const std::string invite = invite_;
        invite_.clear();
        guest_->UseOwnGame(settings_.own_game);
        message_ = CodeText(guest_->session.StartGuest(Net(), invite), true);
        return;
      }
      ImGui::SameLine();
    } else {
      Text(kSoft, 16, false, "These two versions can't connect to each other.", width);
    }
    if (Button("Paste another invite", false, 210)) invite_.clear();
  }

  // What is being sent, so a friend sees at once whether their controller works.
  void DrawPad(const PadState& p) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const auto at = [&](float x, float y) { return ImVec2(o.x + S(x), o.y + S(y)); };
    d->AddRectFilled(at(0, 0), at(420, 150), IM_COL32(18, 18, 62, 190), S(12));
    const auto key = [&](float x, float y, float r, bool on, const char* name) {
      d->AddCircleFilled(at(x, y), S(r), on ? kBrass : kDark, 32);
      d->AddCircle(at(x, y), S(r), kLine, 32, S(1.5f));
      ImGui::PushFont(g_bold, 14);
      const ImVec2 t = ImGui::CalcTextSize(name);
      d->AddText(ImVec2(at(x, y).x - t.x / 2, at(x, y).y - t.y / 2), on ? kDark : kSoft, name);
      ImGui::PopFont();
    };
    const auto stick = [&](float x, float y, int16_t sx, int16_t sy, bool on) {
      d->AddCircleFilled(at(x, y), S(30), kDark, 40);
      d->AddCircle(at(x, y), S(30), kLine, 40, S(1.5f));
      d->AddCircleFilled(at(x + float(sx) / 32768 * 18, y - float(sy) / 32768 * 18), S(13), on ? kBrass : kSoft, 32);
    };
    const auto on = [&](int bit) { return (p.buttons & bit) != 0; };
    stick(60, 88, p.lx, p.ly, on(0x0040));
    stick(260, 88, p.rx, p.ry, on(0x0080));
    key(130, 72, 12, on(0x0001), "^");
    key(130, 116, 12, on(0x0002), "v");
    key(108, 94, 12, on(0x0004), "<");
    key(152, 94, 12, on(0x0008), ">");
    key(190, 88, 13, on(0x0020), "-");
    key(350, 118, 14, on(0x1000), "A");
    key(378, 90, 14, on(0x2000), "B");
    key(322, 90, 14, on(0x4000), "X");
    key(350, 62, 14, on(0x8000), "Y");
    key(40, 26, 14, p.left_trigger > 30, "LT");
    key(76, 26, 14, on(0x0100), "LB");
    key(344, 26, 14, on(0x0200), "RB");
    key(380, 26, 14, p.right_trigger > 30, "RT");
    key(210, 26, 14, on(0x0010), "St");
    ImGui::Dummy(ImVec2(S(420), S(150)));
  }

  bool Confirm(const char* title, const char* text) {
    bool yes = false;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove)) {
      Text(kInk, 22, true, title);
      Text(kSoft, 17, false, text);
      ImGui::Dummy(ImVec2(S(380), S(6)));
      if (Button("Disconnect", true, 150)) { yes = true; ImGui::CloseCurrentPopup(); }
      ImGui::SameLine();
      if (Button("Stay", false, 110)) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    return yes;
  }

  void Leave() {
    host_.reset();
    guest_.reset();
    message_.clear();
    invite_.clear();
    view_ = View::kPlay;
  }

  HWND window_;
  const Picture* art_;
  Music& music_;
  int shown_ = kDay, before_ = kDay;
  float fade_ = 1, page_height_[8] = {};
  LocalPad pad_;
  size_t pack_ = 0;
  float next_look_ = 0;
  Settings settings_;
  Game game_;
  std::unique_ptr<Host> host_;
  std::unique_ptr<Guest> guest_;
  std::string message_, seat_message_[kFriendSlots];
  bool copied_[kFriendSlots] = {};
  Releases releases_;
  View view_;
  Setup setup_ = Setup::kNoGame;
  std::string invite_, host_version_;  // an invite from another version, while the friend decides
  bool can_join_ = false;
  bool tool_wanted_ = false, done_ = false, reload_ = false;
  std::thread unpack_;                                    // laying the game out of SkyLink.dat
  std::atomic<uint64_t> unpack_done_{0}, unpack_total_{0};
  std::atomic<bool> unpack_ready_{false}, unpack_stop_{false};
  std::string unpack_why_;      // the worker's, read only once it is joined
  bool unpack_failed_ = false;  // and only then worth showing
  int own_pictures_ = 0;
};

void Style() {
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  s.WindowPadding = ImVec2(28, 22);
  s.FramePadding = ImVec2(12, 8);
  s.ItemSpacing = ImVec2(10, 9);
  s.FrameRounding = 8;
  s.ChildRounding = 10;
  s.PopupRounding = 10;
  s.WindowBorderSize = 0;
  s.Colors[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
  s.Colors[ImGuiCol_ChildBg] = ImGui::ColorConvertU32ToFloat4(kPanel);
  s.Colors[ImGuiCol_PopupBg] = ImGui::ColorConvertU32ToFloat4(kPanel);
  s.Colors[ImGuiCol_Border] = ImGui::ColorConvertU32ToFloat4(kLine);
  s.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(kInk);
  s.Colors[ImGuiCol_FrameBg] = ImGui::ColorConvertU32ToFloat4(kDark);
  s.Colors[ImGuiCol_FrameBgHovered] = ImGui::ColorConvertU32ToFloat4(kPanelOver);
  s.Colors[ImGuiCol_CheckMark] = ImGui::ColorConvertU32ToFloat4(kBrass);
  s.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.01f, 0.06f, 0.18f, 0.6f);
  s.ScaleAllSizes(g_scale);
  s.FontScaleDpi = g_scale;
}

// Something built into the exe (skylink.rc.in).
std::pair<const uint8_t*, size_t> Built(int id) {
  HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RCDATA
  HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
  return loaded ? std::pair(static_cast<const uint8_t*>(LockResource(loaded)), size_t(SizeofResource(nullptr, found))) : std::pair<const uint8_t*, size_t>(nullptr, 0);
}

ImFont* LoadFont(int id) {
  const auto [data, size] = Built(id);
  if (!data) return nullptr;
  ImFontConfig config;
  config.FontDataOwnedByAtlas = false;
  return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(data), int(size), 18, &config);
}

Picture MakePicture(const uint8_t* data, size_t bytes) {
  int w = 0, h = 0, channels = 0;
  stbi_uc* px = data ? stbi_load_from_memory(data, int(bytes), &w, &h, &channels, 4) : nullptr;
  if (!px) return {};
  if (w > 8192 || h > 8192) { stbi_image_free(px); return {}; }
  D3D11_TEXTURE2D_DESC d{};
  d.Width = UINT(w);
  d.Height = UINT(h);
  d.MipLevels = d.ArraySize = 1;
  d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  d.SampleDesc.Count = 1;
  d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  const D3D11_SUBRESOURCE_DATA pixels{px, UINT(w) * 4, 0};
  ID3D11Texture2D* texture = nullptr;
  ID3D11ShaderResourceView* view = nullptr;
  if (SUCCEEDED(g_device->CreateTexture2D(&d, &pixels, &texture))) {
    g_device->CreateShaderResourceView(texture, nullptr, &view);
    texture->Release();
  }
  stbi_image_free(px);
  return {view, ImVec2(float(w), float(h))};
}

// SkyLink's own pictures, or the player's where there is one. How many are the player's.
int LoadArt(Picture (&art)[kPictures]) {
  int own = 0;
  for (int i = 0; i < kPictures; ++i) {
    if (art[i].view) art[i].view->Release();
    art[i] = {};
    for (const wchar_t* ending : {L".png", L".jpg", L".jpeg"}) {
      if (!kOwnNames[i] || art[i].view) break;
      std::ifstream in(LookFolder() / (std::wstring(kOwnNames[i]) + ending), std::ios::binary | std::ios::ate);
      const std::streamoff size = in ? std::streamoff(in.tellg()) : 0;
      if (size <= 0 || size > (64 << 20)) continue;
      std::vector<uint8_t> data(static_cast<size_t>(size));
      in.seekg(0);
      if (in.read(reinterpret_cast<char*>(data.data()), size)) art[i] = MakePicture(data.data(), data.size());
    }
    if (art[i].view) { ++own; continue; }
    const auto [data, bytes] = Built(110 + i);
    if (data) art[i] = MakePicture(data, bytes);
  }
  return own;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR arguments, int) {
  const std::wstring asked = arguments ? arguments : L"";
  if (asked == L"--install") return Install() ? 0 : 1;
  RemoveOld();
  // "--updated": just built, so never again right away, whatever the clock or the files say.
  if (asked != L"--updated" && UpdateFromSource()) return 0;
  ImGui_ImplWin32_EnableDpiAwareness();
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.style = CS_CLASSDC;
  wc.lpfnWndProc = WindowProc;
  wc.hInstance = instance;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
  wc.lpszClassName = L"SkyLinkLauncher";
  RegisterClassExW(&wc);
  const float dpi = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
  HWND window = CreateWindowExW(0, wc.lpszClassName, L"SkyLink", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, int(1240 * dpi),
                                int(800 * dpi), nullptr, nullptr, instance, nullptr);
  if (!window || !MakeDevice(window)) {
    MessageBoxW(window, L"SkyLink needs Direct3D 11, and it couldn't be started.", L"SkyLink", MB_ICONERROR);
    return 1;
  }
  const BOOL dark = TRUE;
  DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));  // DWMWA_USE_IMMERSIVE_DARK_MODE
  ShowWindow(window, SW_SHOWDEFAULT);

  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  ImGui_ImplWin32_Init(window);
  ImGui_ImplDX11_Init(g_device, g_context);
  g_font = LoadFont(102);
  g_bold = LoadFont(103);
  if (!g_font) g_font = ImGui::GetIO().Fonts->AddFontDefaultVector();
  if (!g_bold) g_bold = g_font;
  g_scale = ImGui_ImplWin32_GetDpiScaleForHwnd(window);
  Style();

  Picture art[kPictures];
  const int own = LoadArt(art);
  {
    Music music;
    Launcher launcher(window, art, music);
    launcher.Reloaded(own);
    music.SetVolume(launcher.settings().music_volume, launcher.settings().music_muted);
    const auto [tune, tune_size] = Built(120);
    music.Start(tune, tune_size, CheckSetup(launcher.settings().game) == Setup::kNoGame ? std::filesystem::path() : launcher.settings().game);
    bool running = true;
    while (running) {
      MSG m;
      while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) running = false;
        TranslateMessage(&m);
        DispatchMessageW(&m);
      }
      if (!running) break;
      if (IsIconic(window)) { music.Update(true); Sleep(50); continue; }
      if (g_new_width && g_new_height) {
        DropTarget();
        g_swap->ResizeBuffers(0, g_new_width, g_new_height, DXGI_FORMAT_UNKNOWN, 0);
        g_new_width = g_new_height = 0;
        MakeTarget();
      }
      const float scale = ImGui_ImplWin32_GetDpiScaleForHwnd(window);
      if (scale != g_scale) { g_scale = scale; Style(); }
      ImGui_ImplDX11_NewFrame();
      ImGui_ImplWin32_NewFrame();
      ImGui::NewFrame();
      launcher.Draw();
      if (launcher.done()) running = false;
      ImGui::Render();
      const float clear[4] = {0.18f, 0.55f, 0.88f, 1};
      g_context->OMSetRenderTargets(1, &g_target, nullptr);
      g_context->ClearRenderTargetView(g_target, clear);
      ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
      g_swap->Present(1, 0);
      if (launcher.TakeReload()) launcher.Reloaded(LoadArt(art));
      if (GetForegroundWindow() != window) Sleep(40);  // the game gets the graphics card
    }
    ShowWindow(window, SW_HIDE);  // saying goodbye to friends and a download under way can take a moment
  }
  for (Picture& p : art) if (p.view) p.view->Release();
  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  DropTarget();
  g_swap->Release();
  g_context->Release();
  g_device->Release();
  DestroyWindow(window);
  return 0;
}
