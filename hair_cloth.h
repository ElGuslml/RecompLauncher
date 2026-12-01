// An imported character's moving hair: a Warriors of Rock cloth file (.clt) made from the character's own converted
// skin and skeleton (character_import.cpp). Our own design (GHWoRRecomp's local_docs/93; its Python prototype
// hair_clt.py, which this follows step by step, and the .clt format in local_docs/90). Errors are thrown as
// std::runtime_error.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "gh_models.h"

namespace gh {

// A skin's cloth control node (0x60 bytes): one per cloth piece, as WoR's skins with cloth have (Gh5SkinToWor's
// extra nodes).
std::vector<uint8_t> HairControlNode();

// The capsules the hair collides with and the bones of them it takes (the definitions' cloth_coll_skeleton and
// cloth_coll_bones).
extern const char* const kHairCollisionSkeleton;
std::string HairCollisionBones();

struct HairCloth {
  std::vector<uint8_t> clt;  // empty: the character has no hair on its head's accessory bones
  std::string report;
};
// The .clt for the hair of a WoR skin (its meshes in the order the converted skin has them) and its guitar skeleton:
// one piece, Control_Hair, over the vertices weighted to the accessory bones whose chains hang from the head. Particles
// from those vertices every 2.5 cm, pinned on the scalp; edges to their neighbours; a wall box a free particle on the
// body's surface under it; each hair vertex wrapped on its 3 nearest particles.
HairCloth MakeHairCloth(std::span<const uint8_t> wor_skin, const Skeleton& skeleton);

}  // namespace gh
