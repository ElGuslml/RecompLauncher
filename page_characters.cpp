// The Mods tab's Characters section (launcher next; character_import.h, game::kCharacterImport), in the category's
// place: a card for each source game (its files found through the profile store, or not; what it has imported, or is
// importing, or what was just done; Import from the files found, Choose… a disc image or a game folder's default.xex,
// Delete, and its pack's switch), then the characters imported, each a row with its looks' count and a switch for all
// of them, opened (A) to a row for each look with its own switch. The looks switched off are written to the options
// file (imported_characters_off) and left out by the game. The note at the foot is page_settings.cpp's.

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <map>
#include <string>
#include <vector>

#include <SDL3/SDL_dialog.h>
#include <imgui_internal.h>

#include "app.h"
#include "game.h"
#include "install.h"
#include "launcher_log.h"
#include "pages.h"
#include "profile_store.h"

namespace launcher {

using namespace ui;

namespace {

// What the import's thread returns when the files chosen are not the game's.
constexpr char kNotTheGame[] = "not the game's files";

std::wstring Wide(const std::string& utf8) {
  int length = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
  std::wstring wide(size_t(std::max(length, 1)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), length);
  wide.resize(wcslen(wide.c_str()));
  return wide;
}

std::string Utf8(const std::wstring& wide) {
  if (wide.empty()) return {};
  int length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string text(size_t(std::max(length, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), text.data(), length, nullptr, nullptr);
  return text;
}

// "1,4 GB", or "350 MB" below a gigabyte (the DLC page's).
std::string SizeText(uint64_t bytes, const char* decimal_separator) {
  char text[32];
  if (bytes >= 1024ull * 1024 * 1024) {
    std::snprintf(text, sizeof(text), "%.1f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
  } else {
    std::snprintf(text, sizeof(text), "%.0f MB", std::max(1.0, double(bytes) / (1024.0 * 1024.0)));
  }
  std::string out = text;
  std::replace(out.begin(), out.end(), '.', decimal_separator[0]);
  return out;
}

std::string Formatted(const char* format, const std::string& a) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str());
  return text;
}

const SourceGameInfo& InfoOf(SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) return g;
  }
  return SourceGames().front();
}

std::string GameKey(const SourceGameInfo& info) { return info.id; }

// A character's row: its looks, in the definitions' order.
struct CharacterGroup {
  std::string key, name;
  std::vector<const ImportedLook*> looks;
  size_t on = 0;
};

}  // namespace

void App::ReadCharacterSources() {
  if (character_scan_.valid()) {
    character_rescan_ = true;  // read again after this one
    return;
  }
  const std::filesystem::path exe_dir = exe_dir_;
  const profiles::Store store = store_;
  character_scan_ = std::async(std::launch::async, [exe_dir, store] {
    std::vector<CharacterSource> out;
    const std::vector<profiles::GameInfo> games = store.found ? profiles::Games(store) : std::vector<profiles::GameInfo>{};
    for (const SourceGameInfo& info : SourceGames()) {
      CharacterSource source;
      source.game = info.game;
      // Its recomp, where its launcher last ran: its assets\ beside it (an installation), else a folder above it's
      // (a development build, out\build\<preset>\ in its repository).
      for (const profiles::GameInfo& g : games) {
        if (g.title_id != info.title_id || g.launcher.empty() || !source.found.empty()) continue;
        std::filesystem::path dir = g.launcher.parent_path();
        for (int up = 0; up < 5 && !dir.empty() && source.found.empty(); ++up, dir = dir.parent_path()) {
          std::error_code ec;
          const std::filesystem::path folder = dir / "assets";
          if (std::filesystem::is_directory(folder, ec) && HasGame(*FolderSource(folder), info.game)) {
            source.found = folder;
            source.found_name = g.name;
          }
          if (dir == dir.parent_path()) break;
        }
      }
      const std::filesystem::path definitions =
          DefinitionsPath(ModsFolder(exe_dir) / PackFolderName(info.game), info.game);
      std::error_code ec;
      if (std::filesystem::exists(definitions, ec)) {
        source.imported = true;
        source.looks = ReadImportedLooks(definitions);
        // The pack's three files: the definitions, the archive's index and data.
        for (const auto& entry : std::filesystem::directory_iterator(definitions.parent_path(), ec)) {
          const uint64_t size = entry.file_size(ec);
          if (!ec) source.bytes += size;
        }
      }
      out.push_back(std::move(source));
    }
    return out;
  });
}

