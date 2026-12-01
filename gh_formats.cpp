// gh_formats.h. The layouts: GHWoRRecomp's local_docs/87 (its prototype in Python, local_docs/evidence/
// 87_gh3_characters: pak.py, build_archive.py, build_test_pack.py, which these follow).

#include "gh_formats.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>

// stb_image's zlib decoder is compiled in zip.cpp; stb_image_write here, static, only its compressor used.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wsign-compare"
#endif
#include <stb_image_write.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <stb_image.h>

namespace gh {
namespace {

const uint32_t* CrcTable() {
  static const auto table = [] {
    std::vector<uint32_t> t(256);
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  return table.data();
}

constexpr size_t kChunk = 0x80000;
constexpr uint32_t kLastWords[2] = {0x897ABB4A, 0x6AF98ED1};  // ".last"'s two words, as cas_pieces.pak has them

std::vector<uint8_t> InflateRaw(std::span<const uint8_t> data) {
  int length = 0;
  char* out = stbi_zlib_decode_noheader_malloc(reinterpret_cast<const char*>(data.data()), int(data.size()), &length);
  if (!out) return {};
  std::vector<uint8_t> v(reinterpret_cast<uint8_t*>(out), reinterpret_cast<uint8_t*>(out) + length);
  std::free(out);
  return v;
}

}  // namespace

uint32_t Key(std::string_view name) {
  const uint32_t* t = CrcTable();
  uint32_t crc = 0xFFFFFFFF;
  for (char c : name) {
    const uint8_t b = uint8_t(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    crc = t[(crc ^ b) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}

uint32_t BE32(std::span<const uint8_t> b, size_t at) {
  if (at + 4 > b.size()) return 0;
  return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3];
}
uint16_t BE16(std::span<const uint8_t> b, size_t at) {
  if (at + 2 > b.size()) return 0;
  return uint16_t(b[at] << 8 | b[at + 1]);
}
float BEF(std::span<const uint8_t> b, size_t at) {
  const uint32_t v = BE32(b, at);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void PutBE32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * (3 - i)));
}
void AppendBE32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (8 * i)));
}
void PutBEF(std::vector<uint8_t>& b, size_t at, float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  PutBE32(b, at, u);
}

std::vector<uint8_t> Inflate(std::span<const uint8_t> data) {
  if (data.size() < 4 || std::memcmp(data.data(), "CHNK", 4) != 0) {
    std::vector<uint8_t> out = InflateRaw(data);
    if (out.size() > data.size()) return out;
    return std::vector<uint8_t>(data.begin(), data.end());
  }
  std::vector<uint8_t> out;
  size_t at = 0;
  while (at + 32 <= data.size() && std::memcmp(data.data() + at, "CHNK", 4) == 0) {
    const uint32_t header = BE32(data, at + 4), size = BE32(data, at + 8), next = BE32(data, at + 12);
    if (at + header + size > data.size()) break;
    const std::vector<uint8_t> part = InflateRaw(data.subspan(at + header, size));
    out.insert(out.end(), part.begin(), part.end());
    if (next == 0 || next == 0xFFFFFFFF) break;
    at += next;
  }
  return out;
}

std::vector<uint8_t> Deflate(std::span<const uint8_t> data) {
  int length = 0;
  unsigned char* z =
      stbi_zlib_compress(const_cast<unsigned char*>(data.data()), int(data.size()), &length, /*quality=*/8);
  if (!z) return {};
  // zlib's 2-byte header and 4-byte Adler-32 off: raw deflate, as the games' chunks hold.
  std::vector<uint8_t> out;
  if (length > 6) out.assign(z + 2, z + length - 4);
  STBIW_FREE(z);
  return out;
}

std::vector<uint8_t> Unwrap(std::span<const uint8_t> data) {
  if (data.size() >= 0x10 && data[0] == 'G' && data[1] == 'Z') {
    return InflateRaw(data.subspan(0x10));
  }
  if (data.size() >= 8 && std::memcmp(data.data(), "LZSS", 4) == 0) {
    const size_t size = BE32(data, 4);
    std::vector<uint8_t> out;
    out.reserve(size);
    // The window starts filled with spaces, as the game's own LZSS decoder fills it (Okumura's LZSS): a reference into
    // it before 4078 bytes are written reads 0x20.
    uint8_t window[4096];
    std::memset(window, 0x20, sizeof(window));
    size_t r = 4096 - 18, i = 8;
    uint32_t flags = 0;
    while (out.size() < size && i < data.size()) {
      flags >>= 1;
      if (!(flags & 0x100)) {
        flags = data[i++] | 0xFF00;
        if (i >= data.size()) break;
      }
      if (flags & 1) {
        const uint8_t c = data[i++];
        out.push_back(c);
        window[r] = c;
        r = (r + 1) & 4095;
      } else {
        if (i + 1 >= data.size()) break;
        const uint8_t lo = data[i], hi = data[i + 1];
        i += 2;
        const size_t pos = lo | ((hi & 0xF0) << 4);
        for (int k = 0; k < (hi & 0x0F) + 3; ++k) {
          const uint8_t c = window[(pos + k) & 4095];
          out.push_back(c);
          window[r] = c;
          r = (r + 1) & 4095;
        }
      }
    }
    out.resize(std::min(out.size(), size));
    return out;
  }
  return std::vector<uint8_t>(data.begin(), data.end());
}

