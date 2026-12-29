#include "dlscollection.h"
#include "soundfont.h"
#include <iostream>

using namespace Dx8;

DlsCollection::DlsCollection(Parsed&& parsed)
  :version(parsed.version), dlid(parsed.dlid), instrument(std::move(parsed.instrument)), wave(std::move(parsed.wave)) {
  shData = SoundFont::shared(*this,wave);
  wave.clear();
  }

SoundFont DlsCollection::toSoundfont(uint32_t dwPatch) const {
  return SoundFont(shData,dwPatch);
  }

void DlsCollection::dbgDump() const {
  std::clog << "__DLS__\n";

  for(auto& i:instrument){
    for(auto& r:i.regions) {
      if(r.wlink.ulTableIndex<wave.size())
        std::clog << " " << r.head.RangeKey.usLow << "-" << r.head.RangeKey.usHigh;
      std::clog << " " << r.wlink.ulTableIndex << '\n';
      }
    }
  }

const Wave* DlsCollection::findWave(uint8_t note) const {
  for(auto& i:instrument){
    for(auto& r:i.regions) {
      if(r.head.RangeKey.usLow<=note && note<=r.head.RangeKey.usHigh) {
        if(r.wlink.ulTableIndex<wave.size())
          return &wave[r.wlink.ulTableIndex];
        }
      }
    }
  return nullptr;
  }
