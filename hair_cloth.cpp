// hair_cloth.h. Follows GHWoRRecomp's local_docs/evidence/93_ghm_hair/hair_clt.py (the design and its reasons are
// there and in local_docs/93) and 90_cloth/clt_write.py (the file's layout); character_import_test compares the two.

#include "hair_cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "gh_formats.h"

// The same arithmetic as the prototype's (numpy, no fused multiply-add).
#pragma clang fp contract(off)

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

[[noreturn]] void Fail(const std::string& what) { throw std::runtime_error(what); }

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a read past the skin's end");
  return BE32(b, at);
}
uint16_t H(Span b, size_t at) {
  if (at + 2 > b.size()) Fail("a read past the skin's end");
  return uint16_t(b[at] << 8 | b[at + 1]);
}
size_t Align(size_t x, size_t n) { return (x + n - 1) & ~(n - 1); }

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
V3 operator/(V3 a, double s) { return {a.x / s, a.y / s, a.z / s}; }
double Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double Sq(V3 a) { return a.x * a.x + a.y * a.y + a.z * a.z; }
V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
// A point (w = 1) times a matrix in the games' row-vector convention.
V3 Transform(V3 p, const Mat4& m) {
  return {p.x * m.m[0][0] + p.y * m.m[1][0] + p.z * m.m[2][0] + m.m[3][0],
          p.x * m.m[0][1] + p.y * m.m[1][1] + p.z * m.m[2][1] + m.m[3][1],
          p.x * m.m[0][2] + p.y * m.m[1][2] + p.z * m.m[2][2] + m.m[3][2]};
}

constexpr uint32_t kControlHair = 0x91E6C053;  // Control_Hair
constexpr double kSpacing = 0.025, kPinWithin = 0.03, kBlendReach = 0.10, kBlendFloor = 0.1, kRadius = 0.012;
constexpr double kGravity = -6.0;
constexpr double kDepth = 1.2, kSide = 0.10, kOver = 0.01, kUnder = 0.03, kReach = 0.05;
const char* const kTorso[] = {"Bone_Chest",         "Bone_Collar_L", "Bone_Collar_R", "Bone_Neck",
                              "Bone_Stomach_Upper", "Bone_Bicep_L",  "Bone_Bicep_R"};
const char* const kCollisionBones[] = {"Bone_Head",     "Bone_Neck",    "Bone_Chest",  "Bone_Collar_R",
                                       "Bone_Collar_L", "Bone_Bicep_R", "Bone_Bicep_L"};

// A WoR skin's meshes as its CPU skinning stream holds them (wskin.meshes): per record (0x90) its material key
// (+0x50), vertex count (+0x7C >> 16) and stream C (+0x68): groups of a 16-byte header (n, 4 bone-index bytes, n,
// 0xFACEF000) and n vertices of 32 bytes (float3 position, two u16 weights: the first bone's at +14, the second's at
// +12), the groups' classes (1, 2, 3 bones) from the counts before stream C.
struct SkinMesh {
  uint32_t index = 0, material = 0, vcount = 0;
  std::vector<V3> pos;
  std::vector<std::array<int, 3>> bones;
  std::vector<std::array<double, 3>> weights;
};