void App::BrowseCharacterSource(SourceGame game) {
  // As BrowseModPack: the dialog answers on a thread of its own, PollCharacters takes the file on the UI thread. A
  // game folder is chosen by its default.xex.
  static const SDL_DialogFileFilter kFilters[] = {{"Disc image, default.xex", "iso;xiso;xex"}};
  character_dialog_game_ = game;
  auto* holder = new std::shared_ptr<DialogResult>(character_dialog_);
  SDL_ShowOpenFileDialog(
      [](void* userdata, const char* const* files, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (files && files[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = files[0];
        }
        delete result;
      },
      holder, window_, kFilters, 1, nullptr, false);
}

void App::StartCharacterImport(SourceGame game, const std::filesystem::path& source) {
  if (character_import_) return;  // one at a time
  const SourceGameInfo& info = InfoOf(game);
  auto job = std::make_unique<CharacterImportJob>();
  job->game = game;
  job->source = Utf8(source.wstring());
  job->start = std::chrono::steady_clock::now();
  characters_notice_.clear();
  ImportTexts texts;
  texts.outfit = t_.characters_outfit;
  texts.style = t_.characters_style;
  texts.zombie = t_.characters_zombie;
  const std::filesystem::path wor = GameDataRoot(exe_dir_) / "data" / "pak" / "archive";
  const std::filesystem::path pack = ModsFolder(exe_dir_) / PackFolderName(info.game);
  CharacterImportJob* raw = job.get();
  job->result = std::async(std::launch::async, [raw, game, source, wor, pack, texts] {
    std::error_code ec;
    const auto files = std::filesystem::is_regular_file(source, ec) ? DiscSource(source) : FolderSource(source);
    if (!HasGame(*files, game)) {
      ImportResult r;
      r.error = kNotTheGame;
      return r;
    }
    return ImportCharacters(game, *files, wor, pack, texts,
                            [raw](int done, int total) {
                              raw->done = done;
                              raw->total = total;
                            },
                            &raw->cancel);
  });
  Log("characters: importing %s's from %s", info.name, job->source.c_str());
  character_import_ = std::move(job);
}

void App::RemoveImportedCharacters(SourceGame game) {
  const SourceGameInfo& info = InfoOf(game);
  const std::string folder = PackFolderName(info.game);
  const std::string name = info.name;
  AskConfirm(Formatted(t_.characters_remove_title, name), t_.characters_remove_text, t_.mod_packs_remove,
             [this, folder, name, game] {
               if (!mod_packs_) return;
               for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
                 if (mod_packs_->packs[i].folder != folder) continue;
                 RemoveModPackAt(i);
                 characters_notice_ = Formatted(t_.characters_removed, name);
                 characters_notice_error_ = false;
                 characters_notice_game_ = game;
                 ReadCharacterSources();
                 return;
               }
             });
}

void App::SetLooksOn(const std::vector<std::string>& ids, bool on) {
  std::vector<std::string>& off = settings_.o.imported_off;
  for (const std::string& id : ids) {
    auto it = std::find(off.begin(), off.end(), id);
    if (on && it != off.end()) off.erase(it);
    if (!on && it == off.end()) off.push_back(id);
  }
  characters_notice_.clear();  // the card's line back to the count
  Changed();
}

