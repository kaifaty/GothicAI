#include "chapterscreen.h"

#include <Tempest/Painter>
#include <Tempest/SoundEffect>

#include "ui/moduirenderer.h"
#include "utils/gthfont.h"
#include "game/gamehost.h"
#include "modkit/contentregistry.h"
#include "settings.h"
#include "resources.h"

using namespace Tempest;

namespace {

modkit::UiScreenDef normalizeLogicalScreen(const modkit::UiScreenDef& src) {
  modkit::UiScreenDef out = src;
  const float bw = (src.bounds.coordMode == modkit::UiCoordMode::LogicalPx && src.bounds.w > 0.f)
      ? src.bounds.w : 1920.f;
  const float bh = (src.bounds.coordMode == modkit::UiCoordMode::LogicalPx && src.bounds.h > 0.f)
      ? src.bounds.h : 1080.f;
  out.bounds = {};
  out.bounds.coordMode = modkit::UiCoordMode::Normalized;
  out.bounds.hasRect   = true;
  out.bounds.x         = 0.f;
  out.bounds.y         = 0.f;
  out.bounds.w         = 1.f;
  out.bounds.h         = 1.f;
  out.backTex.clear();

  for(auto& n : out.root) {
    if(n.rect.hasRect && n.rect.coordMode == modkit::UiCoordMode::LogicalPx) {
      n.rect.coordMode = modkit::UiCoordMode::Normalized;
      n.rect.x /= bw;
      n.rect.y /= bh;
      n.rect.w /= bw;
      n.rect.h /= bh;
      }
    for(auto& c : n.children) {
      if(c.rect.hasRect && c.rect.coordMode == modkit::UiCoordMode::LogicalPx) {
        c.rect.coordMode = modkit::UiCoordMode::Normalized;
        c.rect.x /= bw;
        c.rect.y /= bh;
        c.rect.w /= bw;
        c.rect.h /= bh;
        }
      }
    }
  return out;
  }

} // namespace

ChapterScreen::ChapterScreen() {
  }

void ChapterScreen::show(const Show& s) {
  back = Resources::loadTexture(s.img);
  if(!active)
    GameHost::inst().pushPause();
  active   = true;
  title    = s.title;
  subTitle = s.subtitle;
  if(s.time>0)
    timer.start(uint64_t(s.time));
  timer.timeout.bind(this,&ChapterScreen::close);
  GameHost::inst().emitGlobalSoundWav(s.sound);
  update();
  }

void ChapterScreen::paintEvent(Tempest::PaintEvent &e) {
  if(!active || (!back && title.empty() && subTitle.empty()))
    return;

  const auto* reg   = GameHost::inst().activeUiRegistry();
  const auto* scr   = reg ? reg->findUiScreen("gothic:chapter") : nullptr;
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  Painter p(e);

  if(scr != nullptr && !scr->disabled) {
    modkit::UiScreenDef renderScreen = normalizeLogicalScreen(*scr);
    const modkit::UiThemeDef* theme = ModUiRenderer::resolveTheme(reg, renderScreen.ownerMod, "chapter", renderScreen.themeId);

    ModUiRenderer::UiDataResolver resolver;
    resolver.getString = [&](std::string_view key, std::string& out) -> bool {
      if(key == "chapter.title") {
        out = title;
        return true;
        }
      if(key == "chapter.subtitle") {
        out = subTitle;
        return true;
        }
      return false;
      };
    resolver.getTexture = [&](std::string_view key) -> const Texture2d* {
      if(key == "chapter.image" || key == "chapter.back")
        return back;
      return Resources::loadTexture(key);
      };

    ModUiRenderer::PaintContext ctx{p};
    ctx.scale    = scale;
    ctx.theme    = theme;
    ctx.registry = reg;
    ctx.locale   = ModUiRenderer::defaultLocale();
    ctx.resolver = &resolver;
    ModUiRenderer::paintScreen(ctx, renderScreen, 0, 0, w(), h());
    return;
    }

  if(!back)
    return;

  const int32_t width  = int32_t(float(Settings::options().newChapterSize.w)*scale);
  const int32_t height = int32_t(float(Settings::options().newChapterSize.h)*scale);
  const int32_t offset = int32_t(50*scale);

  int x = (w()-width )/2;
  int y = (h()-height)/2;
  p.setBrush(*back);
  p.drawRect(x,y,width,height,
             0,0,back->w(),back->h());

  {
  auto& fnt = Resources::font("font_old_20_white.tga",Resources::FontType::Normal,scale);
  auto  sz  = fnt.textSize(title);
  fnt.drawText(p,x+(width-sz.w)/2,y+offset+int(fnt.pixelSize()),title);
  }

  {
  auto& fnt = Resources::font(scale);
  auto  sz  = fnt.textSize(subTitle);
  fnt.drawText(p,x+(width-sz.w)/2,y+height-offset,subTitle);
  }
  }

void ChapterScreen::close() {
  if(!active)
    return;
  GameHost::inst().popPause();
  active=false;
  }

void ChapterScreen::keyDownEvent(KeyEvent &e) {
  if(!active){
    e.ignore();
    return;
    }

  if(e.key!=Event::K_ESCAPE){
    e.ignore();
    return;
    }
  close();
  }

void ChapterScreen::keyUpEvent(KeyEvent&) {
  }
