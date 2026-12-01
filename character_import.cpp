// character_import.h. GH III's cast follows GHWoRRecomp's local_docs/evidence/87_gh3_characters/build_gh3_cast.py
// (its prototype, checked in the game); character_import_test compares the two packs file by file.

#include "character_import.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>
#include <unordered_map>

#include "gh_formats.h"
#include "gh_models.h"
#include "iso.h"

namespace launcher {
namespace {

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(uint8_t(c)));
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

std::string Utf8(const std::filesystem::path& p) {
  const std::u8string u = p.u8string();
  return std::string(u.begin(), u.end());
}

// --- sources ----------------------------------------------------------------------------------------------------------

class Folder : public SourceFiles {
 public:
  explicit Folder(const std::filesystem::path& root) : root_(root) {
    // The game's DATA folder: at the root, or in an installed recomp's assets\.
    std::error_code ec;
    for (const std::filesystem::path& top : {root, root / "assets"}) {
      for (const auto& e : std::filesystem::directory_iterator(top, ec)) {
        if (e.is_directory(ec) && Lower(Utf8(e.path().filename())) == "data") data_ = e.path();
      }
      if (!data_.empty()) break;
    }
    if (data_.empty()) return;
    for (auto it = std::filesystem::recursive_directory_iterator(data_, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (it->is_regular_file(ec)) {
        files_["data/" + Lower(Utf8(std::filesystem::relative(it->path(), data_, ec)))] = it->path();
      }
    }
  }
  bool Exists(std::string_view path) const override { return files_.count(Lower(path)) != 0; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    auto it = files_.find(Lower(path));
    if (it == files_.end()) return std::nullopt;
    std::ifstream f(it->second, std::ios::binary);
    if (!f) return std::nullopt;
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  std::string Describe() const override { return Utf8(root_); }

 private:
  std::filesystem::path root_, data_;
  std::unordered_map<std::string, std::filesystem::path> files_;
};

class Disc : public SourceFiles {
 public:
  explicit Disc(const std::filesystem::path& image) : path_(image) {
    if (iso::Read(image, image_) != iso::Status::kOk) return;
    for (size_t i = 0; i < image_.files.size(); ++i) files_[Lower(image_.files[i].path)] = i;
  }
  bool Exists(std::string_view path) const override { return files_.count(Lower(path)) != 0; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    auto it = files_.find(Lower(path));
    std::vector<uint8_t> out;
    if (it == files_.end() || !iso::ReadFile(path_, image_.files[it->second], out)) return std::nullopt;
    return out;
  }
  std::string Describe() const override { return Utf8(path_); }

 private:
  std::filesystem::path path_;
  iso::Image image_;
  std::unordered_map<std::string, size_t> files_;
};

// --- GH III's cast (build_gh3_cast.py) --------------------------------------------------------------------------------

// WoR's presets a character can take its base ("like") from: its profile and its guitar / drummer skeletons' body
// (cas_pieces). The base gives the animation set (male / female), so only presets of the character's sex qualify; and
// only those every player has: a clone of an unlockable one stays out of the rocker list until that one is unlocked
// (GH3's Izzy, Slash, Morello and Ripper on Izzy's base were not listed, 2026-11-30).
struct WorPreset {
  const char* like;
  const char* body;
  bool female;
};
constexpr WorPreset kPresets[] = {
    {"GH_Rocker_Axel", "Axel_1", false},          {"GH_Rocker_Echo_Tesla", "2009_1", true},
    {"GH_Rocker_Austin_Tejas", "NewMale_1", false}, {"GH_Rocker_Casey", "Casey_1", true},
    {"GH_Rocker_Judy", "Judy_1", true},           {"GH_Rocker_Pandora", "Pandora_1", true},
    {"GH_Rocker_Lars", "Lars_1", false},          {"GH_Rocker_Johnny", "Johnny_1", false},
};

// GH III's playable characters: their paks' stem, their name, the twin in WoR when there is one.
struct Gh3Character {
  const char* who;
  const char* name;
  const char* twin;
  bool female;
};
constexpr Gh3Character kCast[] = {
    {"Axel", "Axel Steel", "GH_Rocker_Axel", false},
    {"Casey", "Casey Lynch", "GH_Rocker_Casey", true},
    {"Izzy", "Izzy Sparks", "GH_Rocker_Izzy", false},
    {"Johnny", "Johnny Napalm", "GH_Rocker_Johnny", false},
    {"Judy", "Judy Nails", "GH_Rocker_Judy", true},
    {"Lars", "Lars \xC3\x9Cmla\xC3\xBCt", "GH_Rocker_Lars", false},
    {"Midori", "Midori", nullptr, true},
    {"Xavier", "Xavier Stone", nullptr, false},
};
// The guests: their pak, character id, name, outfit and GH III skeleton.
struct Gh3Guest {
  const char* pak;
  const char* who;
  const char* name;
  int outfit;
  const char* skeleton;
};
constexpr Gh3Guest kGuests[] = {
    {"Slash_1", "Slash", "Slash", 1, "GH3_Guitarist_Slash"},
    {"Morello_1", "Morello", "Tom Morello", 1, "GH3_Guitarist_Morello"},
    {"RockGod_1", "RockGod", "God of Rock", 1, "GH3_Guitarist_RockGod"},
    {"Ripper_1", "Ripper", "Grim Ripper", 1, "GH3_Guitarist_Ripper"},
    {"Satan", "Lou", "Lou", 1, "GH3_Guitarist_Satan"},
    {"Satan_2", "Lou", "Lou", 2, "GH3_Guitarist_Satan"},
};
// Johnny's outfit 1 waits for its two templates (DD4D7730, D7C965AE) to be mapped.
const std::set<std::string> kSkip = {"johnny_1", "johnny_1_color2", "johnny_1_color3", "johnny_1_color4"};

// The drum sticks' bones: Bone_Guitar_Body (left), Bone_Guitar_Fret_Pos (right).
constexpr uint32_t kStickLeft = 0x3BB7EE74, kStickRight = 0x00D7DF90;

constexpr const char* kPakDir = "DATA/COMPRESSED/PAK/";
constexpr const char* kZones = "DATA/COMPRESSED/ZONES/global.pak.xen";

struct Job {
  std::string pak;  // its path in the source
  std::string who, name, skeleton;
  const char* twin;
  bool female;
  int outfit, colour;
};

std::vector<Job> Gh3Jobs(const SourceFiles& files) {
  std::vector<Job> jobs;
  for (const Gh3Character& c : kCast) {
    for (int outfit = 1; outfit <= 2; ++outfit) {
      const std::string skeleton =
          std::string("GH3_Guitarist_") + c.who + (outfit == 1 ? "" : "_2");
      for (int colour = 1; colour <= 4; ++colour) {
        const std::string stem =
            std::string(c.who) + "_" + std::to_string(outfit) + (colour == 1 ? "" : "_color" + std::to_string(colour));
        if (kSkip.count(Lower(stem))) continue;
        const std::string pak = kPakDir + stem + ".pak.xen";
        if (files.Exists(pak)) jobs.push_back({pak, c.who, c.name, skeleton, c.twin, c.female, outfit, colour});
      }
    }
  }
  for (const Gh3Guest& g : kGuests) {
    const std::string pak = std::string(kPakDir) + g.pak + ".pak.xen";
    if (files.Exists(pak)) jobs.push_back({pak, g.who, g.name, g.skeleton, nullptr, false, g.outfit, 1});
  }
  return jobs;
}

// A character pak's skin (the last) and texture dictionary (the largest).
void SkinAndTex(const std::vector<uint8_t>& pak, std::vector<uint8_t>& skin, std::vector<uint8_t>& tex) {
  const uint32_t kSkin = gh::Key(".skin"), kTex = gh::Key(".tex");
  for (const gh::PakEntry& e : gh::PakEntries(pak)) {
    if (e.kind == kSkin) skin.assign(pak.begin() + e.at, pak.begin() + e.at + e.size);
    if (e.kind == kTex && e.size > tex.size()) tex.assign(pak.begin() + e.at, pak.begin() + e.at + e.size);
  }
}

double Distance(const gh::Skeleton& a, const gh::Skeleton& b) {
  const auto pa = gh::BindPositions(a), pb = gh::BindPositions(b);
  double sum = 0;
  int n = 0;
  for (uint32_t name : a.names) {
    auto ia = pa.find(name), ib = pb.find(name);
    if (ib == pb.end()) continue;
    double d = 0;
    for (int k = 0; k < 3; ++k) d += (ia->second[k] - ib->second[k]) * (ia->second[k] - ib->second[k]);
    sum += d;
    ++n;
  }
  return n ? sum / n : INFINITY;
}

std::string Fixed6(const std::array<double, 3>& v) {
  char s[96];
  std::snprintf(s, sizeof s, "%.6f,%.6f,%.6f", v[0], v[1], v[2]);
  return s;
}

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::vector<uint8_t> ArchiveFile(const std::vector<gh::ArchiveReader>& archives, const std::string& path) {
  for (const gh::ArchiveReader& a : archives) {
    if (auto data = a.Read(path)) return *data;
  }
  throw Failure("WoR's " + path + " not found in its archives");
}

void WriteFile(const std::filesystem::path& path, std::string_view text) {
  std::ofstream f(path, std::ios::binary);
  f.write(text.data(), std::streamsize(text.size()));
  if (!f) throw Failure("cannot write " + Utf8(path));
}

ImportResult ImportGh3(const SourceFiles& files, const std::filesystem::path& wor_archives,
                       const std::filesystem::path& out_dir, const ImportTexts& texts,
                       const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel) {
  ImportResult result;
  // GH III's skeletons (zones\global), by their name's key.
  const auto zones = files.Read(kZones);
  if (!zones) throw Failure("GH III's DATA/COMPRESSED/ZONES/global.pak.xen not found");
  std::vector<uint8_t> global = gh::Inflate(*zones);
  if (const auto pab = files.Read("DATA/COMPRESSED/ZONES/global.pab.xen")) {
    const std::vector<uint8_t> more = gh::Inflate(*pab);
    global.insert(global.end(), more.begin(), more.end());
  }
  std::unordered_map<uint32_t, std::vector<uint8_t>> gh3_skeletons;
  const uint32_t kSke = gh::Key(".ske");
  for (const gh::PakEntry& e : gh::PakEntries(global)) {
    if (e.kind == kSke && e.size >= 0x30) {
      gh3_skeletons[e.name].assign(global.begin() + e.at, global.begin() + e.at + e.size);
    }
  }
  // WoR's own: the presets' guitar and drummer skeletons, the generic drummer's (the sticks' rule).
  std::vector<gh::ArchiveReader> archives(2);
  if (!archives[0].Open(wor_archives / "cas_pieces.pak.xen", wor_archives / "cas_pieces.pab.xen") ||
      !archives[1].Open(wor_archives / "cas_globalarchive.pak.xen", wor_archives / "cas_globalarchive.pab.xen")) {
    throw Failure("WoR's cas_pieces / cas_globalarchive not found in " + Utf8(wor_archives));
  }
  struct Reference {
    std::vector<uint8_t> guitar, drummer;
    gh::Skeleton skeleton;
  };
  std::map<std::string, Reference> refs;
  for (const WorPreset& p : kPresets) {
    Reference r;
    r.guitar = ArchiveFile(archives, std::string("skeletons\\GH_Rocker_") + p.body + ".ske");
    r.drummer = ArchiveFile(archives, std::string("skeletons\\GH_Drummer_") + p.body + ".ske");
    r.skeleton = gh::ReadSkeleton(r.guitar);
    refs[p.like] = std::move(r);
  }
  const auto male = gh::BindPositions(gh::ReadSkeleton(ArchiveFile(archives, "skeletons\\GH_Drummer_Male.ske")));

  const std::vector<Job> jobs = Gh3Jobs(files);
  if (jobs.empty()) throw Failure("no GH III character found in " + files.Describe());
  const std::filesystem::path archive_dir = out_dir / "files" / "data" / "pak" / "archive";
  std::filesystem::create_directories(archive_dir);
  std::ofstream pab(archive_dir / "cas_imported_gh3.pab.xen", std::ios::binary);
  if (!pab) throw Failure("cannot write " + Utf8(archive_dir / "cas_imported_gh3.pab.xen"));
  gh::ArchiveWriter archive(pab);
  std::string defs = "# GH III's playable cast, imported by the launcher from " + files.Describe() + "\n\n";
  struct Done {
    std::string rocker, drum, like;
    std::array<double, 3> left, right;
  };
  std::map<std::pair<std::string, int>, Done> skeletons_done;
  int done = 0;
  for (const Job& job : jobs) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, int(jobs.size()));
    ++done;
    const std::string stem = std::filesystem::path(job.pak).filename().string();
    auto gsk = gh3_skeletons.find(gh::Key(job.skeleton));
    if (gsk == gh3_skeletons.end()) {
      result.skipped.push_back(stem + ": no GH III skeleton " + job.skeleton);
      continue;
    }
    const gh::Skeleton gskel = gh::ReadSkeleton(gsk->second);
    std::string like;
    if (job.twin && refs.count(job.twin)) {
      like = job.twin;
    } else {
      double best = INFINITY;
      for (const WorPreset& p : kPresets) {
        if (p.female != job.female) continue;
        const double d = Distance(gskel, refs[p.like].skeleton);
        if (like.empty() || d < best) {
          like = p.like;
          best = d;
        }
      }
    }
    const Reference& ref = refs[like];
    const std::string base = job.who + "_" + std::to_string(job.outfit) +
                             (job.colour == 1 ? "" : "_c" + std::to_string(job.colour));
    const auto pak = files.Read(job.pak);
    std::vector<uint8_t> skin, tex;
    if (pak) SkinAndTex(gh::Inflate(*pak), skin, tex);
    if (skin.empty() || tex.empty()) {
      result.skipped.push_back(stem + ": no skin or texture in its pak");
      continue;
    }
    std::vector<uint8_t> wor_skin;
    try {
      wor_skin = gh::Gh5SkinToWor(gh::Gh3SkinToGh5(skin, gskel, ref.skeleton.names, gh::Key(base)));
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(stem + ": " + e.what());
      continue;
    }
    const std::string mesh = "models\\GH3\\" + job.who + "\\" + base;
    archive.Add(mesh + ".skin", wor_skin);
    archive.Add(mesh + ".tex", tex);
    const auto key = std::make_pair(job.who, job.outfit);
    if (!skeletons_done.count(key)) {
      const std::set<uint32_t> inst = gh::InstrumentBones(ref.guitar, ref.drummer);
      const std::vector<uint8_t> guitar = gh::BuildSkeleton(gskel, ref.guitar, inst);
      const std::vector<uint8_t> drummer = gh::BuildSkeleton(gskel, ref.drummer, inst);
      Done d;
      d.rocker = "skeletons\\GH3_Rocker_" + job.who + "_" + std::to_string(job.outfit);
      d.drum = "skeletons\\GH3_Drummer_" + job.who + "_" + std::to_string(job.outfit);
      archive.Add(d.rocker + ".ske", guitar);
      archive.Add(d.drum + ".ske", drummer);
      // The sticks' offsets by the game's rule: the drummer skeleton's bones minus GH_Drummer_Male's, z negated.
      const auto ours = gh::BindPositions(gh::ReadSkeleton(drummer));
      for (int k = 0; k < 3; ++k) {
        const double flip = k == 2 ? -1.0 : 1.0;
        d.left[k] = (ours.at(kStickLeft)[k] - male.at(kStickLeft)[k]) * flip;
        d.right[k] = (ours.at(kStickRight)[k] - male.at(kStickRight)[k]) * flip;
      }
      d.like = like;
      skeletons_done[key] = d;
    }
    const Done& d = skeletons_done[key];
    const std::string variant =
        texts.outfit + " " + std::to_string(job.outfit) +
        (job.colour == 1 ? "" : " \xC2\xB7 " + texts.style + " " + std::to_string(job.colour));
    std::string who_lower = job.who;
    for (char& c : who_lower) c = char(std::tolower(uint8_t(c)));
    defs += "[character]\n";
    defs += "id=GH3_" + base + "\n";
    defs += "name=" + job.name + " (GH III, " + variant + ")\n";
    defs += "mesh=" + mesh + "\n";
    defs += "body_skeleton=" + d.rocker + "\n";
    defs += "body_skeleton2=" + d.drum + "\n";
    defs += "skeleton_id=gh3_rocker_" + who_lower + "_" + std::to_string(job.outfit) + "\n";
    defs += "stick_left=" + Fixed6(d.left) + "\n";
    defs += "stick_right=" + Fixed6(d.right) + "\n";
    defs += "like=" + d.like + "\n";
    defs += "game=gh3\ngroup=" + who_lower + "\ngroup_name=" + job.name + "\nvariant=" + variant + "\n\n";
    ++result.characters;
  }
  if (progress) progress(done, int(jobs.size()));
  pab.close();
  if (!pab) throw Failure("cannot write " + Utf8(archive_dir / "cas_imported_gh3.pab.xen"));
  const std::vector<uint8_t> index = archive.Index();
  WriteFile(archive_dir / "cas_imported_gh3.pak.xen",
            std::string_view(reinterpret_cast<const char*>(index.data()), index.size()));
  WriteFile(archive_dir / "cas_imported_gh3.txt", defs);
  result.bytes = archive.data_size() + index.size() + defs.size();
  if (result.characters == 0) throw Failure("no GH III character could be converted");
  return result;
}

}  // namespace