void App::PollCharacters() {
  if (!game::kCharacterImport || !game::kHasModPacks) {
    return;
  }
  {
    std::optional<std::string> chosen;
    {
      std::lock_guard lock(character_dialog_->mutex);
      chosen.swap(character_dialog_->path);
    }
    if (chosen) {
      // A game folder chosen by its default.xex.
      std::filesystem::path path(Wide(*chosen));
      std::wstring file = path.filename().wstring();
      for (wchar_t& c : file) c = wchar_t(towlower(c));
      if (file == L"default.xex") path = path.parent_path();
      StartCharacterImport(character_dialog_game_, path);
    }
  }
  if (character_scan_.valid() && character_scan_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    character_sources_ = character_scan_.get();
    for (const CharacterSource& s : *character_sources_) {
      Log("characters: %s: %s, %s", InfoOf(s.game).name,
          s.found.empty() ? "no recomp's files found" : ("found in " + Utf8(s.found.wstring())).c_str(),
          s.imported ? (std::to_string(s.looks.size()) + " looks imported").c_str() : "not imported");
    }
    if (character_rescan_) {
      character_rescan_ = false;
      ReadCharacterSources();
    }
  }
  if (character_import_ &&
      character_import_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const ImportResult r = character_import_->result.get();
    const SourceGameInfo& info = InfoOf(character_import_->game);
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - character_import_->start).count();
    for (const std::string& skipped : r.skipped) Log("characters: %s left out: %s", info.name, skipped.c_str());
    characters_notice_error_ = !r.ok;
    characters_notice_game_ = character_import_->game;
    if (r.ok) {
      char time[32];
      std::snprintf(time, sizeof(time), "%.0f", seconds);
      char text[512];
      std::snprintf(text, sizeof(text), t_.characters_done, r.characters, time);
      characters_notice_ = text;
      if (!r.skipped.empty()) {
        std::snprintf(text, sizeof(text), t_.characters_skipped, int(r.skipped.size()));
        characters_notice_ += std::string(" ") + text;
      }
      Log("characters: %s: %d looks imported in %.1f s (%llu bytes), %d with moving hair, %d left out", info.name,
          r.characters, seconds, (unsigned long long)r.bytes, r.with_hair, int(r.skipped.size()));
      character_pack_to_enable_ = PackFolderName(info.game);
    } else if (r.error == "cancelled") {
      characters_notice_ = t_.characters_cancelled;
      characters_notice_error_ = false;
      Log("characters: %s: the import cancelled", info.name);
    } else if (r.error == kNotTheGame) {
      const std::filesystem::path chosen(Wide(character_import_->source));
      characters_notice_ = Formatted(t_.characters_not_game, Utf8(chosen.filename().wstring()));
      Log("characters: %s: %s does not hold its files", info.name, character_import_->source.c_str());
    } else {
      characters_notice_ = Formatted(t_.characters_failed, r.error);
      Log("characters: %s: not imported after %.1f s: %s", info.name, seconds, r.error.c_str());
    }
    character_import_.reset();
    ReadModPacks();
    ReadCharacterSources();
  }
  // A pack just imported: switched on once the Mods folder's reading has it.
  if (!character_pack_to_enable_.empty() && mod_packs_ && !mod_packs_scan_.valid() && !mod_pack_adding_.valid()) {
    for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
      ModPack& pack = mod_packs_->packs[i];
      if (pack.folder != character_pack_to_enable_ || pack.on) continue;
      const bool written = pack.state == ModPack::State::kReady && SetModPackOn(exe_dir_, *mod_packs_, i, true);
      Log("characters: pack %s %s", pack.folder.c_str(), written ? "on" : "not switched on");
    }
    character_pack_to_enable_.clear();
  }
}

