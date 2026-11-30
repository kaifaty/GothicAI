#pragma once

#include "asset/font.h"

#include <Tempest/Painter>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class GthFont final {
  public:
    struct UnicodeGlyph final {
      uint32_t         codepoint = 0;
      asset::FontGlyph glyph{};
      };

    GthFont();
    GthFont(asset::Font data, const Tempest::Texture2d* texture, const Tempest::Color &cl);
    GthFont(uint32_t height, std::vector<UnicodeGlyph> unicodeGlyphs, const Tempest::Texture2d* texture, const Tempest::Color& cl);
    GthFont(const GthFont&) = default;
    GthFont(GthFont&&)      = default;

    GthFont& operator = (const GthFont&) = default;
    GthFont& operator = (GthFont&&)      = default;

    static bool readUtf8FontJson(const std::filesystem::path& file,
                                 uint32_t& outHeight,
                                 std::string& outTextureName,
                                 std::vector<UnicodeGlyph>& outGlyphs,
                                 std::string& error);

    bool isUnicode() const noexcept { return unicode != nullptr && !unicode->empty(); }
    int  pixelSize() const;
    void setScale(float s);

    void drawText(Tempest::Painter& p, int x, int y, int w, int h, std::string_view txt, Tempest::AlignFlag align, int firstLine=0) const;
    void drawText(Tempest::Painter& p, int x, int y, std::string_view txt) const;

    auto textSize(const std::string_view txt) const -> Tempest::Size;
    auto textSize(const char*    b, const char* e) const -> Tempest::Size;
    auto textSize(const uint8_t* b, const uint8_t* e) const -> Tempest::Size;
    auto textSize(int w, std::string_view txt) const -> Tempest::Size;
    auto lineCount(int w, std::string_view txt) const -> int32_t;

  private:
    std::shared_ptr<asset::Font>               pfnt;
    std::shared_ptr<std::vector<UnicodeGlyph>> unicode;
    const Tempest::Texture2d*                  tex       = nullptr;
    uint32_t                                   fntHeight = 0;
    float                                      scale     = 0;
    Tempest::Color                             color;

    const asset::FontGlyph* findUnicodeGlyph(uint32_t cp) const noexcept;
    const uint8_t* getLine(const uint8_t* txt, const uint8_t* end, int bw, int &width) const;
    const uint8_t* getWord(const uint8_t* txt, const uint8_t* end, int &width, int &space) const;

    static bool    isSpace(uint8_t ch);
    Tempest::Size  processText(Tempest::Painter* p, int x, int y, int w, int h, std::string_view txt, Tempest::AlignFlag align, int firstLine) const;
  };