std::vector<SkinMesh> ReadMeshes(Span b) {
  const uint32_t mb = W(b, 0x84);
  const size_t s0 = Align(0x80 + size_t(mb), 0x80), base = s0 + 0x20;
  const uint32_t n = W(b, s0 + 0x4C);
  const size_t r0 = s0 + W(b, s0 + 0x80);
  std::vector<SkinMesh> out;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = r0 + 0x90 * size_t(i);
    SkinMesh m;
    m.index = i;
    m.vcount = W(b, r + 0x7C) >> 16;
    m.material = W(b, r + 0x50);
    const size_t c = base + W(b, r + 0x68);
    if (c < 0x10) Fail("a mesh's stream C not understood");
    uint32_t counts[4];
    for (int k = 0; k < 4; ++k) counts[k] = W(b, c - 0x10 + 4 * k);
    std::vector<int> classes;
    for (int k = 1; k <= 3; ++k) classes.insert(classes.end(), counts[k], k);
    size_t p = c;
    uint32_t v = 0;
    for (size_t gi = 0; v < m.vcount; ++gi) {
      const uint32_t cnt = W(b, p);
      if (cnt == 0 || p + 16 + 32 * size_t(cnt) > b.size()) Fail("a mesh's skinning group not understood");
      const int bb[3] = {b[p + 4], b[p + 5], b[p + 6]};
      const int k = gi < classes.size() ? classes[gi] : 3;
      for (uint32_t j = 0; j < cnt; ++j) {
        const size_t a = p + 16 + 32 * size_t(j);
        m.pos.push_back({BEF(b, a), BEF(b, a + 4), BEF(b, a + 8)});
        const double w1 = H(b, a + 12) / 65535.0, w0 = H(b, a + 14) / 65535.0;
        if (k == 1) {
          m.bones.push_back({bb[0], bb[0], bb[0]});
          m.weights.push_back({1.0, 0.0, 0.0});
        } else if (k == 2) {
          m.bones.push_back({bb[0], bb[1], bb[1]});
          m.weights.push_back({w0, 1.0 - w0, 0.0});
        } else {
          m.bones.push_back({bb[0], bb[1], bb[2]});
          m.weights.push_back({w0, w1, 1.0 - (H(b, a + 14) + H(b, a + 12)) / 65535.0});
        }
        ++v;
      }
      p += 16 + 32 * size_t(cnt);
    }
    m.pos.resize(m.vcount);
    m.bones.resize(m.vcount);
    m.weights.resize(m.vcount);
    out.push_back(std::move(m));
  }
  return out;
}

// numpy's percentile (its "linear" method).
double Percentile(std::vector<double> v, double q) {
  std::sort(v.begin(), v.end());
  const double index = q / 100.0 * double(v.size() - 1);
  const size_t lo = size_t(std::floor(index));
  const size_t hi = std::min(lo + 1, v.size() - 1);
  const double t = index - double(lo), a = v[lo], b = v[hi], d = b - a;
  return t >= 0.5 ? b - d * (1.0 - t) : a + d * t;
}

// Indices of `d` by value, ties in order (numpy's stable argsort).
std::vector<size_t> ArgSort(const std::vector<double>& d) {
  std::vector<size_t> o(d.size());
  std::iota(o.begin(), o.end(), size_t(0));
  std::stable_sort(o.begin(), o.end(), [&](size_t a, size_t b) { return d[a] < d[b]; });
  return o;
}

struct HairVertex {
  uint32_t mesh, vertex;
  V3 pos;
  double hair;
  std::vector<std::pair<int, double>> body;  // its bones (an accessory one as the body bone its chain hangs from)
};

struct Box {
  Mat4 m0;
  double half[3];
  int bone;
};

void PutF(Bytes& out, double v) {
  const size_t at = out.size();
  out.resize(at + 4);
  PutBEF(out, at, float(v));
}
void PutU(Bytes& out, uint32_t v) { AppendBE32(out, v); }
void PutH(Bytes& out, uint16_t v) {
  out.push_back(uint8_t(v >> 8));
  out.push_back(uint8_t(v));
}
void PutM(Bytes& out, const Mat4& m) {
  for (int r = 0; r < 4; ++r)
    for (int c = 0; c < 4; ++c) PutF(out, m.m[r][c]);
}

}  // namespace

const char* const kHairCollisionSkeleton = "cloth_coll_data_male";

std::string HairCollisionBones() {
  std::string s = "Control_Hair:";
  for (size_t i = 0; i < std::size(kCollisionBones); ++i) {
    if (i) s += ",";
    s += kCollisionBones[i];
  }
  return s;
}

std::vector<uint8_t> HairControlNode() {
  Bytes n(0x60, 0);
  PutBE32(n, 4, kControlHair);
  PutBE32(n, 8, 0x20);
  PutBE32(n, 0x10, 0xFFFFFFFF);
  PutBE32(n, 0x14, 0xFFFFFFFF);
  return n;
}

