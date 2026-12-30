#include "documentmenu.h"
#include "utils/ascii.h"
#include "world/world.h"

#include <algorithm>
#include <cmath>

#include "ui/moduirenderer.h"
#include "world/objects/interactive.h"
#include "world/objects/npc.h"
#include "utils/gthfont.h"
#include "utils/keycodec.h"
#include "game/gamehost.h"
#include "modkit/contentregistry.h"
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

Vec3 mapPosition(const Npc& hero) {
  const auto& world=hero.world();
  if(!world.inNeighbour()) return hero.position();
  const auto& frame=*WorldRegions::find(world.name());
  return (world.inAddon() ? WorldRegions::addon() : WorldRegions::neighbour(frame)).toLocal(frame.toGlobal(hero.position()));
  }

} // namespace

bool DocumentMenu::matchesLevel(const World& world, std::string_view level) {
  const auto basename=[](std::string_view path) { return path.substr(path.find_last_of("/\\")+1); };
  return std::ranges::equal(basename(world.storyWorld()),basename(level),{},GothicText::asciiLower,GothicText::asciiLower);
  }

DocumentMenu::DocumentMenu(const KeyCodec& key)
  :keycodec(key) {
  setFocusPolicy(NoFocus);
  cursor = Resources::loadTexture("U.TGA");
  }

void DocumentMenu::show(const DocumentMenu::Show &doc) {
  document = doc;
  active   = true;
  update();
  }

void DocumentMenu::close() {
  if(!active)
    return;
  active=false;

  if(auto pl = GameHost::inst().activePlayer())
    pl->setInteraction(nullptr);
  }

void DocumentMenu::keyDownEvent(KeyEvent &e) {
  if(!active){
    e.ignore();
    return;
    }

  if(e.key!=Event::K_ESCAPE && keycodec.tr(e)!=KeyCodec::Inventory){
    e.ignore();
    return;
    }
  close();
  }

void DocumentMenu::keyUpEvent(KeyEvent&) {
  }

