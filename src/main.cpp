// SkyLink: the launcher's window. Play alone, host, or join a friend.
#include <windows.h>
#include <commdlg.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "coop.h"
#include "game.h"
#include "imgui.h"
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
      reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {LONG(860 * s), LONG(600 * s)};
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

constexpr ImU32 kInk = IM_COL32(234, 241, 247, 255), kSoft = IM_COL32(158, 178, 196, 255), kPanel = IM_COL32(20, 41, 58, 255),
                kPanelOver = IM_COL32(27, 55, 76, 255), kLine = IM_COL32(52, 84, 108, 255), kBrass = IM_COL32(236, 184, 92, 255),
                kBrassOver = IM_COL32(248, 204, 122, 255), kDark = IM_COL32(12, 25, 37, 255), kGood = IM_COL32(110, 214, 160, 255),
                kBad = IM_COL32(255, 142, 122, 255);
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

bool Button(const char* label, bool main, float width = 0, bool enabled = true) {
  ImGui::BeginDisabled(!enabled);
  ImGui::PushStyleColor(ImGuiCol_Button, main ? kBrass : kPanelOver);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, main ? kBrassOver : kLine);
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, main ? kBrassOver : kLine);
  ImGui::PushStyleColor(ImGuiCol_Text, main ? kDark : kInk);
  ImGui::PushFont(g_bold, 17);
  const bool pressed = ImGui::Button(label, ImVec2(S(width), S(42)));
  ImGui::PopFont();
  ImGui::PopStyleColor(4);
  ImGui::EndDisabled();
  return pressed;
}

// Rings round a bright middle, like a figure stand seen from above: the launcher's own mark. `lit` 0..3 seats.
void Rings(ImDrawList* draw, ImVec2 at, float r, int lit, float time) {
  draw->AddCircleFilled(at, r * 1.02f, IM_COL32(9, 20, 30, 255), 96);
  draw->AddCircle(at, r, kLine, 96, S(2));
  draw->AddCircle(at, r * 0.74f, kLine, 96, S(1.5f));
  for (int i = 0; i < 24; ++i) {
    const float a = float(i) * 6.2831853f / 24.0f + time * 0.05f;
    const float from = i % 6 == 0 ? 0.78f : 0.86f;
    draw->AddLine(ImVec2(at.x + std::cos(a) * r * from, at.y + std::sin(a) * r * from),
                  ImVec2(at.x + std::cos(a) * r * 0.95f, at.y + std::sin(a) * r * 0.95f), i % 6 == 0 ? kBrass : kLine, S(2));
  }
  for (int i = 0; i < 4; ++i) {  // the host's seat and three friends'
    const float a = -1.5707963f + float(i) * 1.5707963f;
    const ImVec2 p(at.x + std::cos(a) * r * 0.42f, at.y + std::sin(a) * r * 0.42f);
    const bool on = i <= lit;
    draw->AddCircleFilled(p, r * 0.13f, on ? kBrass : kPanel, 32);
    draw->AddCircle(p, r * 0.13f, on ? kBrassOver : kLine, 32, S(1.5f));
  }
}

