#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wcb {
constexpr uint32_t ByteOrder    = 0x01020304u;

inline uint32_t le32(const uint8_t* p) {
  return uint32_t(p[0]) | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
  }
inline uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | (uint64_t(le32(p+4))<<32); }

class ByteWriter {
  public:
    std::vector<uint8_t> out;

    void u8(uint8_t v) { out.push_back(v); }
    void u16(uint16_t v) { u8(uint8_t(v)); u8(uint8_t(v>>8)); }
    void u32(uint32_t v) { for(unsigned i=0;i<4;++i) u8(uint8_t(v>>(8*i))); }
    void u64(uint64_t v) { for(unsigned i=0;i<8;++i) u8(uint8_t(v>>(8*i))); }
    void i32(int32_t v)  { u32(uint32_t(v)); }
    void put32(size_t at, uint32_t v) { for(unsigned i=0;i<4;++i) out[at+i]=uint8_t(v>>(8*i)); }
    void put64(size_t at, uint64_t v) { for(unsigned i=0;i<8;++i) out[at+i]=uint8_t(v>>(8*i)); }
  };
} // namespace wcb
