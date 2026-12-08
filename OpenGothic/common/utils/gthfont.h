#pragma once

#include "asset/font.h"

#include <Tempest/Font>
#include <Tempest/Painter>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace GothicText { enum class Codepage : uint8_t; }

class GthFont final {
  public:
    // Visible top and baseline of a capital in line-height units and its opaque ink.
    struct Ink {
      float       top = 0, bottom = 0;
      asset::Vec3 rgb{1.f};
      };
    struct UnicodeGlyph final {
      uint32_t         codepoint = 0;
      asset::FontGlyph glyph{};
      };

    GthFont();
    GthFont(const asset::Font& data, GothicText::Codepage codepage, const Tempest::Texture2d* texture, const Tempest::Color& cl);
    GthFont(uint32_t height, std::vector<UnicodeGlyph> unicodeGlyphs, const Tempest::Texture2d* texture, const Tempest::Color& cl);
    GthFont(Tempest::Font font, float basePixelSize, const Tempest::Color& cl);
    GthFont(const GthFont&) = default;
    GthFont(GthFont&&)      = default;

    GthFont& operator = (const GthFont&) = default;
    GthFont& operator = (GthFont&&)      = default;

    static bool readUtf8FontJson(const std::filesystem::path& file,
                                 uint32_t& outHeight,
                                 std::string& outTextureName,
                                 std::vector<UnicodeGlyph>& outGlyphs,
                                 std::string& error);

    static bool parseUtf8FontJson(std::string_view text, const std::string& source,
                                  uint32_t& outHeight, std::string& outTextureName,
                                  std::vector<UnicodeGlyph>& outGlyphs, std::string& error);
    Ink measureInk(const Tempest::Pixmap& pixels) const;
    void setFallback(const GthFont& font, const Tempest::Color& tint,
                     Ink ownInk, Ink otherInk);
    bool isUnicode() const noexcept { return primary!=nullptr || ttf!=nullptr; }
    int  pixelSize() const;
    Tempest::Font::Metrics metrics() const;
    void setScale(float s);
    std::string elideText(std::string_view text, int maxWidth) const;

    void drawText(Tempest::Painter& p, int x, int y, int w, int h, std::string_view txt, Tempest::AlignFlag align, int firstLine=0) const;
    void drawText(Tempest::Painter& p, int x, int y, std::string_view txt) const;

    auto textSize(const std::string_view txt) const -> Tempest::Size;
    auto textSize(const char*    b, const char* e) const -> Tempest::Size;
    auto textSize(const uint8_t* b, const uint8_t* e) const -> Tempest::Size;
    auto textSize(int w, std::string_view txt) const -> Tempest::Size;
    auto lineCount(int w, std::string_view txt) const -> int32_t;

  private:
    struct Atlas {
      uint32_t                   height = 0;
      std::vector<UnicodeGlyph>  glyphs;
      const Tempest::Texture2d*  texture = nullptr;

      const asset::FontGlyph* find(uint32_t cp) const;
      };
    struct Glyph {
      const Atlas*            atlas;
      const asset::FontGlyph* metrics;
      int                     advance;
      };
    std::shared_ptr<const Atlas>         primary, fallback;
    std::shared_ptr<const Tempest::Font> ttf;
    Tempest::Font                        ttfScaled;
    float                                ttfBaseSize = 0.f;
    Tempest::Color                       color, fallbackColor;
    float                        fallbackWidth = 1.f, fallbackHeight = 1.f, fallbackTop = 0.f;
    float                        scale = 1.f;
    int                          height = 0;

    Glyph       glyph(uint32_t cp) const;
    int         lineWidth(std::string_view text, Tempest::Painter* p=nullptr, int x=0, int y=0) const;
    size_t      lineEnd(std::string_view text, int width) const;
    Tempest::Size processText(Tempest::Painter* p, int x, int y, int w, int h, std::string_view txt, Tempest::AlignFlag align, int firstLine) const;
  };
