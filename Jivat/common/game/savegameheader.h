#pragma once

#include <Tempest/Pixmap>
#include <string>
#include <string_view>

#include "gametime.h"

class Serialize;
namespace NativeBaseCatalog { struct Profile; }

class SaveGameHeader final {
  public:
    SaveGameHeader() = default;
    SaveGameHeader(Serialize& fin);

    static constexpr char StockProgramEntry[] = "game/stock-program.sha256";
    static SaveGameHeader load(Serialize& fin,const NativeBaseCatalog::Profile* active);
    static void requireWritable(std::string_view slot,const NativeBaseCatalog::Profile* active);
    bool isCompatible() const;
    std::string incompatibility() const;
    void requireCompatible() const;
    void save(Serialize& fout) const;

    uint16_t        version = 0;
    std::string     name;
    std::string     world;
    tm              pcTime = {};
    gtime           wrldTime;
    uint64_t        playTime  = 0;
    uint8_t         isGothic2 = 0;
    bool            ocean     = false;
    bool            addon     = false; // Derived from the active regional record, not serialized in the header.

  private:
    static const char tag[];
    bool stockProgramMatches = true;
    std::string regionError;
  };

