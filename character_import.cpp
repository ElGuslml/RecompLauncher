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
#include "hair_cloth.h"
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

std::string LowerAscii(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

// `text` cut at each `separator`, empty pieces left out.
std::vector<std::string> Split(std::string_view text, char separator) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find(separator, start);
    if (end == std::string_view::npos) end = text.size();
    if (end > start) out.emplace_back(text.substr(start, end - start));
    start = end + 1;
  }
  return out;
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

// WoR's own skeletons the characters are built against: each preset's guitar and drummer skeleton, and the generic
// drummer's bind pose (the sticks' rule).
struct WorRefs {
  struct Reference {
    std::vector<uint8_t> guitar, drummer;
    gh::Skeleton skeleton;
  };
  std::map<std::string, Reference> presets;
  std::map<uint32_t, std::array<double, 3>> male;

  explicit WorRefs(const std::filesystem::path& wor_archives) {
    std::vector<gh::ArchiveReader> archives(2);
    if (!archives[0].Open(wor_archives / "cas_pieces.pak.xen", wor_archives / "cas_pieces.pab.xen") ||
        !archives[1].Open(wor_archives / "cas_globalarchive.pak.xen", wor_archives / "cas_globalarchive.pab.xen")) {
      throw Failure("WoR's cas_pieces / cas_globalarchive not found in " + Utf8(wor_archives));
    }
    for (const WorPreset& p : kPresets) {
      Reference r;
      r.guitar = ArchiveFile(archives, std::string("skeletons\\GH_Rocker_") + p.body + ".ske");
      r.drummer = ArchiveFile(archives, std::string("skeletons\\GH_Drummer_") + p.body + ".ske");
      r.skeleton = gh::ReadSkeleton(r.guitar);
      presets[p.like] = std::move(r);
    }
    male = gh::BindPositions(gh::ReadSkeleton(ArchiveFile(archives, "skeletons\\GH_Drummer_Male.ske")));
  }

  // The preset of the character's sex whose skeleton is closest (the first on a tie, in kPresets' order).
  std::string ClosestLike(const gh::Skeleton& s, bool female) const {
    std::string like;
    double best = INFINITY;
    for (const WorPreset& p : kPresets) {
      if (p.female != female) continue;
      const double d = Distance(s, presets.at(p.like).skeleton);
      if (like.empty() || d < best) {
        like = p.like;
        best = d;
      }
    }
    return like;
  }
};

// A character's WoR guitar and drummer skeletons (WoR's names, parents and instrument bones from its like body's,
// the rest where the character has them) and its drum sticks' offsets by the game's rule: the drummer skeleton's
// bones minus GH_Drummer_Male's, z negated.
struct Skeletons {
  std::vector<uint8_t> guitar, drummer;
  std::array<double, 3> left, right;
};
Skeletons BuildSkeletons(const WorRefs& refs, const std::string& like, const gh::Skeleton& character) {
  const WorRefs::Reference& ref = refs.presets.at(like);
  const std::set<uint32_t> inst = gh::InstrumentBones(ref.guitar, ref.drummer);
  Skeletons out;
  out.guitar = gh::BuildSkeleton(character, ref.guitar, inst);
  out.drummer = gh::BuildSkeleton(character, ref.drummer, inst);
  const auto ours = gh::BindPositions(gh::ReadSkeleton(out.drummer));
  for (int k = 0; k < 3; ++k) {
    const double flip = k == 2 ? -1.0 : 1.0;
    out.left[k] = (ours.at(kStickLeft)[k] - refs.male.at(kStickLeft)[k]) * flip;
    out.right[k] = (ours.at(kStickRight)[k] - refs.male.at(kStickRight)[k]) * flip;
  }
  return out;
}

// The pack's three files: pak\archive\cas_imported_<game>.pak.xen (the index), .pab.xen (written as the files
// come) and .txt (the definitions).
class PackWriter {
 public:
  PackWriter(const std::filesystem::path& out_dir, const std::string& game)
      : dir_(out_dir / "files" / "data" / "pak" / "archive"), stem_("cas_imported_" + game) {
    std::filesystem::create_directories(dir_);
    pab_.open(dir_ / (stem_ + ".pab.xen"), std::ios::binary);
    if (!pab_) throw Failure("cannot write " + Utf8(dir_ / (stem_ + ".pab.xen")));
    archive_ = std::make_unique<gh::ArchiveWriter>(pab_);
  }
  gh::ArchiveWriter& archive() { return *archive_; }
  std::string defs;

  // One block of the definitions: [character] or the instruments' [instrument] / [instrument_preset].
  void Define(const std::vector<std::pair<std::string, std::string>>& fields, const char* section = "character") {
    defs += std::string("[") + section + "]\n";
    for (const auto& [k, v] : fields) defs += k + "=" + v + "\n";
    defs += "\n";
  }