void Dot(ImU32 color) {
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const float h = ImGui::GetTextLineHeight();
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + S(6), p.y + h * 0.5f), S(5), color, 20);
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
  explicit Launcher(HWND window) : window_(window), settings_(Settings::Load()) { releases_.Start(); }
  bool done() const { return done_; }

  void Draw() {
    const ImGuiViewport* view = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(view->Pos);
    ImGui::SetNextWindowSize(view->Size);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::GetWindowDrawList()->AddRectFilledMultiColor(view->Pos, ImVec2(view->Pos.x + view->Size.x, view->Pos.y + view->Size.y),
                                                        IM_COL32(14, 32, 47, 255), IM_COL32(14, 32, 47, 255), IM_COL32(24, 58, 74, 255),
                                                        IM_COL32(17, 42, 58, 255));
    if (host_) DrawHost();
    else if (guest_) DrawGuest();
    else DrawHome();
    ImGui::End();
  }

 private:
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
    message_ = GameFolder(settings_.game).empty() ? "No rom folder with default.xex was found at or above that folder." : "";
  }

  void Heading(const char* title, const char* below) {
    Text(kInk, 34, true, title);
    Text(kSoft, 17, false, below, ImGui::GetContentRegionAvail().x);
    ImGui::Dummy(ImVec2(0, S(14)));
  }

  void Message() {
    if (message_.empty()) return;
    ImGui::Dummy(ImVec2(0, S(6)));
    Text(kBad, 17, false, message_, ImGui::GetContentRegionAvail().x);
  }

  bool Choice(const char* id, const char* title, const char* text, bool main, float width, float height) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(width, height));
    const bool over = ImGui::IsItemHovered();
    if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 q(p.x + width, p.y + height);
    d->AddRectFilled(p, q, main ? (over ? kBrassOver : kBrass) : (over ? kPanelOver : kPanel), S(10));
    if (!main) d->AddRect(p, q, over ? kBrass : kLine, S(10), 0, S(1.5f));
    d->AddText(g_bold, S(24), ImVec2(p.x + S(22), p.y + S(17)), main ? kDark : kInk, title);
    d->AddText(g_font, S(16), ImVec2(p.x + S(22), p.y + S(49)), main ? IM_COL32(60, 45, 18, 255) : kSoft, text);
    return pressed;
  }

  void DrawHome() {
    const ImVec2 size = ImGui::GetContentRegionAvail();
    const float left = std::min(S(520), size.x * 0.56f);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float r = std::min((size.x - left) * 0.40f, size.y * 0.33f);
    Rings(ImGui::GetWindowDrawList(), ImVec2(origin.x + left + (size.x - left) * 0.54f, origin.y + size.y * 0.47f), r, 0, float(ImGui::GetTime()));

    ImGui::BeginChild("home", ImVec2(left, 0), 0, ImGuiWindowFlags_NoBackground);
    ImGui::Dummy(ImVec2(0, S(2)));
    Text(kInk, 46, true, "SkyLink");
    const std::string next = releases_.ready();
    if (next.empty()) {
      Text(kSoft, 18, false, "Spyro's Adventure with friends, connected directly from PC to PC.", left);
    } else {
      if (Button("Restart now", true, 130)) done_ = releases_.Restart();
      ImGui::SameLine(0, S(12));
      ImGui::AlignTextToFramePadding();
      Text(kGood, 17, true, "SkyLink " + next + " is ready.");
    }
    ImGui::Dummy(ImVec2(0, S(8)));
    const float w = ImGui::GetContentRegionAvail().x - S(2), h = S(84);
    const bool runs = game_.Running();
    if (Choice("play", runs ? "The game is running" : "Play", "Start the game on this PC", true, w, h) && !runs) StartGame();
    if (Choice("host", "Host a game", "Your PC runs the game, up to three friends join", false, w, h)) {
      message_.clear();
      host_ = std::make_unique<Host>();
      Invite(0);
    }
    if (Choice("join", "Join a friend", "You need an invite code, but not the game", false, w, h)) {
      message_.clear();
      guest_ = std::make_unique<Guest>();
    }
    Message();
    ImGui::Dummy(ImVec2(0, S(2)));
    if (settings_.game.empty()) {
      Text(kSoft, 16, false, "To play or host, choose ssarecompiled.exe.");
    } else {
      const auto path = settings_.game.u8string();
      Text(kSoft, 16, false, "Game: " + std::string(path.begin(), path.end()), left);
    }
    if (Button("Choose the game", false, 190)) ChooseGame();
    if (!settings_.game.empty()) {
      ImGui::SameLine();
      const bool fetching = releases_.tool() == Releases::Tool::kFetching;
      if (Button(fetching ? "Downloading..." : "HD textures", false, 160, !fetching)) {
        message_.clear();
        if (!TextureTool().empty() || HasSource()) message_ = StartTextureTool(settings_.game);
        else { releases_.FetchTool(); tool_wanted_ = true; }
      }
      if (tool_wanted_ && releases_.tool() == Releases::Tool::kReady) { tool_wanted_ = false; message_ = StartTextureTool(settings_.game); }
      if (tool_wanted_ && releases_.tool() == Releases::Tool::kFailed) { tool_wanted_ = false; message_ = "SkyTextures couldn't be downloaded. Check the internet connection."; }
    }
    ImGui::PushFont(g_font, 16);
    if (ImGui::Checkbox("Connect over the internet", &settings_.find_internet_address)) settings_.Save();
    ImGui::PopFont();
    Text(kSoft, 15, false, settings_.find_internet_address ? "Asks a public Google server for this PC's internet address."
                                                           : "Off: works in the same home network or over a VPN only.", left);
    Text(kSoft, 15, false, "SkyLink " SKYLINK_VERSION ", developed by prodbyxiouh");
    ImGui::EndChild();
  }

  void Invite(int slot) {
    std::string why;
    if (!host_->Invite(slot, Net(), why) && !why.empty()) message_ = why;
    copied_[slot] = false;
    seat_message_[slot].clear();
  }

  void DrawHost() {
    const bool back = Button("< Back", false, 100);
    ImGui::Dummy(ImVec2(0, S(6)));
    Heading("Host a game", "Invite each friend with a code, then start the game. Send a code only to the friend it's for.");
    const float gap = S(14);
    const float width = (ImGui::GetContentRegionAvail().x - gap * 2) / 3;
    for (int slot = 0; slot < kFriendSlots; ++slot) {
      if (slot) ImGui::SameLine(0, gap);
      ImGui::PushID(slot);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(S(18), S(16)));
      ImGui::BeginChild("seat", ImVec2(width, S(310)), ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
      DrawSeat(slot);
      ImGui::EndChild();
      ImGui::PopStyleVar();
      ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, S(10)));
    const bool runs = game_.Running();
    if (Button(runs ? "The game is running" : "Start the game", !runs, 220, !runs)) StartGame();
    ImGui::SameLine(0, S(16));
    ImGui::BeginGroup();
    ImGui::Dummy(ImVec2(0, S(1)));
    Text(kSoft, 16, false, "Friends can't see the game through SkyLink yet. Share your screen, for example on Discord.", ImGui::GetContentRegionAvail().x);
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
        Text(kSoft, 16, false, "Their controller works once you are in a level.", width);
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
    const bool back = Button("< Back", false, 100);
    ImGui::Dummy(ImVec2(0, S(6)));
    const ImVec2 size = ImGui::GetContentRegionAvail();
    const float left = size.x * 0.55f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    if (phase != Phase::kConnected) {
      const float r = std::min((size.x - left) * 0.38f, size.y * 0.32f);
      Rings(ImGui::GetWindowDrawList(), ImVec2(origin.x + left + (size.x - left) * 0.54f, origin.y + size.y * 0.42f), r, 0, float(ImGui::GetTime()));
    }
    ImGui::BeginChild("guest", ImVec2(phase == Phase::kConnected ? 0 : left, 0), 0, ImGuiWindowFlags_NoBackground);
    const float width = ImGui::GetContentRegionAvail().x;
    switch (phase) {
      case Phase::kIdle:
        Heading("Join a friend", "Copy the invite code your friend sent you, then paste it here.");
        PasteInvite();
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
      else Leave();
    }
    if (guest_ && Confirm("Leave the game?", "You will be disconnected from your friend.")) Leave();
    // Its keys count for the game only while connected, in front and with no question open.
    if (guest_) guest_->keyboard = phase == Phase::kConnected && GetForegroundWindow() == window_ && !ImGui::IsPopupOpen("Leave the game?");
  }

  void PasteInvite() {
    if (!Button("Paste the invite", true, 220)) return;
    const char* text = ImGui::GetClipboardText();
    copied_[0] = false;
    message_ = CodeText(guest_->session.StartGuest(Net(), text ? text : ""), true);
  }

  // What is being sent, so a friend sees at once whether their controller works.
  void DrawPad(const PadState& p) {
    ImDrawList* d = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetCursorScreenPos();
    const auto at = [&](float x, float y) { return ImVec2(o.x + S(x), o.y + S(y)); };
    d->AddRectFilled(at(0, 0), at(420, 150), kPanel, S(12));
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
  }

  HWND window_;
  Settings settings_;
  Game game_;
  std::unique_ptr<Host> host_;
  std::unique_ptr<Guest> guest_;
  std::string message_, seat_message_[kFriendSlots];
  bool copied_[kFriendSlots] = {};
  Releases releases_;
  bool tool_wanted_ = false, done_ = false;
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
  s.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.02f, 0.05f, 0.08f, 0.65f);
  s.ScaleAllSizes(g_scale);
  s.FontScaleDpi = g_scale;
}