void App::CharactersCategory(const ImRect& rect) {
  ImGuiContext& g = *GImGui;
  characters_focus_kind_ = 0;
  if (!character_sources_ && !character_scan_.valid()) ReadCharacterSources();
  if (!mod_packs_read_) ReadModPacks();
  const float x = rect.Min.x;
  const float right = rect.Max.x;
  const float width = rect.GetWidth();
  float y = rect.Min.y + Px(12.0f);
  constexpr Type kTitle{Font::kSemiBold, 17};
  constexpr Type kSmall{Font::kRegular, 14};
  constexpr Type kGroup{Font::kSemiBold, 17};
  constexpr Type kLook{Font::kMedium, 16};
  std::vector<std::array<ImGuiID, 2>> ids;
  ImGuiID first_id = 0;
  const bool importing = character_import_ != nullptr;
  const std::vector<std::string>& off = settings_.o.imported_off;
  auto look_on = [&](const std::string& id) { return std::find(off.begin(), off.end(), id) == off.end(); };

  // What the frame asks for, done after it.
  std::optional<SourceGame> import_found, browse, remove;
  bool cancel = false;
  std::optional<std::pair<size_t, bool>> pack_switch;
  std::vector<std::string> looks_changed;
  bool looks_on = false;

  // Each source game's card.
  for (const SourceGameInfo& info : SourceGames()) {
    const CharacterSource* source = nullptr;
    if (character_sources_) {
      for (const CharacterSource& s : *character_sources_) {
        if (s.game == info.game) source = &s;
      }
    }
    const bool this_importing = importing && character_import_->game == info.game;
    size_t pack_index = SIZE_MAX;
    bool pack_on = false;
    if (mod_packs_) {
      for (size_t i = 0; i < mod_packs_->packs.size(); ++i) {
        if (mod_packs_->packs[i].folder == PackFolderName(info.game)) {
          pack_index = i;
          pack_on = mod_packs_->packs[i].on;
        }
      }
    }
    const bool imported = source && source->imported;
    const bool found = source && !source->found.empty();
    ImGui::PushID(info.id);
    const float card_height =
        Px(20.0f) * 2.0f + LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall) + (this_importing ? Px(12.0f) : 0.0f);
    ImRect card(ImVec2(x, y), ImVec2(right, y + card_height));
    FillRect(card, col::kCard, 14.0f);
    StrokeRect(card, col::kHairline, 14.0f);
    // The controls from the right: the pack's switch (once imported), Delete, Import, Choose…; Cancel while importing.
    float control_x = card.Max.x - Px(20.0f);
    const float center_y = card.Min.y + Px(20.0f) + (LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall)) * 0.5f;
    std::vector<ImGuiID> row;
    const ButtonSpec primary{ButtonKind::kPrimary, Type{Font::kSemiBold, 15}, 40, 16, 10};
    const ButtonSpec ghost{ButtonKind::kGhost, Type{Font::kSemiBold, 15}, 40, 16, 10};
    const ButtonSpec danger{ButtonKind::kDanger, Type{Font::kSemiBold, 15}, 40, 14, 10, Icon::kTrash, 16, 2.0f};
    auto button = [&](const char* id, const ButtonSpec& spec, const char* label, bool enabled) {
      const float w = ButtonWidth(spec, label);
      control_x -= w;
      const bool pressed = Button(id, ImVec2(control_x, center_y - Px(20.0f)), spec, label, enabled);
      if (enabled) row.insert(row.begin(), ImGui::GetItemID());
      control_x -= Px(12.0f);
      return pressed;
    };
    if (this_importing) {
      if (button("##cancel", ghost, t_.cancel, true)) cancel = true;
    } else if (source) {
      if (imported && pack_index != SIZE_MAX) {
        control_x -= Px(52.0f);
        bool value = pack_on;
        if (Toggle("##pack_on", ImVec2(control_x, center_y - Px(15.0f)), &value, !importing)) {
          pack_switch = {pack_index, value};
        }
        row.insert(row.begin(), ImGui::GetItemID());
        control_x -= Px(16.0f);
      }
      if (imported && button("##delete", danger, t_.mod_packs_remove, !importing)) remove = info.game;
      if (found && button("##import", imported ? ghost : primary, imported ? t_.characters_import_again
                                                                            : t_.characters_import,
                          !importing)) {
        import_found = info.game;
      }
      if (button("##choose", found || imported ? ghost : primary, t_.characters_choose, !importing)) {
        browse = info.game;
      }
    }
    if (!row.empty()) {
      ids.push_back({row.front(), row.back()});
      if (!first_id) first_id = row.front();
    }
    // Its icon, its name and its state.
    const float text_x = card.Min.x + Px(20.0f) + Px(22.0f) + Px(14.0f);
    const float text_width = std::max(Px(60.0f), control_x - Px(8.0f) - text_x);
    const float ty = card.Min.y + Px(20.0f);
    if (!source || this_importing) {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      ImVec2 c(card.Min.x + Px(20.0f) + Px(11.0f), ty + (LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall)) * 0.5f);
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(c, Px(8.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.2f));
    } else {
      DrawIcon(Icon::kGuitar, ImVec2(card.Min.x + Px(20.0f), center_y - Px(11.0f)), 22.0f,
               imported && pack_on ? col::kTextMuted : col::kTextDim, 1.9f);
    }
    DrawLabel(kTitle, ImVec2(text_x, ty), col::kText, Ellipsize(kTitle, info.name, text_width));
    std::string sub;
    ImU32 sub_color = col::kTextDim;
    char text[512];
    if (this_importing) {
      std::snprintf(text, sizeof(text), t_.characters_importing, int(character_import_->done),
                    int(character_import_->total));
      sub = text;
      sub_color = col::kTextMuted;
    } else if (!characters_notice_.empty() && characters_notice_game_ == info.game) {
      sub = characters_notice_;
      sub_color = characters_notice_error_ ? col::kError : col::kSuccess;
    } else if (!source) {
      sub = "\xE2\x80\xA6";
    } else if (imported) {
      size_t on = 0;
      for (const ImportedLook& l : source->looks) on += look_on(l.id) ? 1 : 0;
      std::snprintf(text, sizeof(text), t_.characters_imported, int(source->looks.size()), int(on),
                    SizeText(source->bytes, t_.decimal_separator).c_str());
      sub = text;
      if (pack_index != SIZE_MAX && !pack_on) {
        sub = t_.characters_off_in_packs;
        sub_color = col::kGlyphY;
      }
    } else if (found) {
      sub = Formatted(t_.characters_found, source->found_name);
    } else {
      sub = t_.characters_not_found;
    }
    DrawLabel(kSmall, ImVec2(text_x, ty + LineHeight(kTitle) + Px(2.0f)), sub_color, Ellipsize(kSmall, sub, text_width));
    if (this_importing) {
      const float bar_y = ty + LineHeight(kTitle) + Px(2.0f) + LineHeight(kSmall) + Px(8.0f);
      const int total = character_import_->total;
      Progress(ImRect(ImVec2(text_x, bar_y), ImVec2(card.Max.x - Px(20.0f), bar_y + Px(4.0f))),
               total ? float(character_import_->done) / float(total) : 0.0f, col::kChip, col::kAccent);
    }
    ImGui::PopID();
    y = card.Max.y + Px(16.0f);
  }

  // The characters imported: a row each (the DLC page's groups, 56 dp: its chevron, name, how many looks are on and
  // the switch for all of them, mixed while some are), opened to a row for each look (52 dp, 48 in).
  ImRect area(ImVec2(x, y), ImVec2(right + Px(16.0f), rect.Max.y));
  if (character_sources_) {
    std::vector<std::pair<const CharacterSource*, std::vector<CharacterGroup>>> lists;
    for (const CharacterSource& s : *character_sources_) {
      if (!s.imported || s.looks.empty()) continue;
      std::vector<CharacterGroup> groups;
      for (const ImportedLook& l : s.looks) {
        const std::string key = GameKey(InfoOf(s.game)) + "/" + l.group;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const CharacterGroup& gr) { return gr.key == key; });
        if (it == groups.end()) {
          groups.push_back({key, l.group_name.empty() ? l.group : l.group_name, {}, 0});
          it = groups.end() - 1;
        }
        it->looks.push_back(&l);
        it->on += look_on(l.id) ? 1 : 0;
      }
      lists.push_back({&s, std::move(groups)});
    }
    if (!lists.empty()) {
      BeginScroll("##characters", area);
      ImVec2 origin = ImGui::GetCursorScreenPos();
      float row_y = origin.y;
      for (auto& [source, groups] : lists) {
        if (lists.size() > 1) {
          constexpr Type kGameTitle{Font::kDisplayMedium, 18};
          row_y += Px(source == lists.front().first ? 4.0f : 18.0f);
          DrawLabel(kGameTitle, ImVec2(origin.x + Px(16.0f), row_y), col::kTextMuted, InfoOf(source->game).name);
          row_y += LineHeight(kGameTitle) + Px(6.0f);
        }
        for (size_t gi = 0; gi < groups.size(); ++gi) {
          const CharacterGroup& group = groups[gi];
          ImGui::PushID(group.key.c_str());
          const bool open = character_group_open_[group.key];
          ImRect header(ImVec2(origin.x, row_y), ImVec2(origin.x + width, row_y + Px(56.0f)));
          const bool all_on = group.on == group.looks.size();
          const bool mixed = group.on > 0 && !all_on;
          ImGui::SetNextItemAllowOverlap();
          ItemState fold = Item("##fold", header, !importing);
          if (!importing) ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
          if (fold.focused) {
            FocusRow(header, 12.0f);
            characters_focus_kind_ = 1;
          } else {
            if (fold.hovered) FillRect(header, Fade(col::kFocus, 0.03f), 12.0f);
            FillRect(ImRect(ImVec2(header.Min.x, header.Max.y - Snap(Px(1.0f))), header.Max), col::kHairline);
          }
          if (fold.pressed) character_group_open_[group.key] = !open;
          ImVec2 toggle(header.Max.x - Px(16.0f) - Px(52.0f), header.GetCenter().y - Px(15.0f));
          bool group_value = all_on;
          const bool by_switch = Toggle("##all", toggle, &group_value, !importing, mixed, false);
          const bool by_x = fold.focused && !importing && ButtonPressed(PadButton::kX);
          if (by_switch || by_x) {
            looks_on = by_switch ? group_value : !all_on;
            for (const ImportedLook* l : group.looks) looks_changed.push_back(l->id);
          }
          DrawIcon(open ? Icon::kChevronDown : Icon::kChevronRight,
                   ImVec2(header.Min.x + Px(16.0f), header.GetCenter().y - Px(10.0f)), 20.0f, col::kTextMuted, 2.0f);
          char on_text[64];
          std::snprintf(on_text, sizeof(on_text), t_.characters_group_on, int(group.on), int(group.looks.size()));
          const float on_width = MeasureText(kSmall, on_text).x;
          const float on_x = toggle.x - Px(10.0f) - on_width;
          const float name_x = header.Min.x + Px(16.0f) + Px(20.0f) + Px(12.0f);
          DrawLabel(kGroup, ImVec2(name_x, header.Min.y), group.on ? col::kText : col::kTextSoft,
                    Ellipsize(kGroup, group.name, on_x - Px(16.0f) - name_x), header.GetHeight());
          DrawLabel(kSmall, ImVec2(on_x, header.Min.y), col::kTextMuted, on_text, header.GetHeight());
          row_y = header.Max.y;
          if (open) {
            for (size_t li = 0; li < group.looks.size(); ++li) {
              const ImportedLook& look = *group.looks[li];
              const bool on = look_on(look.id);
              ImRect row(ImVec2(origin.x, row_y), ImVec2(origin.x + width, row_y + Px(52.0f)));
              ImGui::PushID(int(li));
              ItemState state = Item("##look", row, !importing);
              if (!importing) ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
              if (state.focused) {
                FocusRow(row, 12.0f);
                characters_focus_kind_ = 2;
              } else {
                if (state.hovered) FillRect(row, Fade(col::kFocus, 0.03f), 12.0f);
                FillRect(ImRect(ImVec2(row.Min.x + Px(48.0f), row.Max.y - Snap(Px(1.0f))), row.Max), col::kHairline);
              }
              const float toggle_x = row.Max.x - Px(16.0f) - Px(52.0f);
              DrawToggle(ImVec2(toggle_x, row.GetCenter().y - Px(15.0f)), on, !importing, false, state.hovered);
              if (state.pressed) {
                looks_changed = {look.id};
                looks_on = !on;
              }
              const float text_x = row.Min.x + Px(48.0f) + Px(12.0f);
              DrawLabel(kLook, ImVec2(text_x, row.Min.y), on ? col::kText : col::kTextSoft,
                        Ellipsize(kLook, look.variant.empty() ? group.name : look.variant,
                                  toggle_x - Px(14.0f) - text_x),
                        row.GetHeight());
              ImGui::PopID();
              row_y = row.Max.y;
            }
          }
          ImGui::PopID();
        }
      }
      ImGui::SetCursorScreenPos(origin);
      ImGui::Dummy(ImVec2(width, row_y - origin.y));
      EndScroll();
    }
  }

  // The controller: up and down through the cards and the rows, left back to the categories (and B), right from a
  // category onto the first card's first control.
  ColumnNav(ids);
  for (size_t r = 0; r < ids.size(); ++r) {
    if (g.NavId == ids[r][0] && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left) {
      RequestFocus(category_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  page_focus_ = first_id;
  settings_row_focus_ = first_id;
  if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id[0] == g.NavId || id[1] == g.NavId; })) {
    back_focus_ = category_focus_;
  }

  if (cancel && character_import_) {
    Log("characters: cancelling the import");
    character_import_->cancel = true;
  } else if (remove) {
    RemoveImportedCharacters(*remove);
  } else if (import_found && character_sources_) {
    for (const CharacterSource& s : *character_sources_) {
      if (s.game == *import_found && !s.found.empty()) StartCharacterImport(s.game, s.found);
    }
  } else if (browse) {
    BrowseCharacterSource(*browse);
  } else if (pack_switch) {
    SwitchModPack(pack_switch->first, pack_switch->second);
  } else if (!looks_changed.empty()) {
    SetLooksOn(looks_changed, looks_on);
  }

  // Y: what an import is, where it reads from, the switches, the player's save.
  if (!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.more_info, t_.group_characters, t_.characters_help,
             {t_.characters_help_sources, t_.characters_help_switches, t_.characters_help_save, t_.characters_note});
  }
}

}  // namespace launcher