std::unique_ptr<SourceFiles> FolderSource(const std::filesystem::path& root) { return std::make_unique<Folder>(root); }

std::string PackFolderName(SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) return std::string("imported-") + g.id;
  }
  return "imported";
}

std::filesystem::path DefinitionsPath(const std::filesystem::path& pack_dir, SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) {
      return pack_dir / "files" / "data" / "pak" / "archive" / (std::string("cas_imported_") + g.id + ".txt");
    }
  }
  return {};
}

std::vector<ImportedLook> ReadImportedLooks(const std::filesystem::path& definitions) {
  std::vector<ImportedLook> out;
  std::ifstream f(definitions, std::ios::binary);
  std::string line;
  bool in_block = false;
  while (std::getline(f, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    if (line == "[character]") {
      out.emplace_back();
      in_block = true;
      continue;
    }
    const size_t eq = line.find('=');
    if (!in_block || eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    ImportedLook& look = out.back();
    if (key == "id") look.id = value;
    if (key == "group") look.group = value;
    if (key == "group_name") look.group_name = value;
    if (key == "variant") look.variant = value;
  }
  std::erase_if(out, [](const ImportedLook& l) { return l.id.empty(); });
  return out;
}
std::unique_ptr<SourceFiles> DiscSource(const std::filesystem::path& image) { return std::make_unique<Disc>(image); }

const std::vector<SourceGameInfo>& SourceGames() {
  static const std::vector<SourceGameInfo> games = {
      {SourceGame::kGh3, "gh3", "Guitar Hero III: Legends of Rock", 0x415607F7},
  };
  return games;
}

bool HasGame(const SourceFiles& files, SourceGame game) {
  switch (game) {
    case SourceGame::kGh3:
      return files.Exists(kZones) && files.Exists(std::string(kPakDir) + "Axel_1.pak.xen");
  }
  return false;
}

ImportResult ImportCharacters(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                              const std::filesystem::path& pack_dir, const ImportTexts& texts,
                              const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel) {
  ImportResult result;
  const SourceGameInfo* info = nullptr;
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) info = &g;
  }
  if (!info) {
    result.error = "not a source game";
    return result;
  }
  // Written beside the pack, then put in its place once whole.
  const std::filesystem::path parent = pack_dir.parent_path();
  const std::filesystem::path work = parent / (".importing " + Utf8(pack_dir.filename()));
  std::error_code ec;
  std::filesystem::remove_all(work, ec);
  try {
    std::filesystem::create_directories(work);
    switch (game) {
      case SourceGame::kGh3:
        result = ImportGh3(files, wor_archives, work, texts, progress, cancel);
        break;
    }
    const std::string toml =
        std::string("format = 1\nid = \"imported-") + info->id + "\"\nname = \"" + info->name +
        ": characters\"\nversion = \"1\"\nauthor = \"RecompLauncher\"\n"
        "description = \"Characters imported from the player's own copy of " + info->name +
        ".\"\ntitle_id = \"41560883\"\n";
    WriteFile(work / "mod.toml", toml);
    // The old pack out of the way first (renamed, as mod_packs.cpp removes one), then the new one in its place.
    if (std::filesystem::exists(pack_dir)) {
      const std::filesystem::path old = parent / (".removing " + Utf8(pack_dir.filename()));
      std::filesystem::remove_all(old, ec);
      std::filesystem::rename(pack_dir, old);
      std::filesystem::remove_all(old, ec);
    }
    std::filesystem::rename(work, pack_dir);
    result.ok = true;
  } catch (const std::exception& e) {
    result.ok = false;
    result.error = e.what();
    std::filesystem::remove_all(work, ec);
  }
  return result;
}

}  // namespace launcher