  uint64_t Finish() {
    pab_.close();
    if (!pab_) throw Failure("cannot write " + Utf8(dir_ / (stem_ + ".pab.xen")));
    const std::vector<uint8_t> index = archive_->Index();
    WriteFile(dir_ / (stem_ + ".pak.xen"), std::string_view(reinterpret_cast<const char*>(index.data()), index.size()));
    WriteFile(dir_ / (stem_ + ".txt"), defs);
    return archive_->data_size() + index.size() + defs.size();
  }

 private:
  std::filesystem::path dir_;
  std::string stem_;
  std::ofstream pab_;
  std::unique_ptr<gh::ArchiveWriter> archive_;
};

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
  const WorRefs refs(wor_archives);
  const std::vector<Job> jobs = Gh3Jobs(files);
  if (jobs.empty()) throw Failure("no GH III character found in " + files.Describe());
  PackWriter pack(out_dir, "gh3");
  pack.defs = "# GH III's playable cast, imported by the launcher from " + files.Describe() + "\n\n";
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
    const std::string like =
        job.twin && refs.presets.count(job.twin) ? std::string(job.twin) : refs.ClosestLike(gskel, job.female);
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
      wor_skin = gh::Gh5SkinToWor(
          gh::Gh3SkinToGh5(skin, gskel, refs.presets.at(like).skeleton.names, gh::Key(base)));
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(stem + ": " + e.what());
      continue;
    }
    const std::string mesh = "models\\GH3\\" + job.who + "\\" + base;
    pack.archive().Add(mesh + ".skin", wor_skin);
    pack.archive().Add(mesh + ".tex", tex);
    const auto key = std::make_pair(job.who, job.outfit);
    if (!skeletons_done.count(key)) {
      const Skeletons sk = BuildSkeletons(refs, like, gskel);
      Done d;
      d.rocker = "skeletons\\GH3_Rocker_" + job.who + "_" + std::to_string(job.outfit);
      d.drum = "skeletons\\GH3_Drummer_" + job.who + "_" + std::to_string(job.outfit);
      pack.archive().Add(d.rocker + ".ske", sk.guitar);
      pack.archive().Add(d.drum + ".ske", sk.drummer);
      d.left = sk.left;
      d.right = sk.right;
      d.like = like;
      skeletons_done[key] = d;
    }
    const Done& d = skeletons_done[key];
    const std::string variant =
        texts.outfit + " " + std::to_string(job.outfit) +
        (job.colour == 1 ? "" : " \xC2\xB7 " + texts.style + " " + std::to_string(job.colour));
    const std::string who_lower = LowerAscii(job.who);
    pack.Define({{"id", "GH3_" + base},
                 {"name", job.name + " (GH III, " + variant + ")"},
                 {"mesh", mesh},
                 {"body_skeleton", d.rocker},
                 {"body_skeleton2", d.drum},
                 {"skeleton_id", "gh3_rocker_" + who_lower + "_" + std::to_string(job.outfit)},
                 {"stick_left", Fixed6(d.left)},
                 {"stick_right", Fixed6(d.right)},
                 {"like", d.like},
                 {"game", "gh3"},
                 {"group", who_lower},
                 {"group_name", job.name},
                 {"variant", variant}});
    ++result.characters;
  }
  if (progress) progress(done, int(jobs.size()));
  result.bytes = pack.Finish();
  if (result.characters == 0) throw Failure("no GH III character could be converted");
  return result;
}

// --- World Tour-era casts: GH Metallica's, GH Van Halen's (local_docs/evidence/91_ghm_characters/build_ghm_cast.py) --