void DocumentMenu::paintEvent(PaintEvent &e) {
  if(!active)
    return;

  const auto* reg   = GameHost::inst().activeUiRegistry();
  const auto* scr   = reg ? reg->findUiScreen("gothic:document") : nullptr;
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  auto        pl    = GameHost::inst().activePlayer();

  bool hasAnyPageTex = false;
  for(const auto& pg : document.pages) {
    const auto* back = Resources::loadTexture((pg.flg & F_Backgr) ? pg.img : document.img);
    if(back != nullptr && !back->isEmpty()) {
      hasAnyPageTex = true;
      break;
      }
    }

  Painter p(e);

  auto paintLegacyPages = [&](int areaX, int areaY, int areaW, int areaH,
                              const Texture2d* overrideCursor) -> bool {
    if(!hasAnyPageTex)
      return false;
    float mw = 0.f, mh = 0.f;
    for(const auto& i : document.pages) {
      const auto* back = Resources::loadTexture((i.flg & F_Backgr) ? i.img : document.img);
      if(back == nullptr || back->isEmpty())
        continue;
      mw += float(back->w()) * scale;
      mh = std::max(mh, float(back->h()) * scale);
      }
    if(mw <= 0.f || mh <= 0.f)
      return false;

    const float k = std::min(1.f, float(800.f + float(document.margins.xMargin())) * scale / std::max(mw, 1.f));
    int x = areaX + (areaW - int(k * mw)) / 2;
    const int y = areaY + (areaH - int(mh)) / 2;

    const Texture2d* markerTex = (overrideCursor != nullptr && !overrideCursor->isEmpty()) ? overrideCursor : cursor;
    for(const auto& i : document.pages) {
      const GthFont* fnt = nullptr;
      if(i.flg & F_Font)
        fnt = &Resources::font(i.font, Resources::FontType::Normal, scale);
      else
        fnt = &Resources::font(document.font, Resources::FontType::Normal, scale);
      if(fnt == nullptr)
        fnt = &Resources::font(scale);

      const auto* back = Resources::loadTexture((i.flg & F_Backgr) ? i.img : document.img);
      if(back == nullptr || back->isEmpty())
        continue;

      auto mgr = (i.flg & F_Margin) ? i.margins : document.margins;
      mgr.left   = int(float(mgr.left)   * scale);
      mgr.right  = int(float(mgr.right)  * scale);
      mgr.top    = int(float(mgr.top)    * scale);
      mgr.bottom = int(float(mgr.bottom) * scale);

      const int pw = int(k * scale * float(back->w()));
      const int ph = int(scale * float(back->h()));

      p.setBrush(*back);
      p.drawRect(x, y, pw, ph, 0, 0, back->w(), back->h());

      p.setBrush(Color(0.04f, 0.04f, 0.04f, 1.f));
      fnt->drawText(p, x + mgr.left,
                    y + mgr.top + int(fnt->pixelSize()),
                    pw - mgr.xMargin(),
                    ph - mgr.yMargin(),
                    i.text, Tempest::AlignLeft);

      if(document.showPlayer && markerTex != nullptr && pl != nullptr) {
        const auto  pos = mapPosition(*pl);
        const float wx  = (document.wbounds.w != 0) ? (pos.x - float(document.wbounds.x)) / float(document.wbounds.w) : 0.f;
        const float wy  = (document.wbounds.h != 0) ? (pos.z - float(document.wbounds.y)) / float(document.wbounds.h) : 0.f;

        p.setBrush(*markerTex);
        const int cx = x + int(wx * float(pw));
        const int cy = y + int(wy * float(ph));

        p.pushState();
        p.translate(cx, cy);
        p.rotate(-pl->rotation() - 90.f);
        p.drawRect(-markerTex->w() / 2, -markerTex->h() / 2, markerTex->w(), markerTex->h());
        p.popState();
        }
      x += pw;
      }
    return true;
    };

  if(scr != nullptr && !scr->disabled) {
    modkit::UiScreenDef renderScreen = normalizeLogicalScreen(*scr);
    const modkit::UiThemeDef* theme = ModUiRenderer::resolveTheme(reg, renderScreen.ownerMod, "document", renderScreen.themeId);

    ModUiRenderer::UiDataResolver resolver;
    resolver.getBool = [&](std::string_view key, bool& out) -> bool {
      if(key == "document.active") {
        out = active;
        return true;
        }
      return false;
      };
    resolver.getString = [&](std::string_view key, std::string& out) -> bool {
      if(key == "document.text") {
        out.clear();
        return true;
        }
      return false;
      };
    resolver.getDocumentPage = [&](std::string_view /*key*/, ModUiRenderer::DocumentPageData& out) -> bool {
      if(document.pages.empty())
        return false;
      const auto& pg = document.pages.front();
      out.backTex = (pg.flg & F_Backgr) ? pg.img : document.img;
      out.text    = pg.text;
      out.font    = (pg.flg & F_Font) ? pg.font : document.font;
      const auto mgr = (pg.flg & F_Margin) ? pg.margins : document.margins;
      out.marginLeft   = mgr.left;
      out.marginTop    = mgr.top;
      out.marginRight  = mgr.right;
      out.marginBottom = mgr.bottom;
      if(document.showPlayer && pl != nullptr && document.wbounds.w != 0 && document.wbounds.h != 0) {
        const auto pos = mapPosition(*pl);
        out.showMarker  = true;
        out.markerNormX = (pos.x - float(document.wbounds.x)) / float(document.wbounds.w);
        out.markerNormY = (pos.z - float(document.wbounds.y)) / float(document.wbounds.h);
        }
      return true;
      };

    ModUiRenderer::PaintContext ctx{p};
    ctx.scale    = scale;
    ctx.theme    = theme;
    ctx.registry = reg;
    ctx.locale   = ModUiRenderer::defaultLocale();
    ctx.resolver = &resolver;

    bool hasDocView = false;
    bool showLegacyPages = false;
    const Texture2d* docCursorOverride = nullptr;
    std::vector<modkit::UiNode> filteredRoot;
    filteredRoot.reserve(renderScreen.root.size());
    for(const auto& node : renderScreen.root) {
      if(node.kind == modkit::UiNodeKind::DocumentView) {
        hasDocView = true;
        const bool docVisible = node.enabled &&
                                (node.flags & modkit::UiNodeFlag::Disabled) == 0 &&
                                (node.visibleWhen.empty() || ModUiRenderer::evaluateVisibleWhen(ctx, node));
        if(!docVisible)
          continue;
        if(!node.texture.empty() && node.texture != "MENU_INGAME.TGA")
          docCursorOverride = Resources::loadTexture(node.texture);
        if(hasAnyPageTex) {
          showLegacyPages = true;
          continue;
          }
        }
      if(node.bind == "document.text" && hasDocView)
        continue;
      filteredRoot.push_back(node);
      }
    renderScreen.root = std::move(filteredRoot);

    if(hasAnyPageTex && (!hasDocView || showLegacyPages))
      paintLegacyPages(0, 0, w(), h(), docCursorOverride);

    if(!renderScreen.root.empty())
      ModUiRenderer::paintScreen(ctx, renderScreen, 0, 0, w(), h());
    return;
    }

  paintLegacyPages(0, 0, w(), h(), nullptr);
  }