std::vector<PakEntry> PakEntries(std::span<const uint8_t> pak) {
  std::vector<PakEntry> out;
  const uint32_t last = Key(".last");
  for (size_t i = 0; i + 32 <= pak.size(); i += 32) {
    const uint32_t kind = BE32(pak, i);
    PakEntry e;
    e.kind = kind;
    e.at = i + BE32(pak, i + 4);
    e.size = BE32(pak, i + 8);
    e.full = BE32(pak, i + 16);
    e.name = BE32(pak, i + 20);
    if (kind == last || kind == 0) break;
    if (e.at + e.size <= pak.size()) out.push_back(e);
  }
  return out;
}

bool ArchiveReader::Open(const std::filesystem::path& index, const std::filesystem::path& data) {
  std::ifstream f(index, std::ios::binary);
  if (!f) return false;
  index_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  data_ = data;
  return !index_.empty() && std::filesystem::exists(data_);
}

std::optional<std::vector<uint8_t>> ArchiveReader::Read(std::string_view path) const {
  const uint32_t want = Key(path);
  for (size_t i = 0; i + 32 <= index_.size(); i += 32) {
    if (BE32(index_, i + 16) != want) continue;
    const uint32_t off = BE32(index_, i + 4), size = BE32(index_, i + 8), full = BE32(index_, i + 12);
    std::ifstream f(data_, std::ios::binary);
    std::vector<uint8_t> raw(size);
    if (!f.seekg(off) || !f.read(reinterpret_cast<char*>(raw.data()), size)) return std::nullopt;
    std::vector<uint8_t> out = Inflate(raw);
    if (out.size() > full) out.resize(full);
    return out;
  }
  return std::nullopt;
}

void ArchiveWriter::Add(std::string_view path, std::span<const uint8_t> file) {
  struct Part {
    std::vector<uint8_t> z;
    size_t size, place;
  };
  std::vector<Part> parts;
  for (size_t place = 0; place < file.size(); place += kChunk) {
    const auto piece = file.subspan(place, std::min(kChunk, file.size() - place));
    parts.push_back({Deflate(piece), piece.size(), place});
  }
  std::vector<size_t> disks;
  for (const Part& p : parts) disks.push_back(Align(0x80 + p.z.size(), 0x800));
  const uint64_t off = size_;
  std::vector<uint8_t> blob;
  for (size_t i = 0; i < parts.size(); ++i) {
    const bool last = i + 1 == parts.size();
    const size_t h = blob.size();
    blob.resize(h + 0x80, 0);
    std::memcpy(blob.data() + h, "CHNK", 4);
    PutBE32(blob, h + 4, 0x80);
    PutBE32(blob, h + 8, uint32_t(parts[i].z.size()));
    PutBE32(blob, h + 12, last ? 0xFFFFFFFF : uint32_t(disks[i]));
    PutBE32(blob, h + 16, last ? 0 : uint32_t(disks[i + 1]));
    PutBE32(blob, h + 20, uint32_t(parts[i].size));
    PutBE32(blob, h + 24, uint32_t(parts[i].place));
    blob.insert(blob.end(), parts[i].z.begin(), parts[i].z.end());
    blob.resize(Align(blob.size(), 0x800), 0);
  }
  data_.write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size()));
  size_ += blob.size();
  // The extension with its dot, as the games key a file's kind.
  const size_t dot = path.find_last_of('.');
  const size_t slash = path.find_last_of("\\/");
  const std::string_view ext =
      dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash) ? path.substr(dot) : "";
  const size_t e = entries_.size();
  entries_.resize(e + 32, 0);
  PutBE32(entries_, e, Key(ext));
  PutBE32(entries_, e + 4, uint32_t(off));
  PutBE32(entries_, e + 8, uint32_t(blob.size()));
  PutBE32(entries_, e + 12, uint32_t(file.size()));
  PutBE32(entries_, e + 16, Key(path));
  PutBE32(entries_, e + 20, uint32_t(parts.size()));
  PutBE32(entries_, e + 24, uint32_t(parts.size() > 1 ? disks[0] : blob.size()));
  PutBE32(entries_, e + 28, 0x200);
}

std::vector<uint8_t> ArchiveWriter::Index() const {
  std::vector<uint8_t> idx = entries_;
  const size_t e = idx.size();
  idx.resize(e + 32, 0);
  PutBE32(idx, e, Key(".last"));
  PutBE32(idx, e + 4, uint32_t(size_));
  PutBE32(idx, e + 16, kLastWords[0]);
  PutBE32(idx, e + 20, kLastWords[1]);
  idx.resize(Align(idx.size(), 0x1000), 0);
  return idx;
}

}  // namespace gh