// CAS_Full_Body's looks (scripts\create_a_rocker\car_rocker_full_body.qb): the mesh (models\talent\), its skeleton
// (skeletons\, the first entry of each mesh), the character, its name, the look (an outfit, or 0 for the zombie).
struct WtLook {
  const char* mesh;
  const char* skeleton;
  const char* who;
  const char* name;
  int look;
};
constexpr WtLook kGhmLooks[] = {
    {"jameshetfield", "gh_rocker_male_james", "James", "James Hetfield", 1},
    {"jameshetfield_alt", "gh_rocker_male_james_alt", "James", "James Hetfield", 2},
    {"jameshetfield_zomb", "gh_rocker_male_james", "James", "James Hetfield", 0},
    {"kirkhammett", "gh_rocker_male_kirk", "Kirk", "Kirk Hammett", 1},
    {"kirkhammett_alt", "gh_rocker_male_kirk_alt", "Kirk", "Kirk Hammett", 2},
    {"kirkhammett_zomb", "gh_rocker_male_kirk_zomb", "Kirk", "Kirk Hammett", 0},
    {"robtrujillo", "gh_rocker_male_rob", "Rob", "Robert Trujillo", 1},
    {"robtrujillo_alt", "gh_rocker_male_rob_alt", "Rob", "Robert Trujillo", 2},
    {"robtrujillo_zomb", "gh_rocker_male_rob", "Rob", "Robert Trujillo", 0},
    {"larsulrich", "gh_rocker_male_larsulrich", "Lars", "Lars Ulrich", 1},
    {"larsulrich_alt", "gh_rocker_male_larsu_alt", "Lars", "Lars Ulrich", 2},
    {"larsulrich_zomb", "gh_rocker_male_larsulrich", "Lars", "Lars Ulrich", 0},
    {"lemmykilmister", "gh_rocker_male_lemmy", "Lemmy", "Lemmy", 1},
    {"kingdiamond", "gh_rocker_male_kingd", "KingDiamond", "King Diamond", 1},
    {"zachharmon", "gh_rocker_male_zachharmon", "Zach", "Zach Harmon", 1},
    {"zachharmon_alt", "gh_rocker_male_zachharmon", "Zach", "Zach Harmon", 2},
};
// GH Van Halen's: the four with their alternate looks. Left out: the drill looks (their drill's materials,
// D_N_S_4ChkBox / D_3ChkBox_Pass0 / Wibble_D_N_S, have no WoR, GH5 or Band Hero skin to take a template from) and
// Alex's robot (his own mesh and another skeleton).
constexpr WtLook kGhvhLooks[] = {
    {"eddie_van_halen", "gh_rocker_male_eddievh", "Eddie", "Eddie Van Halen", 1},
    {"eddie_van_halen_alt", "gh_rocker_male_eddiealt", "Eddie", "Eddie Van Halen", 2},
    {"alex_van_halen", "gh_rocker_male_alexvh", "Alex", "Alex Van Halen", 1},
    {"alex_van_halen_alt", "gh_rocker_male_alexalt", "Alex", "Alex Van Halen", 2},
    {"wolf_van_halen", "gh_rocker_male_wolfvh", "Wolf", "Wolf Van Halen", 1},
    {"wolf_van_halen_alt", "gh_rocker_male_wolfalt", "Wolf", "Wolf Van Halen", 2},
    {"david_lee_roth", "gh_rocker_male_dlr", "DLR", "David Lee Roth", 1},
    {"david_lee_roth_alt", "gh_rocker_male_dlralt", "DLR", "David Lee Roth", 2},
};
// A World Tour-era game's instrument part (a guitar's or a bass's body, neck, head, pickguard, bridge, knobs or
// pickups, each its own model rigid on Bone_Guitar_Body): its CAS array, its id, its model's path in the game's paks
// (without the extension), its body's inclusions ("array:id,id;...") and its bridge's string properties
// ("guitar_string_start=<global>:<field>=<value>,...|..."), as the definitions write them. And a preset: a whole
// instrument by its parts ("array:id;..."). Names and numbers of the game's own scripts (GHWoRRecomp's
// local_docs/evidence/94_ghvh_instruments/gen_vh_table.py made these); the models come from the player's copy.
struct WtPart {
  const char* array;
  const char* id;
  const char* source;
  const char* include;
  const char* strings;
};
struct WtPreset {
  const char* id;
  const char* instrument;  // "guitar" or "bass"
  const char* name;
  const char* parts;
};
// A song of the game with its band (GH Warriors of Rock's "auto-assign characters to their songs", GHWoRRecomp's
// local_docs/94 section 5): the game's song checksum's name, its title's and artist's localized-string keys (the same
// in the community's export of the songs), its band, the members as the importer's character ids, the vocalist's part
// when the singer plays guitar, the guitarist's instrument preset in that song ("" for the look's own).
struct WtSong {
  const char* song;
  uint32_t title, artist;
  const char* band;
  const char* guitarist;
  const char* bassist;
  const char* drummer;
  const char* vocalist;
  const char* vocalist_part;
  const char* guitarist_instrument;
};
// GH Van Halen's guitars and basses: 9 and 3 (GHWoRRecomp's local_docs/94).
constexpr WtPart kGhvhParts[] = {
    {"CAS_Guitar_Body", "Guitar_Body_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VH1", "CAS_Guitar_Pickguards:GTR_Pickguard_VH1;CAS_Guitar_Pickups:GTR_Pickup_Style_VH1;CAS_Guitar_Knobs:GTR_Knob_Type_VH1;cas_guitar_bridges:GTR_Hardware_VH1;CAS_Guitar_Neck:GTR_Neck_VH1;CAS_Guitar_Head:GTR_Headstock_VH1", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VH2", "models\\CAR_Instruments\\Guitar\\VH\\Guitar_Body_Style_VH2", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VH2;CAS_Guitar_Knobs:GTR_Knob_Type_VH2;cas_guitar_bridges:GTR_Hardware_VH2;CAS_Guitar_Neck:GTR_Neck_VH2;CAS_Guitar_Head:GTR_Headstock_VH2", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VH4", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VH4;CAS_Guitar_Knobs:GTR_Knob_Type_VH4;cas_guitar_bridges:GTR_Hardware_VH4;CAS_Guitar_Neck:GTR_Neck_VH4;CAS_Guitar_Head:GTR_Headstock_VH4", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHShark", "CAS_Guitar_Pickguards:GTR_Pickguard_VHShark;CAS_Guitar_Pickups:GTR_Pickup_Style_VHShark;CAS_Guitar_Knobs:GTR_Knob_Type_VHShark;cas_guitar_bridges:GTR_Hardware_VHShark;CAS_Guitar_Neck:GTR_Neck_VHShark;CAS_Guitar_Head:GTR_Headstock_VHShark", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHFstrat", "CAS_Guitar_Pickguards:GTR_Pickguard_VHFstrat;CAS_Guitar_Pickups:GTR_Pickup_Style_VHFstrat;CAS_Guitar_Knobs:GTR_Knob_Type_VHFstrat;cas_guitar_bridges:GTR_Hardware_VHFstrat;CAS_Guitar_Neck:GTR_Neck_VHFstrat;CAS_Guitar_Head:GTR_Headstock_VHFstrat", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHBWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHBWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHBWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHSWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHSWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHSWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHDLR", "CAS_Guitar_Pickguards:GTR_Pickguard_VHDLR;CAS_Guitar_Pickups:GTR_Pickup_Style_VHDLR;CAS_Guitar_Knobs:GTR_Knob_Type_VHDLR;cas_guitar_bridges:GTR_Hardware_VHDLR;CAS_Guitar_Neck:GTR_Neck_VHDLR;CAS_Guitar_Head:GTR_Headstock_VHDLR", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH1", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH2", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH4", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHShark", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHFstrat", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHWolf", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHDLR", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH1", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH2", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH4", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHShark", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHFstrat", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHBWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHBWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHSWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHSWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHDLR", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VH1", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHFstrat", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHShark", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHDLR", "", ""},
    {"cas_guitar_bridges", "GTR_Hardware_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH1", "", "guitar_string_start=gtr_hardware_vh1_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.0485,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh1_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH2", "", "guitar_string_start=gtr_hardware_vh2_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.0575,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh2_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH4", "", "guitar_string_start=gtr_hardware_vh4_string_start_properties:start_push_out_dist=0.021,start_spacing=0.0105,start_extend_left_dist=0.03,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh4_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHShark", "", "guitar_string_start=gtr_hardware_vhshark_string_start_properties:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.065,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhshark_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHFstrat", "", "guitar_string_start=gtr_hardware_vhfstrat_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.05,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhfstrat_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHWolf", "", "guitar_string_start=gtr_hardware_vhwolf_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.07,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhwolf_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHDLR", "", "guitar_string_start=gtr_hardware_vhdlr_string_start_properties:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.065,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhdlr_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH1", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH2", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH4", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHShark", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHFstrat", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHWolf", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHDLR", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH1", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH2", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH4", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHShark", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHFstrat", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHWolf", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHDLR", "", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHYstripe", "CAS_Bass_Neck:Bass_Neck_VHYStripe;CAS_Bass_Pickguards:Bass_Pickguard_VHYStripe;CAS_Bass_Pickups:Bass_Pickup_VHYStripe;CAS_Bass_Knobs:Bass_Knob_Type_VHYStripe;cas_bass_bridges:Bass_Hardware_VHYStripe;CAS_Bass_Head:Bass_Headstock_VHYStripe", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHRed", "CAS_Bass_Neck:Bass_Neck_VHRed;CAS_Bass_Pickguards:Bass_Pickguard_VHRed;CAS_Bass_Pickups:Bass_Pickup_VHRed;CAS_Bass_Knobs:Bass_Knob_Type_VHRed;cas_bass_bridges:Bass_Hardware_VHRed;CAS_Bass_Head:Bass_Headstock_VHRed", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHBlue", "CAS_Bass_Neck:Bass_Neck_VHBlue;CAS_Bass_Pickguards:Bass_Pickguard_VHBlue;CAS_Bass_Pickups:Bass_Pickup_VHBlue;CAS_Bass_Knobs:Bass_Knob_Type_VHBlue;cas_bass_bridges:Bass_Hardware_VHBlue;CAS_Bass_Head:Bass_Headstock_VHBlue", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHYstripe", "", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHRed", "", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHBlue", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHYstripe", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHRed", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHBlue", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHYstripe", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHRed", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHBlue", "", ""},
    {"cas_bass_bridges", "Bass_Hardware_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Hardware_VHYstripe", "", "bass_string_start=Bass_Hardware_VHYstripe_String_Start:start_push_out_dist=0.05,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"cas_bass_bridges", "Bass_Hardware_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Bridge_VHRed", "", "bass_string_start=Bass_Hardware_VHRed_String_Start:start_push_out_dist=0.05,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"cas_bass_bridges", "Bass_Hardware_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Bridge_VHBlue", "", "bass_string_start=Bass_Hardware_VHBlue_String_Start:start_push_out_dist=0.02,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHYstripe", "", ""},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHRed", "", ""},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHBlue", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHYstripe", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHRed", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHBlue", "", ""},
};
constexpr WtPreset kGhvhPresets[] = {
    {"VH_White_Frankenstrat", "guitar", "White Frankenstrat", "CAS_Guitar_Body:Guitar_Body_VH1;CAS_Guitar_Neck:GTR_Neck_VH1;CAS_Guitar_Head:GTR_Headstock_VH1;CAS_Guitar_Pickguards:GTR_Pickguard_VH1;cas_guitar_bridges:GTR_Hardware_VH1;CAS_Guitar_Knobs:GTR_Knob_Type_VH1;CAS_Guitar_Pickups:GTR_Pickup_Style_VH1"},
    {"VH_BlackAndYellow_Charvel", "guitar", "Black and Yellow Charvel", "CAS_Guitar_Body:Guitar_Body_VH2;CAS_Guitar_Neck:GTR_Neck_VH2;CAS_Guitar_Head:GTR_Headstock_VH2;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VH2;CAS_Guitar_Knobs:GTR_Knob_Type_VH2;CAS_Guitar_Pickups:GTR_Pickup_Style_VH2"},
    {"VH_Danelectro_Star", "guitar", "Danelectro Star", "CAS_Guitar_Body:Guitar_Body_VH4;CAS_Guitar_Neck:GTR_Neck_VH4;CAS_Guitar_Head:GTR_Headstock_VH4;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VH4;CAS_Guitar_Knobs:GTR_Knob_Type_VH4;CAS_Guitar_Pickups:GTR_Pickup_Style_VH4"},
    {"VH_IBanez_Destroyer", "guitar", "Ibanez Destroyer", "CAS_Guitar_Body:Guitar_Body_VHShark;CAS_Guitar_Neck:GTR_Neck_VHShark;CAS_Guitar_Head:GTR_Headstock_VHShark;CAS_Guitar_Pickguards:GTR_Pickguard_VHShark;cas_guitar_bridges:GTR_Hardware_VHShark;CAS_Guitar_Knobs:GTR_Knob_Type_VHShark;CAS_Guitar_Pickups:GTR_Pickup_Style_VHShark"},
    {"VH_Red_Frankenstrat", "guitar", "Red Frankenstrat", "CAS_Guitar_Body:Guitar_Body_VHFstrat;CAS_Guitar_Neck:GTR_Neck_VHFstrat;CAS_Guitar_Head:GTR_Headstock_VHFstrat;CAS_Guitar_Pickguards:GTR_Pickguard_VHFstrat;cas_guitar_bridges:GTR_Hardware_VHFstrat;CAS_Guitar_Knobs:GTR_Knob_Type_VHFstrat;CAS_Guitar_Pickups:GTR_Pickup_Style_VHFstrat"},
    {"VH_White_Wolfgang", "guitar", "White Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_Black_Wolfgang", "guitar", "Black Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHBWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHBWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_Sunburst_Wolfgang", "guitar", "Sunburst Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHSWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHSWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_DLR_Acoustic", "guitar", "DLR Acoustic", "CAS_Guitar_Body:Guitar_Body_VHDLR;CAS_Guitar_Neck:GTR_Neck_VHDLR;CAS_Guitar_Head:GTR_Headstock_VHDLR;CAS_Guitar_Pickguards:GTR_Pickguard_VHDLR;cas_guitar_bridges:GTR_Hardware_VHDLR;CAS_Guitar_Knobs:GTR_Knob_Type_VHDLR;CAS_Guitar_Pickups:GTR_Pickup_Style_VHDLR"},
    {"VH_BlackAndYellow_Bass", "bass", "Black and Yellow Bass", "CAS_Bass_Body:Bass_Body_Style_VHYStripe;CAS_Bass_Neck:Bass_Neck_VHYStripe;CAS_Bass_Head:Bass_Headstock_VHYStripe;CAS_Bass_Pickguards:Bass_Pickguard_VHYStripe;cas_bass_bridges:Bass_Hardware_VHYStripe;CAS_Bass_Knobs:Bass_Knob_Type_VHYStripe;CAS_Bass_Pickups:Bass_Pickup_VHYStripe"},
    {"VH_Blue_Bass", "bass", "Blue Bass", "CAS_Bass_Body:Bass_Body_Style_VHBlue;CAS_Bass_Neck:Bass_Neck_VHBlue;CAS_Bass_Head:Bass_Headstock_VHBlue;CAS_Bass_Pickguards:Bass_Pickguard_VHBlue;cas_bass_bridges:Bass_Hardware_VHBlue;CAS_Bass_Knobs:Bass_Knob_Type_VHBlue;CAS_Bass_Pickups:Bass_Pickup_VHBlue"},
    {"VH_Red_Striped_Bass", "bass", "Red Striped Bass", "CAS_Bass_Body:Bass_Body_Style_VHRed;CAS_Bass_Neck:Bass_Neck_VHRed;CAS_Bass_Head:Bass_Headstock_VHRed;CAS_Bass_Pickguards:Bass_Pickguard_VHRed;cas_bass_bridges:Bass_Hardware_VHRed;CAS_Bass_Knobs:Bass_Knob_Type_VHRed;CAS_Bass_Pickups:Bass_Pickup_VHRed"},
};
constexpr WtSong kGhvhSongs[] = {
    {"ainttalkinboutlove", 0x6FFE6990, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"andthecradlewillrock", 0x78552706, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_IBanez_Destroyer"},
    {"atomicpunk", 0xC0245A89, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"beautifulgirls", 0x4AE75DD1, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Black_Wolfgang"},
    {"cathedral", 0x42ABE1AA, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"dancethenightaway", 0xF11B84A4, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"eruption", 0xDA0A143C, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"everybodywantssome", 0xA4ACDF05, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", ""},
    {"feelyourlovetonight", 0x66A9D874, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", ""},
    {"hangemhigh", 0xE2B717CC, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"hearaboutitlater", 0xE6915EB7, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Danelectro_Star"},
    {"hotforteacher", 0xEB593A63, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"icecreamman", 0x78734DEC, 0x7CD3EB96, "band_vanhalen_dlr_guitar", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "vocals_and_guitar", "VH_White_Frankenstrat"},
    {"imtheone", 0xA30F2180, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"jamiescryin", 0xA7E11AEF, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"jump", 0x3C1CDD4C, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Sunburst_Wolfgang"},
    {"littleguitars", 0x587A2560, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"lossofcontrol", 0xBBEB3260, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"meanstreet", 0x79652F39, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"panama", 0xA64EE7D6, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"prettywoman", 0xDAC06CC0, 0x7CD3EB96, "band_vanhalen_eddie_drill", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"romeodelight", 0x864C8D2D, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Danelectro_Star"},
    {"runningwiththedevil", 0x9E130ACB, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"somebodygetmeadoctor", 0xAC73780A, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"sothisislove", 0xF1DA45E6, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"spanishfly", 0x44BD6209, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_DLR_Acoustic"},
    {"unchained", 0x4EA09AB5, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Black_Wolfgang"},
    {"youreallygotme", 0x1C64C470, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_IBanez_Destroyer"},
};
constexpr const char* kGhvhInstrumentPaks[] = {"DATA/PAK/CAS/cas_guitarpak.pak.xen", "DATA/PAK/CAS/cas_guitarpak_nh.pak.xen",
                                               "DATA/PAK/CAS/cas_basspak.pak.xen", "DATA/PAK/CAS/cas_basspak_nh.pak.xen"};

// A World Tour-era game: its id (SourceGames'), its short name in the characters' names, the prefix of its files and
// ids, its looks, whether its looks get moving hair (hair_cloth.h), its instruments (their parts, presets and paks)
// and the presets its characters play by default. Both keep their characters in the same two archives.
struct WtGame {
  const char* id;
  const char* title;
  const char* prefix;
  std::span<const WtLook> looks;
  bool hair;
  std::span<const WtPart> parts = {};
  std::span<const WtPreset> presets = {};
  std::span<const char* const> instrument_paks = {};
  const char* guitar = nullptr;  // every look's guitar preset
  const char* bass = nullptr;
  std::span<const WtSong> songs = {};
};
constexpr WtGame kGhm{"ghm", "GH Metallica", "GHM", kGhmLooks, true};
constexpr WtGame kGhvh{"ghvh",         "GH Van Halen",       "GHVH",
                       kGhvhLooks,     true,                 kGhvhParts,
                       kGhvhPresets,   kGhvhInstrumentPaks,  "VH_Red_Frankenstrat",
                       "VH_Blue_Bass", kGhvhSongs};
constexpr const char* kWtParts = "DATA/PAK/CAS/cas_full_parts.pak.xen";
constexpr const char* kWtSkeletons = "DATA/COMPRESSED/PAK/global_rag_skel.pak.xen";

// A pak's files by their full path's key (the World Tour-era ones unwrapped).
std::unordered_map<uint32_t, std::vector<uint8_t>> PakFiles(const SourceFiles& files, const char* path) {
  const auto raw = files.Read(path);
  if (!raw) throw Failure(std::string(path) + " not found in " + files.Describe());
  const std::vector<uint8_t> pak = gh::Inflate(*raw);
  std::unordered_map<uint32_t, std::vector<uint8_t>> out;
  for (const gh::PakEntry& e : gh::PakEntries(pak)) {
    out[e.full] = gh::Unwrap(std::span<const uint8_t>(pak).subspan(e.at, e.size));
  }
  return out;
}

// A game's instruments converted (WtInstrumentToGh5 then Gh5SkinToWor; the .tex as it is): the archive's files, the
// definitions' [instrument] and [instrument_preset] sections, the presets whose every part came out.
struct WtInstruments {
  std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
  std::vector<std::vector<std::pair<std::string, std::string>>> parts, presets;
  std::set<std::string> whole;
};

WtInstruments ConvertWtInstruments(const WtGame& game, const SourceFiles& files, ImportResult& result) {
  WtInstruments out;
  if (game.parts.empty()) return out;
  std::unordered_map<uint32_t, std::vector<uint8_t>> paks;
  for (const char* path : game.instrument_paks) {
    if (!files.Exists(path)) {
      result.skipped.push_back(std::string(path) + " not found: no instruments");
      return out;
    }
    for (auto& [key, data] : PakFiles(files, path)) paks.emplace(key, std::move(data));
  }
  std::set<std::string> converted, failed, seen;
  for (const WtPart& part : game.parts) {
    const std::string source = part.source;
    const std::string path =
        std::string("models\\") + game.prefix + "\\Instruments\\" + source.substr(source.find_last_of('\\') + 1);
    if (!seen.count(path)) {
      seen.insert(path);
      auto skin = paks.find(gh::Key(source + ".skin"));
      auto tex = paks.find(gh::Key(source + ".tex"));
      if (skin == paks.end() || tex == paks.end()) {
        result.skipped.push_back(source + ": its skin or texture not found");
        failed.insert(path);
      } else {
        try {
          out.files.emplace_back(path + ".skin", gh::Gh5SkinToWor(gh::WtInstrumentToGh5(skin->second)));
          out.files.emplace_back(path + ".tex", gh::WtInstrumentTex(tex->second));
        } catch (const std::runtime_error& e) {
          result.skipped.push_back(source + ": " + e.what());
          failed.insert(path);
        }
      }
    }
    if (failed.count(path)) continue;
    converted.insert(LowerAscii(part.id));
    std::vector<std::pair<std::string, std::string>> fields = {
        {"array", part.array}, {"id", part.id}, {"mesh", path}, {"game", game.id}};
    for (const std::string& line : Split(part.strings, '|')) {
      const size_t eq = line.find('=');
      if (eq != std::string::npos) fields.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    if (*part.include) fields.emplace_back("include", part.include);
    out.parts.push_back(std::move(fields));
    ++result.instruments;
  }
  for (const WtPreset& preset : game.presets) {
    bool whole = true;
    for (const std::string& p : Split(preset.parts, ';')) {
      const std::string id = p.substr(p.find(':') + 1);
      if (id != "none" && !converted.count(LowerAscii(id))) whole = false;
    }
    if (!whole) {
      result.skipped.push_back(std::string(preset.id) + ": a part missing");
      continue;
    }
    out.whole.insert(preset.id);
    out.presets.push_back({{"id", preset.id},
                           {"instrument", preset.instrument},
                           {"name", std::string(preset.name) + " (" + game.title + ")"},
                           {"parts", preset.parts}});
  }
  return out;
}

ImportResult ImportWt(const WtGame& game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                      const std::filesystem::path& out_dir, const ImportTexts& texts,
                      const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel) {
  ImportResult result;
  const auto parts = PakFiles(files, kWtParts);
  const auto skeletons = PakFiles(files, kWtSkeletons);
  const WorRefs refs(wor_archives);
  PackWriter pack(out_dir, game.id);
  pack.defs = std::string("# ") + game.title + "'s characters, imported by the launcher from " + files.Describe() +
              "\n\n";
  const int total = int(game.looks.size());
  int done = 0;
  const std::string prefix = game.prefix;
  // Its guitars and basses first: a look names its game's guitar and bass only when they came out whole.
  const WtInstruments instruments = ConvertWtInstruments(game, files, result);
  const bool own_guitar = game.guitar && instruments.whole.count(game.guitar);
  const bool own_bass = game.bass && instruments.whole.count(game.bass);
  for (const WtLook& look : game.looks) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, total);
    ++done;
    auto sk = skeletons.find(gh::Key(std::string("skeletons\\") + look.skeleton + ".ske"));
    auto skin = parts.find(gh::Key(std::string("models\\talent\\") + look.mesh + ".skin"));
    auto tex = parts.find(gh::Key(std::string("models\\talent\\") + look.mesh + ".tex"));
    if (sk == skeletons.end() || skin == parts.end() || tex == parts.end()) {
      result.skipped.push_back(std::string(look.mesh) + ": its skin, texture or skeleton not found");
      continue;
    }
    const std::string base = std::string(look.who) + "_" + (look.look ? std::to_string(look.look) : "zomb");
    try {
      const gh::Skeleton skel = gh::ReadSkeleton(sk->second);
      const std::string like = refs.ClosestLike(skel, false);
      const std::vector<uint8_t> gh5_skin = gh::WtSkinToGh5(skin->second, gh::Key(base));
      std::vector<uint8_t> wor_skin = gh::Gh5SkinToWor(gh5_skin);
      const Skeletons built = BuildSkeletons(refs, like, skel);
      // Its hair and clothes: a cloth from its accessory chains; the skin gets a control node a piece only with one
      // (the nodes change no mesh or vertex).
      gh::HairCloth hair;
      if (game.hair) {
        hair = gh::MakeHairCloth(wor_skin, gh::ReadSkeleton(built.guitar));
        if (!hair.clt.empty()) {
          std::vector<uint8_t> nodes;
          for (uint32_t control : hair.controls) {
            const std::vector<uint8_t> node = gh::ClothControlNode(control);
            nodes.insert(nodes.end(), node.begin(), node.end());
          }
          wor_skin = gh::Gh5SkinToWor(gh5_skin, nodes);
        }
      }
      const std::string mesh = "models\\" + prefix + "\\" + look.who + "\\" + base;
      const std::string rocker = "skeletons\\" + prefix + "_Rocker_" + base,
                        drum = "skeletons\\" + prefix + "_Drummer_" + base;
      pack.archive().Add(mesh + ".skin", wor_skin);
      pack.archive().Add(mesh + ".tex", tex->second);
      pack.archive().Add(rocker + ".ske", built.guitar);
      pack.archive().Add(drum + ".ske", built.drummer);
      if (!hair.clt.empty()) pack.archive().Add(mesh + ".clt", hair.clt);
      const std::string variant = look.look ? texts.outfit + " " + std::to_string(look.look) : texts.zombie;
      std::vector<std::pair<std::string, std::string>> fields = {
          {"id", prefix + "_" + base},
          {"name", std::string(look.name) + " (" + game.title + ", " + variant + ")"},
          {"mesh", mesh},
          {"body_skeleton", rocker},
          {"body_skeleton2", drum},
          {"skeleton_id", LowerAscii(prefix) + "_rocker_" + LowerAscii(base)},
          {"stick_left", Fixed6(built.left)},
          {"stick_right", Fixed6(built.right)},
          {"like", like}};
      if (own_guitar) fields.emplace_back("guitar", game.guitar);
      if (own_bass) fields.emplace_back("bass", game.bass);
      if (!hair.clt.empty()) {
        fields.insert(fields.end(), {{"cloth", mesh},
                                     {"cloth_coll_skeleton", gh::kHairCollisionSkeleton},
                                     {"cloth_coll_bones", hair.collision_bones}});
        ++result.with_hair;
      }
      // look: the game's own band in a song (1), its alternate band (2: GH Van Halen's retro looks, GH Metallica's
      // classic ones) or its zombie band, which the game's auto-assignment chooses among (ghwor_band_look_<game>).
      fields.insert(fields.end(), {{"game", game.id},
                                   {"group", LowerAscii(look.who)},
                                   {"group_name", look.name},
                                   {"variant", variant},
                                   {"look", look.look ? std::to_string(look.look) : "zombie"}});
      pack.Define(fields);
      ++result.characters;
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(std::string(look.mesh) + ": " + e.what());
    }
  }
  for (const auto& [path, data] : instruments.files) pack.archive().Add(path, data);
  for (const auto& fields : instruments.parts) pack.Define(fields, "instrument");
  for (const auto& fields : instruments.presets) pack.Define(fields, "instrument_preset");
  // The songs with a band: what the game's auto-assignment gives each part (the members only when imported here).
  for (const WtSong& song : game.songs) {
    char key[16];
    std::vector<std::pair<std::string, std::string>> fields = {{"source_song", song.song}};
    std::snprintf(key, sizeof key, "%08x", song.title);
    fields.emplace_back("title_key", key);
    std::snprintf(key, sizeof key, "%08x", song.artist);
    fields.emplace_back("artist_key", key);
    fields.emplace_back("band", song.band);
    for (const auto& [position, id] : {std::pair{"guitarist", song.guitarist}, std::pair{"bassist", song.bassist},
                                       std::pair{"drummer", song.drummer}, std::pair{"vocalist", song.vocalist}}) {
      fields.emplace_back(position, id);
    }
    if (*song.vocalist_part) fields.emplace_back("vocalist_part", song.vocalist_part);
    if (*song.guitarist_instrument) fields.emplace_back("guitarist_instrument", song.guitarist_instrument);
    pack.Define(fields, "song");
  }
  if (progress) progress(done, total);
  result.bytes = pack.Finish();
  if (result.characters == 0) throw Failure(std::string("no ") + game.title + " character could be converted");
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
    if (line.front() == '[') {   // another section ([instrument], [instrument_preset]): not a look
      in_block = false;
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
  // GH Van Halen's band: off, its looks of the game's own songs, its young (retro) looks, its alternate band.
  static constexpr const char* kGhvhBand[] = {"off", "normal", "alternate"};
  static const std::vector<SourceGameInfo> games = {
      {SourceGame::kGh3, "gh3", "Guitar Hero III: Legends of Rock", 0x415607F7},
      {SourceGame::kGhm, "ghm", "Guitar Hero: Metallica", 0x41560830},
      {SourceGame::kGhvh, "ghvh", "Guitar Hero: Van Halen", 0x4156083D, "imported_band_look_ghvh", kGhvhBand},
  };
  return games;
}

bool HasGame(const SourceFiles& files, SourceGame game) {
  switch (game) {
    case SourceGame::kGh3:
      return files.Exists(kZones) && files.Exists(std::string(kPakDir) + "Axel_1.pak.xen");
    case SourceGame::kGhm:
    case SourceGame::kGhvh:
      return files.Exists(kWtParts) && files.Exists(kWtSkeletons);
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
      case SourceGame::kGhm:
        result = ImportWt(kGhm, files, wor_archives, work, texts, progress, cancel);
        break;
      case SourceGame::kGhvh:
        result = ImportWt(kGhvh, files, wor_archives, work, texts, progress, cancel);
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