HairCloth MakeHairCloth(std::span<const uint8_t> skin, const Skeleton& s) {
  HairCloth result;
  const std::vector<Mat4> worlds = Worlds(s);
  std::unordered_map<uint32_t, int> idx;
  for (int i = 0; i < s.count; ++i) idx.emplace(s.names[i], i);
  const std::set<uint32_t>& acc_names = AccessoryBones();
  std::vector<bool> acc(s.count, false);
  for (int i = 0; i < s.count; ++i) acc[i] = acc_names.count(s.names[i]) != 0;
  auto root = [&](int i) {
    for (int guard = 0; i >= 0 && i < s.count && acc[i] && guard < 200; ++guard) {
      auto it = idx.find(s.parents[i]);
      i = it == idx.end() ? -1 : it->second;
    }
    return i;
  };
  const auto head_it = idx.find(Key("Bone_Head"));
  if (head_it == idx.end()) Fail("the skeleton has no Bone_Head");
  const int head = head_it->second;
  std::vector<bool> hair_acc(s.count, false);
  for (int i = 0; i < s.count; ++i) hair_acc[i] = acc[i] && root(i) == head;
  std::set<int> torso;
  for (const char* n : kTorso) {
    auto it = idx.find(Key(n));
    if (it != idx.end()) torso.insert(it->second);
  }

  const std::vector<SkinMesh> meshes = ReadMeshes(skin);
  std::vector<HairVertex> verts;
  std::vector<V3> skull;
  std::vector<std::pair<int, std::vector<V3>>> body_sets;  // the torso's own vertices by main bone, in first-seen order
  for (const SkinMesh& m : meshes) {
    for (uint32_t v = 0; v < m.vcount; ++v) {
      double a = 0;
      std::vector<std::pair<int, double>> body;
      for (int k = 0; k < 3; ++k) {
        const int b = m.bones[v][k];
        const double w = m.weights[v][k];
        if (w <= 0) continue;
        if (b < s.count && hair_acc[b]) a += w;
        const int bb = b < s.count && acc[b] ? root(b) : b;
        auto it = std::find_if(body.begin(), body.end(), [&](const auto& x) { return x.first == bb; });
        if (it == body.end()) {
          body.emplace_back(bb, w);
        } else {
          it->second += w;
        }
      }
      if (a > 0.05) {
        verts.push_back({m.index, v, m.pos[v], a, body});
      } else if (a == 0) {
        auto hb = std::find_if(body.begin(), body.end(), [&](const auto& x) { return x.first == head; });
        if (hb != body.end() && hb->second > 0.95) {
          skull.push_back(m.pos[v]);
        } else if (!body.empty()) {
          auto main = body.begin();
          for (auto it = body.begin(); it != body.end(); ++it) {
            if (it->second > main->second) main = it;
          }
          if (torso.count(main->first)) {
            auto set = std::find_if(body_sets.begin(), body_sets.end(),
                                    [&](const auto& x) { return x.first == main->first; });
            if (set == body_sets.end()) {
              body_sets.emplace_back(main->first, std::vector<V3>{});
              set = body_sets.end() - 1;
            }
            set->second.push_back(m.pos[v]);
          }
        }
      }
    }
  }
  if (verts.empty()) {
    result.report = "no vertex on the head's accessory chains";
    return result;
  }
  if (skull.size() < 20) {
    result.report = "the head's own vertices not found";
    return result;
  }
  V3 centre;
  for (const V3& p : skull) centre = centre + p;
  centre = centre / double(skull.size());
  std::vector<double> sd;
  for (const V3& p : skull) sd.push_back(std::sqrt(Sq(p - centre)));
  const double head_r = Percentile(sd, 80);
  std::vector<double> scalp(verts.size());
  for (size_t i = 0; i < verts.size(); ++i) scalp[i] = std::max(0.0, std::sqrt(Sq(verts[i].pos - centre)) - head_r);

  // Particles: the vertices thinned to one every kSpacing, the scalp's first (by whole centimetres, then in order).
  std::vector<size_t> order(verts.size());
  std::iota(order.begin(), order.end(), size_t(0));
  std::stable_sort(order.begin(), order.end(),
                   [&](size_t a, size_t b) { return int(scalp[a] * 100) < int(scalp[b] * 100); });
  std::vector<size_t> chosen;
  for (size_t i : order) {
    bool keep = true;
    for (size_t j : chosen) {
      if (Sq(verts[i].pos - verts[j].pos) < kSpacing * kSpacing) {
        keep = false;
        break;
      }
    }
    if (keep) chosen.push_back(i);
  }
  const size_t k = chosen.size();
  if (k > 0xFFFF) Fail("too many hair particles");
  std::vector<V3> Q(k);
  for (size_t i = 0; i < k; ++i) Q[i] = verts[chosen[i]].pos;
  std::vector<bool> pinned(k);
  for (size_t i = 0; i < k; ++i) {
    pinned[i] = scalp[chosen[i]] < kPinWithin && verts[chosen[i]].pos.y > centre.y - 0.05;
  }
  // Edges: neighbours within 1.9 spacings, at most 8 a particle (the nearest).
  std::vector<std::vector<double>> D(k, std::vector<double>(k));
  for (size_t i = 0; i < k; ++i)
    for (size_t j = 0; j < k; ++j) D[i][j] = std::sqrt(Sq(Q[i] - Q[j]));
  std::set<std::pair<size_t, size_t>> edges;
  for (size_t i = 0; i < k; ++i) {
    int taken = 0;
    for (size_t j : ArgSort(D[i])) {
      if (j == i || !(D[i][j] < 1.9 * kSpacing)) continue;
      if (taken++ == 8) break;
      if (!(pinned[i] && pinned[j])) edges.insert({std::min(i, j), std::max(i, j)});
    }
  }
  std::vector<std::vector<size_t>> adj(k);
  for (const auto& [a, b] : edges) {
    adj[a].push_back(b);
    adj[b].push_back(a);
  }
  // Every group joined by edges holds a pin (its particle nearest the scalp pinned otherwise).
  std::vector<bool> seen(k, false);
  for (size_t start = 0; start < k; ++start) {
    if (seen[start]) continue;
    std::vector<size_t> comp;
    std::deque<size_t> dq{start};
    seen[start] = true;
    while (!dq.empty()) {
      const size_t x = dq.front();
      dq.pop_front();
      comp.push_back(x);
      for (size_t y : adj[x]) {
        if (!seen[y]) {
          seen[y] = true;
          dq.push_back(y);
        }
      }
    }
    if (std::none_of(comp.begin(), comp.end(), [&](size_t x) { return bool(pinned[x]); })) {
      size_t best = comp[0];
      for (size_t x : comp) {
        const double a = scalp[chosen[x]], b = scalp[chosen[best]];
        if (a < b || (a == b && x < best)) best = x;
      }
      pinned[best] = true;
    }
  }
  if (std::all_of(pinned.begin(), pinned.end(), [](bool b) { return b; })) {
    result.report = "every particle on the scalp: nothing would move";
    return result;
  }
  // Inverse masses: a ladder from the pins.
  std::vector<int> hops(k, -1);
  std::deque<size_t> dq;
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) {
      hops[i] = 0;
      dq.push_back(i);
    }
  }
  while (!dq.empty()) {
    const size_t x = dq.front();
    dq.pop_front();
    for (size_t y : adj[x]) {
      if (hops[y] < 0) {
        hops[y] = hops[x] + 1;
        dq.push_back(y);
      }
    }
  }
  // The walls: a box a free particle on the body bone of its nearest body vertex (the torso's sets with 20 vertices
  // at least, then the head's).
  std::vector<std::pair<int, std::vector<V3>>> sets;
  for (auto& set : body_sets) {
    if (set.second.size() >= 20) sets.push_back(set);
  }
  sets.emplace_back(head, skull);
  std::vector<Box> boxes;
  std::vector<uint32_t> inbox(k, 0xFFFFFFFF);
  std::vector<std::pair<Mat4, std::vector<V3>>> local(sets.size());  // per set: the bone's inverse, its vertices in it
  std::vector<bool> made(sets.size(), false);
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) continue;
    size_t owner = 0;
    double best = std::numeric_limits<double>::infinity();
    for (size_t si = 0; si < sets.size(); ++si) {
      for (const V3& b : sets[si].second) {
        const double d = Sq(b - Q[i]);
        if (d < best) {
          best = d;
          owner = si;
        }
      }
    }
    const int bone = sets[owner].first;
    if (!made[owner]) {
      local[owner].first = worlds[bone].Inverse();
      for (const V3& b : sets[owner].second) local[owner].second.push_back(Transform(b, local[owner].first));
      made[owner] = true;
    }
    const std::vector<V3>& B = local[owner].second;
    const V3 p = Transform(Q[i], local[owner].first);
    std::vector<double> d(B.size());
    for (size_t j = 0; j < B.size(); ++j) d[j] = Sq(B[j] - p);
    const std::vector<size_t> near10 = ArgSort(d);
    V3 c;
    const size_t m10 = std::min<size_t>(10, B.size());
    for (size_t j = 0; j < m10; ++j) c = c + B[near10[j]];
    c = c / double(m10);
    V3 n = p - c;
    n = n / std::max(std::sqrt(Sq(n)), 1e-9);
    double o = Dot(p, n) - 0.002;
    bool any = false;
    double top = -std::numeric_limits<double>::infinity();
    for (const V3& b : B) {
      const V3 r = b - p;
      const double along = Dot(r, n);
      const V3 lat = r - n * along;
      if (Sq(lat) < kUnder * kUnder && along <= kReach) {
        any = true;
        top = std::max(top, Dot(b, n));
      }
    }
    if (any) o = std::max(o, top + kOver);
    V3 u = Cross(n, std::fabs(n.z) < 0.9 ? V3{0, 0, 1} : V3{1, 0, 0});
    u = u / std::sqrt(Sq(u));
    const V3 w = Cross(u, n);
    const V3 lat_p = p - n * Dot(p, n);
    const V3 centre_box = lat_p + n * (o + kDepth / 2);
    Box box;
    box.m0 = Mat4::Identity();
    const V3 rows[4] = {u, n, w, centre_box};
    for (int r = 0; r < 4; ++r) {
      box.m0.m[r][0] = rows[r].x;
      box.m0.m[r][1] = rows[r].y;
      box.m0.m[r][2] = rows[r].z;
    }
    box.half[0] = kSide;
    box.half[1] = kDepth / 2;
    box.half[2] = kSide;
    box.bone = bone;
    inbox[i] = uint32_t(boxes.size());
    boxes.push_back(box);
  }

  // The file (clt_write.build): its header, then the piece's simulation block and its wrap block.
  Bytes out;
  PutU(out, 1);
  PutU(out, 0);
  PutU(out, 0);
  PutU(out, 0);
  std::vector<size_t> pin_list;
  for (size_t i = 0; i < k; ++i) {
    if (pinned[i]) pin_list.push_back(i);
  }
  const size_t ne = edges.size(), ni = boxes.size();
  const uint32_t o_part = 0x60, o_pin = o_part + 0x60 * uint32_t(k), o_edge = o_pin + 0x30 * uint32_t(pin_list.size());
  const uint32_t o_in = o_edge + 0x10 * uint32_t(ne), o_out = o_in + 0xE0 * uint32_t(ni), size = o_out;
  PutU(out, 8);       // iterations
  PutF(out, 9754.0);  // as WoR's Axel_1 hair (not read by the solver)
  PutF(out, 0.25);
  PutU(out, 0);
  PutU(out, 0);
  for (uint32_t v : {uint32_t(k), o_part, uint32_t(pin_list.size()), o_pin, uint32_t(ne), o_edge, uint32_t(ni), o_in,
                     0u, o_out, size, kControlHair}) {
    PutU(out, v);
  }
  out.resize(out.size() + 12, 0);
  PutF(out, 0.0);
  PutF(out, kGravity);
  PutF(out, 0.0);
  PutF(out, 1.0);
  for (size_t i = 0; i < k; ++i) {
    for (int r = 0; r < 2; ++r) {
      PutF(out, Q[i].x);
      PutF(out, Q[i].y);
      PutF(out, Q[i].z);
      PutF(out, 1.0);
    }
    for (int r = 0; r < 3; ++r) {
      PutF(out, 0.0);
      PutF(out, 0.0);
      PutF(out, 0.0);
      PutF(out, 1.0);
    }
    PutF(out, pinned[i] ? 0.0 : hops[i] == 1 ? 0.1 : hops[i] == 2 ? 0.3 : 1.0);
    PutF(out, pinned[i] ? 0.0 : kRadius);
    PutU(out, inbox[i]);
    PutU(out, 0xFFFFFFFF);
  }
  for (size_t i : pin_list) {
    const HairVertex& hv = verts[chosen[i]];
    std::vector<std::pair<int, double>> body = hv.body;
    std::stable_sort(body.begin(), body.end(), [](const auto& a, const auto& b) { return -a.second < -b.second; });
    if (body.size() > 3) body.resize(3);
    double tot = 0;
    for (const auto& x : body) tot += x.second;
    PutF(out, Q[i].x);
    PutF(out, Q[i].y);
    PutF(out, Q[i].z);
    PutF(out, 1.0);
    PutU(out, uint32_t(i));
    for (size_t j = 0; j < 3; ++j) PutF(out, j < body.size() ? body[j].second / tot : 0.0);
    for (size_t j = 0; j < 3; ++j) PutH(out, uint16_t(j < body.size() ? body[j].first : 0));
    out.resize(out.size() + 10, 0);
  }
  for (const auto& [a, b] : edges) {
    PutU(out, uint32_t(a));
    PutU(out, uint32_t(b));
    PutF(out, D[a][b]);
    PutU(out, 0xFEFEFEFE);
  }
  for (const Box& b : boxes) {
    const Mat4 inv = b.m0.Inverse();
    PutM(out, b.m0);
    PutM(out, b.m0);
    PutM(out, inv);
    PutF(out, b.half[0]);
    PutF(out, b.half[1]);
    PutF(out, b.half[2]);
    PutF(out, 1.0);
    PutU(out, uint32_t(b.bone));
    out.resize(out.size() + 12, 0);
  }
  if (out.size() - 0x10 != size) Fail("the cloth's simulation block came out the wrong size");
  // The wrap: each hair vertex on its 3 nearest particles.
  std::vector<std::vector<size_t>> by_mesh(meshes.size());
  for (size_t vi = 0; vi < verts.size(); ++vi) by_mesh[verts[vi].mesh].push_back(vi);
  const uint32_t recs_at = 0x20 + 0x10 * uint32_t(meshes.size());
  Bytes table, body;
  size_t records = 0;
  for (const SkinMesh& m : meshes) {
    const std::vector<size_t>& list = by_mesh[m.index];
    PutU(table, recs_at + uint32_t(body.size()));
    PutU(table, uint32_t(list.size()));
    PutU(table, m.material);
    PutU(table, 0xFFFFFFFF);
    for (size_t vi : list) {
      const HairVertex& hv = verts[vi];
      std::vector<double> d(k);
      for (size_t j = 0; j < k; ++j) d[j] = std::sqrt(Sq(Q[j] - hv.pos));
      std::vector<size_t> near = ArgSort(d);
      near.resize(std::min<size_t>(3, k));
      std::vector<double> w;
      for (size_t j : near) w.push_back(1.0 / ((d[j] + 1e-3) * (d[j] + 1e-3)));
      double sum = 0;
      for (double x : w) sum += x;
      for (double& x : w) x /= sum;
      while (near.size() < 3) {
        near.push_back(near[0]);
        w.push_back(0.0);
      }
      V3 mix;
      for (size_t j = 0; j < 3; ++j) mix = mix + Q[near[j]] * w[j];
      const V3 off = hv.pos - mix;
      const double b = std::clamp(1.0 - scalp[vi] / kBlendReach, kBlendFloor, 1.0);
      PutF(body, off.x);
      PutF(body, off.y);
      PutF(body, off.z);
      PutF(body, 1.0);
      PutF(body, b);
      PutF(body, b);
      PutF(body, b);
      PutF(body, 1.0);
      PutH(body, uint16_t(hv.vertex));
      for (size_t j = 0; j < 3; ++j) PutH(body, uint16_t(near[j]));
      for (size_t j = 0; j < 3; ++j) PutF(body, w[j]);
      PutF(body, off.x);
      PutF(body, off.y);
      PutF(body, off.z);
      ++records;
    }
  }
  const uint32_t wsize = recs_at + uint32_t(body.size());
  for (uint32_t v : {0x20u, uint32_t(meshes.size()), 0xFFFFFFFFu, 0u, 0u, wsize, 0u, 0xDEADDEADu}) PutU(out, v);
  out.insert(out.end(), table.begin(), table.end());
  out.insert(out.end(), body.begin(), body.end());
  result.clt = std::move(out);
  result.report = std::to_string(verts.size()) + " hair vertices, " + std::to_string(k) + " particles (" +
                  std::to_string(pin_list.size()) + " pinned), " + std::to_string(ne) + " edges, " +
                  std::to_string(ni) + " walls, " + std::to_string(records) + " wrapped";
  return result;
}

}  // namespace gh