ImFont* LoadFont(const wchar_t* name) {
  wchar_t folder[MAX_PATH];
  if (!GetWindowsDirectoryW(folder, MAX_PATH)) return nullptr;
  const std::filesystem::path path = std::filesystem::path(folder) / L"Fonts" / name;
  std::error_code error;
  if (!std::filesystem::exists(path, error)) return nullptr;
  return ImGui::GetIO().Fonts->AddFontFromFileTTF(path.string().c_str(), 18);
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
  HWND window = CreateWindowExW(0, wc.lpszClassName, L"SkyLink", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, int(1040 * dpi),
                                int(700 * dpi), nullptr, nullptr, instance, nullptr);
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
  g_font = LoadFont(L"segoeui.ttf");
  g_bold = LoadFont(L"seguisb.ttf");
  if (!g_font) g_font = ImGui::GetIO().Fonts->AddFontDefaultVector();
  if (!g_bold) g_bold = g_font;
  g_scale = ImGui_ImplWin32_GetDpiScaleForHwnd(window);
  Style();

  {
    Launcher launcher(window);
    bool running = true;
    while (running) {
      MSG m;
      while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) running = false;
        TranslateMessage(&m);
        DispatchMessageW(&m);
      }
      if (!running) break;
      if (IsIconic(window)) { Sleep(50); continue; }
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
      const float clear[4] = {0.055f, 0.125f, 0.184f, 1};
      g_context->OMSetRenderTargets(1, &g_target, nullptr);
      g_context->ClearRenderTargetView(g_target, clear);
      ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
      g_swap->Present(1, 0);
      if (GetForegroundWindow() != window) Sleep(40);  // the game gets the graphics card
    }
    ShowWindow(window, SW_HIDE);  // saying goodbye to friends and a download under way can take a moment
  }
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
