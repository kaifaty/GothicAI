#include "systemscreens.h"

#include <Tempest/Dialog>
#include <Tempest/Log>
#include <Tempest/TextCodec>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "build.h"
#include "commandline.h"
#include "game/definitions/musicdefinitions.h"
#include "game/gamehost.h"
#include "game/serialize.h"
#include "gamemusic.h"
#include "modkit/contentregistry.h"
#include "modkit/modhost.h"
#include "resources.h"
#include "settings.h"
#include "ui/gamemenu.h"
#include "ui/menuroot.h"
#include "utils/ascii.h"
#include "utils/fileutil.h"
#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "utils/utf8.h"
#include "world/objects/npc.h"
#include "world/world.h"

using namespace Tempest;

namespace {

const modkit::ContentRegistry& uiReg() {
  static const modkit::ContentRegistry empty;
  if(const auto* reg = GameHost::inst().activeUiRegistry())
    return *reg;
  return empty;
  }

} // namespace

namespace SystemScreens {
namespace {

constexpr float scriptDiv = 8192.0f;

std::string upperAscii(std::string_view s) {
  std::string out(s);
  for(char& c : out)
    c = GothicText::asciiUpper(c);
  return out;
  }

struct ListContentDialog final : Dialog {
  explicit ListContentDialog(Item& textView) : textView(textView) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button == Event::ButtonRight)
      close();
    }

  void mouseWheelEvent(MouseEvent& event) override {
    onMove(-event.delta);
    }

  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyUpEvent(KeyEvent& e) override {
    if(e.key == Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key == Event::K_W || e.key == Event::K_Up)
      onMove(-1);
    if(e.key == Event::K_S || e.key == Event::K_Down)
      onMove(+1);
    }

  void onMove(int dy) {
    if(dy < 0 && textView.scroll > 0)
      textView.scroll--;
    if(dy > 0)
      textView.scroll++;
    }

  void paintEvent(PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Item& textView;
  };

struct ListViewDialog final : Dialog {
  ListViewDialog(State& st, MenuRoot& owner, Item& list)
    : st(st), owner(owner), list(list) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    status = toStatus(list.node.userStrings[0]);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button == Event::ButtonLeft)
      showQuest();
    if(e.button == Event::ButtonRight)
      close();
    }

  void showQuest() {
    auto  prev = st.curItem;
    auto* next = selectedContentItem(st, &list);
    auto* ql   = selectedQuest();
    if(next == nullptr || ql == nullptr)
      return;

    const bool vis = next->visible;
    next->visible = true;

    std::string text;
    for(size_t i = 0; i < ql->entry.size(); ++i) {
      text += ql->entry[i];
      if(i + 1 < ql->entry.size())
        text += "\n---\n";
      }
    next->scroll          = 0;
    next->textOverride    = std::move(text);
    next->hasTextOverride = true;

    for(size_t i = 0; i < st.items.size(); ++i) {
      if(&st.items[i] == next) {
        st.curItem = uint32_t(i);
        break;
        }
      }

    ListContentDialog dlg(*next);
    dlg.resize(owner.size());
    dlg.exec();
    next->visible = vis;
    st.curItem = prev;
    }

  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyRepeatEvent(KeyEvent& e) override { keyUpEvent(e); }

  void keyUpEvent(KeyEvent& e) override {
    if(e.key == Event::K_Return) {
      showQuest();
      return;
      }
    if(e.key == Event::K_ESCAPE) {
      close();
      return;
      }
    if(e.key == Event::K_W || e.key == Event::K_Up)
      onMove(-1);
    if(e.key == Event::K_S || e.key == Event::K_Down)
      onMove(+1);
    }

  void mouseWheelEvent(MouseEvent& event) override {
    onMove(-event.delta);
    }

  void onMove(int dy) {
    if(dy < 0 && list.value > 0)
      list.value--;
    if(dy > 0) {
      const size_t num = numQuests();
      if(list.value + 1 < int(num))
        list.value++;
      }
    update();
    }

  void paintEvent(PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  size_t numQuests() const {
    return size_t(SystemScreens::numQuests(GameHost::inst().activeQuestLog(), status));
    }

  const QuestLog::Quest* selectedQuest() const {
    int32_t num = 0;
    if(auto* ql = GameHost::inst().activeQuestLog()) {
      for(size_t i = 0; i < ql->questCount(); ++i) {
        auto& quest = ql->quest(ql->questCount() - i - 1);
        if(!isCompatible(quest, status))
          continue;
        if(num == list.value)
          return &quest;
        ++num;
        }
      }
    return nullptr;
    }

  State&    st;
  MenuRoot& owner;
  Item&     list;
  QuestStat status = QuestStat::Log;
  };

struct KeyEditDialog final : Dialog {
  KeyEditDialog() {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }
  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyUpEvent(KeyEvent& e) override {
    close();
    key = e.key;
    }
  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent(MouseEvent& e) override {
    close();
    mkey = e.button;
    }
  void paintEvent(PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  Event::KeyType     key  = Event::K_ESCAPE;
  Event::MouseButton mkey = Event::ButtonNone;
  };

struct SavNameDialog final : Dialog {
  explicit SavNameDialog(std::string& text, Widget* repaintTarget = nullptr)
    : text(text), text0(text), repaintTarget(repaintTarget) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }
  void mouseDownEvent(MouseEvent& e) override { e.accept(); }
  void mouseUpEvent(MouseEvent&) override {
    close();
    accepted = true;
    }
  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyUpEvent(KeyEvent& e) override {
    update();
    if(e.key == Event::K_ESCAPE) {
      text = text0;
      if(repaintTarget != nullptr)
        repaintTarget->update();
      close();
      return;
      }
    if(e.key == Event::K_Return) {
      accepted = true;
      if(repaintTarget != nullptr)
        repaintTarget->update();
      close();
      return;
      }
    if(e.key == Event::K_Back && !text.empty()) {
      text.resize(GothicText::prevGrapheme(text, text.size()));
      if(repaintTarget != nullptr)
        repaintTarget->update();
      }
    }
  void textInputEvent(TextInputEvent& e) override {
    text.append(e.text);
    update();
    if(repaintTarget != nullptr)
      repaintTarget->update();
    }
  void paintEvent(PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  std::string& text;
  std::string  text0;
  Widget*      repaintTarget = nullptr;
  bool         accepted = false;
  };

struct ModMismatchDialog final : Dialog {
  explicit ModMismatchDialog(const modkit::SaveModDiff& diff) : diff(diff) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Arrow);
    setFocus(true);
    backTex = Resources::loadTexture("DLG_CHOICE.TGA");
    }

  int buttonAtPoint(int mx, int my) const {
    const float scale = GameHost::inst().widgetInterfaceScale(this);
    const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
    const int panelW = std::min(w() - int(40 * scale), int(680 * scale));
    const int panelH = std::min(h() - int(40 * scale), int(400 * scale));
    const int px     = (w() - panelW) / 2;
    const int py     = (h() - panelH) / 2;
    const int pad    = int(24 * scale);
    const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10 * scale), int(26 * scale));
    const int actH   = lineH + int(4 * scale);
    const int actY   = py + panelH - pad - lineH - actH - int(8 * scale);
    if(my < actY || my > actY + actH)
      return -1;
    const int gap  = int(14 * scale);
    const int btnW = (panelW - pad * 2 - gap) / 2;
    const int x0   = px + pad;
    const int x1   = x0 + btnW + gap;
    if(mx >= x0 && mx <= x0 + btnW)
      return 0;
    if(mx >= x1 && mx <= x1 + btnW)
      return 1;
    return -1;
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button == Event::ButtonRight) {
      confirmed = false;
      close();
      e.accept();
      return;
      }
    if(e.button == Event::ButtonLeft) {
      const int idx = buttonAtPoint(e.x, e.y);
      if(idx == 0) {
        confirmed = false;
        close();
        } else if(idx == 1) {
        confirmed = true;
        close();
        }
      }
    e.accept();
    }

  void mouseMoveEvent(MouseEvent& e) override {
    const int idx = buttonAtPoint(e.x, e.y);
    if(idx >= 0 && idx != choice) {
      choice = idx;
      update();
      }
    e.accept();
    }

  void keyDownEvent(KeyEvent& e) override { e.accept(); }
  void keyUpEvent(KeyEvent& e) override {
    if(e.key == Event::K_ESCAPE) {
      confirmed = false;
      close();
      return;
      }
    if(e.key == Event::K_Left || e.key == Event::K_A || e.key == Event::K_Up || e.key == Event::K_W) {
      choice = (choice == 0) ? 1 : 0;
      GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_BROWSE"));
      update();
      return;
      }
    if(e.key == Event::K_Right || e.key == Event::K_D || e.key == Event::K_Down || e.key == Event::K_S || e.key == Event::K_Tab) {
      choice = (choice == 0) ? 1 : 0;
      GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_BROWSE"));
      update();
      return;
      }
    if(e.key == Event::K_Return) {
      confirmed = (choice == 1);
      close();
      return;
      }
    }

  void paintShadow(PaintEvent& e) override {
    Painter p(e);
    p.setBrush(Brush(Color(0.f, 0.f, 0.f, 0.58f), Painter::Alpha));
    p.drawRect(0, 0, w(), h());
    }

  void paintEvent(PaintEvent& e) override {
    Painter p(e);
    const float scale   = GameHost::inst().widgetInterfaceScale(this);
    const auto& fntNorm = Resources::font(Resources::FontType::Normal, scale);
    const auto& fntHi   = Resources::font(Resources::FontType::Hi, scale);
    const auto& fntRed  = Resources::font(Resources::FontType::Red, scale);

    const int panelW = std::min(w() - int(40 * scale), int(680 * scale));
    const int panelH = std::min(h() - int(40 * scale), int(400 * scale));
    const int px     = (w() - panelW) / 2;
    const int py     = (h() - panelH) / 2;
    const int pad    = int(24 * scale);
    const int lineH  = std::max(int(fntNorm.pixelSize()) + int(10 * scale), int(26 * scale));
    const int ruleH  = std::max(1, int(scale));
    const Brush ruleBrush(Color(0.72f, 0.58f, 0.36f, 0.45f), Painter::Alpha);

    if(backTex != nullptr) {
      p.setBrush(Brush(Color(0.03f, 0.02f, 0.015f, 0.65f), Painter::Alpha));
      p.drawRect(px, py, panelW, panelH);
      p.setBrush(*backTex);
      p.drawRect(px, py, panelW, panelH, 0, 0, backTex->w(), backTex->h());
      } else {
      p.setBrush(Brush(Color(0.07f, 0.05f, 0.04f, 0.96f), Painter::Alpha));
      p.drawRect(px, py, panelW, panelH);
      }

    const std::string title = "Save Mod Mismatch";
    const int titleW = fntRed.textSize(title).w;
    int cy = py + pad + int(fntRed.pixelSize());
    fntRed.drawText(p, px + (panelW - titleW) / 2, cy, title);

    const int headerRuleY = cy + int(10 * scale);
    const int actH        = lineH + int(4 * scale);
    const int actY        = py + panelH - pad - lineH - actH - int(8 * scale);
    const int footerRuleY = actY - int(10 * scale);

    p.setBrush(ruleBrush);
    p.drawRect(px + pad, headerRuleY, panelW - pad * 2, ruleH);
    p.drawRect(px + pad, footerRuleY, panelW - pad * 2, ruleH);

    cy = headerRuleY + int(12 * scale) + int(fntNorm.pixelSize());
    const int bodyLimitY = footerRuleY - lineH - int(6 * scale);
    constexpr size_t maxList = 5;

    if(!diff.missingMods.empty() && cy <= bodyLimitY) {
      fntRed.drawText(p, px + pad, cy, "Missing or disabled mods:");
      cy += lineH;
      const size_t shown = std::min(maxList, diff.missingMods.size());
      for(size_t i = 0; i < shown && cy <= bodyLimitY; ++i) {
        const auto& m = diff.missingMods[i];
        std::string line = "  - " + m.id;
        if(!m.version.empty())
          line += " (v" + m.version + ")";
        fntNorm.drawText(p, px + pad, cy, line);
        cy += lineH;
        }
      if(diff.missingMods.size() > shown && cy <= bodyLimitY) {
        fntNorm.drawText(p, px + pad, cy,
                         "  ... +" + std::to_string(diff.missingMods.size() - shown) + " more");
        cy += lineH;
        }
      }

    if(!diff.changedMods.empty() && cy <= bodyLimitY) {
      fntHi.drawText(p, px + pad, cy, "Changed mod versions:");
      cy += lineH;
      const size_t shown = std::min(maxList, diff.changedMods.size());
      for(size_t i = 0; i < shown && cy <= bodyLimitY; ++i) {
        const auto& c = diff.changedMods[i];
        std::string line = "  - " + c.id + ": v" + c.savedVersion + " -> v" + c.activeVersion;
        if(c.schemaDowngrade())
          line += " [schema downgrade]";
        (c.schemaDowngrade() ? fntRed : fntNorm).drawText(p, px + pad, cy, line);
        cy += lineH;
        }
      if(diff.changedMods.size() > shown && cy <= bodyLimitY) {
        fntNorm.drawText(p, px + pad, cy,
                         "  ... +" + std::to_string(diff.changedMods.size() - shown) + " more");
        cy += lineH;
        }
      }

    const std::string note = "Items, recipes or quests from missing mods may disappear.";
    fntNorm.drawText(p, px + pad, footerRuleY - int(8 * scale), note);

    const int gap     = int(14 * scale);
    const int btnW    = (panelW - pad * 2 - gap) / 2;
    const int textOff = (actH + int(fntNorm.pixelSize())) / 2 - int(2 * scale);
    auto drawBtn = [&](int idx, int bx, std::string_view label, bool danger) {
      const bool sel = (choice == idx);
      if(sel) {
        p.setBrush(Brush(Color(danger ? 0.38f : 0.32f, danger ? 0.16f : 0.23f, 0.10f, 0.65f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, actH);
        p.setBrush(Brush(Color(0.88f, danger ? 0.36f : 0.68f, danger ? 0.25f : 0.30f, 0.92f), Painter::Alpha));
        p.drawRect(bx, actY, std::max(2, int(3 * scale)), actH);
        } else {
        p.setBrush(Brush(Color(0.14f, 0.11f, 0.08f, 0.45f), Painter::Alpha));
        p.drawRect(bx, actY, btnW, actH);
        }
      const auto& bf = sel ? (danger ? fntRed : fntHi) : fntNorm;
      const int lw = bf.textSize(label).w;
      bf.drawText(p, bx + (btnW - lw) / 2, actY + textOff, label);
      };

    drawBtn(0, px + pad, "Cancel (Esc)", false);
    drawBtn(1, px + pad + btnW + gap, "Load Anyway", true);

    const std::string hint = "Arrows: Choose    Enter: Confirm    Esc: Cancel";
    const int hw = fntNorm.textSize(hint).w;
    fntNorm.drawText(p, px + (panelW - hw) / 2, py + panelH - pad + int(2 * scale), hint);
    }

  const modkit::SaveModDiff& diff;
  const Texture2d*           backTex   = nullptr;
  int                        choice    = 0;
  bool                       confirmed = false;
  };

size_t saveSlotId(const Item& sel) {
  const char* prefix[2] = {"MENUITEM_LOAD_SLOT", "MENUITEM_SAVE_SLOT"};
  for(auto p : prefix) {
    if(sel.name.find(p) == 0) {
      size_t off = std::strlen(p);
      size_t id  = 0;
      for(size_t i = off; i < sel.name.size(); ++i) {
        if('0' <= sel.name[i] && sel.name[i] <= '9')
          id = id * 10 + size_t(sel.name[i] - '0');
        else
          return size_t(-1);
        }
      return id;
      }
    }
  if(sel.node.bind.rfind("save.slot.", 0) == 0) {
    size_t off = 10;
    size_t id  = 0;
    if(off >= sel.node.bind.size())
      return size_t(-1);
    for(size_t i = off; i < sel.node.bind.size(); ++i) {
      if('0' <= sel.node.bind[i] && sel.node.bind[i] <= '9')
        id = id * 10 + size_t(sel.node.bind[i] - '0');
      else
        return size_t(-1);
      }
    return id;
    }
  return size_t(-1);
  }

bool hasSaveLoadAction(const Item& it) {
  for(const auto& a : it.node.onSelectActions) {
    if(a.arg == "SAVEGAME_LOAD" || a.arg == "SAVEGAME_SAVE" ||
       a.kind == modkit::UiSelectActionKind::SaveGameLoad ||
       a.kind == modkit::UiSelectActionKind::SaveGameSave)
      return true;
    }
  return false;
  }

bool isLoadGameItem(const Item& it) {
  for(const auto& a : it.node.onSelectActions) {
    if(a.arg == "SAVEGAME_LOAD" || a.kind == modkit::UiSelectActionKind::SaveGameLoad)
      return true;
    }
  return false;
  }

std::string resolveThemeFont(const modkit::UiThemeDef* theme, const modkit::UiNode& node,
                             Resources::FontType ft) {
  if(!node.font.empty())
    return node.font;
  if(theme != nullptr) {
    switch(ft) {
      case Resources::FontType::Normal:
        if(!theme->fontNormal.empty()) return theme->fontNormal;
        break;
      case Resources::FontType::Hi:
      case Resources::FontType::Yellow:
        if(!theme->fontHighlight.empty()) return theme->fontHighlight;
        if(!theme->fontNormal.empty()) return theme->fontNormal;
        break;
      case Resources::FontType::Disabled:
        if(!theme->fontDisabled.empty()) return theme->fontDisabled;
        if(!theme->fontNormal.empty()) return theme->fontNormal;
        break;
      case Resources::FontType::Red:
        if(!theme->fontRed.empty()) return theme->fontRed;
        if(!theme->fontNormal.empty()) return theme->fontNormal;
        break;
      }
    }
  return {};
  }

const GthFont& getTextFont(const State& st, const Item& it, const Widget& w, const modkit::UiThemeDef* theme) {
  const float scale = GameHost::inst().widgetInterfaceScale(&w);
  Resources::FontType ft = Resources::FontType::Normal;
  if(!isEnabled(it.node))
    ft = Resources::FontType::Disabled;
  else if(!it.savCompatible)
    ft = Resources::FontType::Red;
  else if(st.curItem < st.items.size() && &st.items[st.curItem] == &it)
    ft = Resources::FontType::Hi;
  const std::string fname = resolveThemeFont(theme, it.node, ft);
  if(!fname.empty())
    return Resources::font(fname, ft, scale);
  return Resources::font(ft, scale);
  }

std::string itemDisplayText(State& st, const Item& it, const modkit::ContentRegistry& reg, std::string_view locale) {
  const std::string raw = it.hasTextOverride ? it.textOverride : it.node.text;
  if(it.node.kind == modkit::UiNodeKind::ChoiceBox) {
    const std::string choiceSrc = !it.choiceOverride.empty()
        ? it.choiceOverride
        : (!it.node.choiceText.empty() ? it.node.choiceText : raw);
    const std::string loc = ModUiRenderer::resolveLocalizedText(choiceSrc, &reg, locale);
    if(strEnumSize(loc) == 0 && !it.node.options.empty()) {
      const int idx = std::clamp(it.value, 0, int(it.node.options.size()) - 1);
      return ModUiRenderer::resolveLocalizedText(it.node.options[size_t(idx)].label, &reg, locale);
      }
    return std::string(strEnum(loc, it.value, st.textBuf));
    }
  return ModUiRenderer::resolveLocalizedText(raw, &reg, locale);
  }

void updateSavTitle(Item& sel) {
  if(!hasSaveLoadAction(sel))
    return;
  const size_t id = saveSlotId(sel);
  if(id == size_t(-1))
    return;

  char fname[64] = {};
  std::snprintf(fname, sizeof(fname) - 1, "save_slot_%d.sav", int(id));

  sel.savHdr        = {};
  sel.savPriview    = {};
  sel.savModDiff    = {};
  sel.savCompatible = true;
  if(!FileUtil::exists(TextCodec::toUtf16(fname))) {
    sel.textOverride    = "---";
    sel.hasTextOverride = true;
    return;
    }

  try {
    RFile     fin(fname);
    Serialize reader(fin);
    auto hdr = SaveGameHeader::load(reader, GameHost::inst().saveGameProfile());
    if(!hdr.isCompatible()) {
      sel.savCompatible   = false;
      sel.textOverride    = hdr.incompatibility();
      sel.hasTextOverride = true;
      return;
      }
    if(id != 0 || sel.node.text.empty()) {
      sel.textOverride    = hdr.name;
      sel.hasTextOverride = true;
      }
    sel.savHdr = std::move(hdr);

    if(reader.setEntry("preview.jpg"))
      reader.read(sel.savPriview);

    if(sel.savHdr.version >= 58 && reader.setEntry("mods/manifest.json")) {
      std::string manifestJson;
      try {
        reader.read(manifestJson);
        }
      catch(...) {
        manifestJson.clear();
        }
      std::vector<modkit::SavedModEntry> savedMods;
      std::string parseErr;
      if(!manifestJson.empty() && modkit::parseSavedModsJson(manifestJson, savedMods, parseErr)) {
        std::vector<modkit::ModManifest> activeMods;
        if(auto* w = GameHost::inst().activeWorld(); w != nullptr && w->modHost() != nullptr) {
          activeMods = w->modHost()->manifests();
          } else {
          const auto cliMods = CommandLine::hasInstance() ? CommandLine::inst().modsDir() : std::string_view{};
          activeMods = modkit::activeModManifests(cliMods);
          }
        auto stripRootGame = [](auto& list) {
          list.erase(std::remove_if(list.begin(), list.end(), [](const auto& m) {
            return m.id == "gothic" || m.id == "base_gothic";
            }), list.end());
          };
        stripRootGame(savedMods);
        stripRootGame(activeMods);
        sel.savModDiff = modkit::compareSaveMods(savedMods, activeMods);
        }
      }
    }
  catch(std::bad_alloc&) {
    return;
    }
  catch(std::system_error& e) {
    Log::d(e.what());
    return;
    }
  catch(std::runtime_error&) {
    return;
    }
  }

bool implUpdateSavThumb(State& st, Item& sel) {
  if(!sel.savHdr.isCompatible() || !sel.savCompatible)
    return false;

  const SaveGameHeader& hdr = sel.savHdr;
  char form[64] = {};
  Resources::device().waitIdle();
  st.savThumb = Resources::loadTexturePm(sel.savPriview);

  setItemTexture(st, "MENUITEM_LOADSAVE_THUMBPIC", &st.savThumb);
  setItemText(st, "MENUITEM_LOADSAVE_LEVELNAME_VALUE", hdr.world);

  std::snprintf(form, sizeof(form), "%d.%d.%d - %d:%02d",
                int(hdr.pcTime.tm_mday), int(hdr.pcTime.tm_mon + 1), int(1900 + hdr.pcTime.tm_year),
                int(hdr.pcTime.tm_hour), int(hdr.pcTime.tm_min));
  setItemText(st, "MENUITEM_LOADSAVE_DATETIME_VALUE", form);

  std::snprintf(form, sizeof(form), "%d - %d:%02d",
                int(hdr.wrldTime.day()), int(hdr.wrldTime.hour()), int(hdr.wrldTime.minute()));
  setItemText(st, "MENUITEM_LOADSAVE_GAMETIME_VALUE", form);

  const auto mins = hdr.playTime / (60 * 1000);
  std::snprintf(form, sizeof(form), "%dh %dmin", int(mins / 60), int(mins % 60));
  setItemText(st, "MENUITEM_LOADSAVE_PLAYTIME_VALUE", form);
  return true;
  }

void updateItem(Item& item) {
  if(!item.node.onChange.empty() && !item.node.onChgAction.empty() && Settings::exists())
    item.value = Settings::getI(item.node.onChange, item.node.onChgAction);
  updateSavTitle(item);
  }

void updateVideo(State& st) {
  for(auto& i : st.items) {
    if(i.name == "MENUITEM_VID_DEVICE_CHOICE")
      i.choiceOverride = Resources::renderer();
    else if(i.name == "MENUITEM_VID_RESOLUTION_CHOICE")
      i.choiceOverride = "full|upscale(75%)|upscale(half)";
    }
  }

void drawSlider(Painter& p, const State& st, const Item& it, int x, int y, int sw, int sh) {
  if(st.slider == nullptr || st.slider->isEmpty())
    return;
  const float k = float(sh / 2) / float(std::max(1, st.slider->h()));
  const int   w = int(float(st.slider->w()) * k);
  const int   h = int(float(st.slider->h()) * k);
  p.setBrush(*st.slider);

  const auto& sec = it.node.onChange;
  const auto& opt = it.node.onChgAction;
  if(sec.empty() || opt.empty())
    return;

  const float lo = std::isfinite(it.node.minVal) ? it.node.minVal : 0.f;
  const float hi = (std::isfinite(it.node.maxVal) && it.node.maxVal > lo) ? it.node.maxVal : (lo + 1.f);
  const float v  = Settings::exists() ? Settings::getF(sec, opt) : lo;
  const float norm = std::clamp((v - lo) / (hi - lo), 0.f, 1.f);
  const int   dx = int(float(std::max(0, sw - w)) * norm);
  p.drawRect(x + dx, y + (sh - h) / 2, w, h, 0, 0, p.brush().w(), p.brush().h());
  }

void drawQuestList(Painter& p, State& st, Item& it, int x, int y, int w, int h,
                   const Widget& widget, const QuestLog& log, QuestStat status) {
  int     itY       = y;
  int32_t listId    = -1;
  int32_t listLen   = numQuests(&log, status);
  int32_t listBegin = it.scroll;
  int32_t listEnd   = listLen;

  const float scale = GameHost::inst().widgetInterfaceScale(&widget);
  for(size_t i = 0; i < log.questCount(); i++) {
    const auto& quest = log.quest(log.questCount() - i - 1);
    if(!isCompatible(quest, status))
      continue;
    ++listId;
    if(listId < listBegin)
      continue;

    auto ft = Resources::FontType::Normal;
    if(listId == it.value && selectedItem(st) == &it)
      ft = Resources::FontType::Hi;

    const auto& fnt = Resources::font(it.node.font, ft, scale);
    const auto  sz  = fnt.textSize(w, quest.name);
    if(itY + sz.h > h + y) {
      listEnd = listId;
      break;
      }

    fnt.drawText(p, x, itY + int(fnt.pixelSize()), w, sz.h, quest.name, AlignLeft);
    itY += sz.h;
    }

  if(listBegin > it.value)
    it.scroll = std::max(it.scroll - 1, 0);
  if(listEnd <= it.value)
    it.scroll = std::min(it.scroll + 1, listLen);

  if(listEnd < listLen && st.down != nullptr) {
    p.setBrush(*st.down);
    p.drawRect(x + w - st.down->w(), y + h - st.down->h(), st.down->w(), st.down->h());
    }
  if(listBegin > 0 && st.up != nullptr) {
    p.setBrush(*st.up);
    p.drawRect(x + w - st.up->w(), y, st.up->w(), st.up->h());
    }
  }

void execSaveGame(const Item& item) {
  const size_t id = saveSlotId(item);
  if(id == size_t(-1))
    return;
  const std::string usrName = item.hasTextOverride ? item.textOverride : item.node.text;
  string_frm fname("save_slot_", int(id), ".sav");
  GameHost::inst().gameSave(fname, usrName);
  }

bool execLoadGame(MenuRoot& owner, const Item& item) {
  const size_t id = saveSlotId(item);
  if(id == size_t(-1) || !item.savHdr.isCompatible() || !item.savCompatible)
    return false;

  string_frm fname("save_slot_", int(id), ".sav");
  if(!FileUtil::exists(TextCodec::toUtf16(fname.c_str())))
    return false;
  if(item.savModDiff.hasWarning()) {
    ModMismatchDialog dlg(item.savModDiff);
    dlg.resize(owner.size());
    dlg.exec();
    if(!dlg.confirmed)
      return false;
    }
  GameHost::inst().gameLoad(fname);
  return true;
  }

Item* selectedNextItem(State& st, Item* cur) {
  if(st.items.empty())
    return nullptr;
  size_t start = (st.curItem < st.items.size()) ? (st.curItem + 1) : 1;
  for(size_t i = 0; i < st.items.size(); ++i) {
    if(&st.items[i] == cur) {
      start = i + 1;
      break;
      }
    }
  for(size_t i = 0; i < st.items.size(); ++i) {
    const size_t idx = (start + i) % st.items.size();
    if(isEnabled(st.items[idx].node))
      return &st.items[idx];
    }
  return nullptr;
  }

void execChgOption(State& st, Item& item, int slideDx) {
  const auto& sec = item.node.onChange;
  const auto& opt = item.node.onChgAction;
  if(sec.empty() || opt.empty())
    return;

  if(item.node.kind == modkit::UiNodeKind::Slider && slideDx != 0) {
    updateItem(item);
    const float lo   = std::isfinite(item.node.minVal) ? item.node.minVal : 0.f;
    const float hi   = (std::isfinite(item.node.maxVal) && item.node.maxVal > lo) ? item.node.maxVal : (lo + 1.f);
    const float step = (std::isfinite(item.node.step) && item.node.step > 0.f)
                           ? item.node.step
                           : (0.03f * (hi - lo));
    float v = Settings::getF(sec, opt);
    const float next = v + float(slideDx) * step;
    if(next <= lo)
      v = lo;
    else if(next >= hi)
      v = hi;
    else
      v = modkit::quantizeSliderValue(lo, hi, step, next);
    Settings::setF(sec, opt, v);
    } else if(item.node.kind == modkit::UiNodeKind::ChoiceBox) {
    updateItem(item);
    const std::string& choiceSrc = !item.choiceOverride.empty()
        ? item.choiceOverride
        : (!item.node.choiceText.empty() ? item.node.choiceText : item.node.text);
    const auto& reg = uiReg();
    const std::string loc = ModUiRenderer::resolveLocalizedText(choiceSrc, &reg, ModUiRenderer::defaultLocale());
    int cnt = int(strEnumSize(loc));
    if(cnt == 0 && !item.node.options.empty())
      cnt = int(item.node.options.size());
    if(slideDx == 0 && cnt == 2) {
      item.value = (item.value + 1) % 2;
      } else {
      item.value += slideDx;
      if(cnt > 0)
        item.value = std::clamp(item.value, 0, cnt - 1);
      else
        item.value = 0;
      }
    Settings::setI(sec, opt, item.value);
    } else if(item.node.kind == modkit::UiNodeKind::Toggle) {
    updateItem(item);
    item.value = (item.value == 0) ? 1 : 0;
    Settings::setI(sec, opt, item.value);
    }
  (void)st;
  }

void execCommands(State& st, MenuRoot& owner, KeyCodec& keyCodec, std::string str,
                  bool isClick, KeyCodec::Action hint,
                  const std::function<void(Item&)>& execChronicleFn,
                  const std::function<void(Item&, int, KeyCodec::Action)>& execSingleFn) {
  if(str.rfind("EFFECTS ", 0) == 0) {
    const char* arg0 = str.data() + std::strlen("EFFECTS ");
    for(size_t id = 0; id < st.items.size(); ++id) {
      auto& i = st.items[id];
      if(i.node.kind == modkit::UiNodeKind::List) {
        i.visible = (i.name == arg0);
        if(i.visible && isClick && isChronicleNode(i)) {
          if(execChronicleFn)
            execChronicleFn(i);
          } else if(i.visible && isClick) {
          const uint32_t prev = st.curItem;
          st.curItem = uint32_t(id);
          ListViewDialog dlg(st, owner, i);
          if(dlg.numQuests() == 0) {
            st.curItem = prev;
            return;
            }
          dlg.resize(owner.size());
          dlg.exec();
          st.curItem = prev;
          }
        }
      }
    }

  if(!isClick)
    return;
  if(str.rfind("RUN ", 0) == 0) {
    const char* what = str.data() + 4;
    while(*what == ' ')
      ++what;
    for(auto& i : st.items) {
      if(i.name == what)
        execSingleFn(i, 0, hint);
      }
    }
  if(str == "SETDEFAULT")
    keyCodec.setDefaultKeys("KEYSDEFAULT0");
  if(str == "SETALTERNATIVE")
    keyCodec.setDefaultKeys("KEYSDEFAULT1");
  }

void execEventActions(const modkit::UiNode& node) {
  for(const auto& act : node.onEventActions) {
    switch(act.kind) {
      case modkit::UiSelectActionKind::Video:
        GameHost::inst().emitVideo(act.arg, false);
        break;
      case modkit::UiSelectActionKind::ApplyVideoOptions:
        Log::d("TODO: apply_options_video");
        break;
      case modkit::UiSelectActionKind::ApplyPerformanceOptions: {
        static const bool reported = [] {
          Log::e("not implemented call [APPLY_OPTIONS_PERFORMANCE]");
          return true;
          }();
        (void)reported;
        break;
        }
      default:
        break;
      }
    }
  }

void execSingle(State& st, MenuRoot& owner, KeyCodec& keyCodec, Item& it, int slideDx,
                KeyCodec::Action hint, KeyCodec::Action keyClose,
                const std::function<void(Item&)>& execChronicleFn) {
  auto selfExec = [&](Item& target, int dx, KeyCodec::Action h) {
    execSingle(st, owner, keyCodec, target, dx, h, keyClose, execChronicleFn);
    };

  if((it.node.kind == modkit::UiNodeKind::Input || it.node.kind == modkit::UiNodeKind::KeyBind) && slideDx == 0) {
    st.ctrlInput = &it;
    if(it.node.onChgAction.empty()) {
      const std::string prevOverride = it.textOverride;
      const bool        prevHasOver  = it.hasTextOverride;
      std::string draft = it.hasTextOverride ? it.textOverride : it.node.text;
      if(!it.savHdr.isCompatible() || !it.savCompatible)
        draft.clear();
      it.textOverride    = std::move(draft);
      it.hasTextOverride = true;
      owner.update();

      SavNameDialog dlg{it.textOverride, &owner};
      dlg.resize(owner.size());
      dlg.exec();
      st.ctrlInput = nullptr;
      if(!dlg.accepted) {
        it.textOverride    = prevOverride;
        it.hasTextOverride = prevHasOver;
        return;
        }
      } else if(hint == KeyCodec::K_Del) {
      keyCodec.clear(it.node.onChange, it.node.onChgAction);
      updateItem(it);
      st.ctrlInput = nullptr;
      return; // preserve G2 bypass of BACK token on same item
      } else {
      KeyEditDialog dlg;
      dlg.resize(owner.size());
      dlg.exec();
      st.ctrlInput = nullptr;

      if(dlg.key == Event::K_ESCAPE && dlg.mkey == Event::ButtonNone)
        return;
      const int32_t next = (dlg.key == Event::K_ESCAPE)
          ? KeyCodec::keyToCode(dlg.mkey)
          : KeyCodec::keyToCode(dlg.key);
      keyCodec.set(it.node.onChange, it.node.onChgAction, next);
      updateItem(it);
      return; // preserve G2 bypass of BACK token on same item
      }
    }

  for(const auto& act : it.node.onSelectActions) {
    switch(act.kind) {
      case modkit::UiSelectActionKind::None:
      case modkit::UiSelectActionKind::StartItem:
      case modkit::UiSelectActionKind::ConCommands:
      case modkit::UiSelectActionKind::Video:
      case modkit::UiSelectActionKind::ApplyVideoOptions:
      case modkit::UiSelectActionKind::ApplyPerformanceOptions:
      case modkit::UiSelectActionKind::Custom:
        break;
      case modkit::UiSelectActionKind::Back:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
        st.exitFlag = true;
        break;
      case modkit::UiSelectActionKind::StartMenu:
        if(SystemScreens::hasScreen(act.arg))
          owner.pushMenu(new GameMenu(owner, keyCodec, act.arg, keyClose));
        break;
      case modkit::UiSelectActionKind::Close:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
        if(act.arg == "NEW_GAME") {
          GameHost::inst().startGameSession(GameHost::inst().gameDefaultWorld());
          } else if(act.arg == "LEAVE_GAME") {
          Log::i("Exiting, by item action (`LEAVE_GAME`)");
          Tempest::SystemApi::exit();
          } else if(act.arg == "SAVEGAME_SAVE") {
          execSaveGame(it);
          } else if(act.arg == "SAVEGAME_LOAD") {
          if(!execLoadGame(owner, it))
            break;
          }
        st.closeFlag = true;
        break;
      case modkit::UiSelectActionKind::NewGame:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
        GameHost::inst().startGameSession(GameHost::inst().gameDefaultWorld());
        st.closeFlag = true;
        break;
      case modkit::UiSelectActionKind::LeaveGame:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
        Log::i("Exiting, by item action (`LEAVE_GAME`)");
        Tempest::SystemApi::exit();
        st.closeFlag = true;
        break;
      case modkit::UiSelectActionKind::SaveGameSave:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
        execSaveGame(it);
        st.closeFlag = true;
        break;
      case modkit::UiSelectActionKind::SaveGameLoad:
        if(execLoadGame(owner, it)) {
          GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_ESC"));
          st.closeFlag = true;
          }
        break;
      case modkit::UiSelectActionKind::PlaySound:
        GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx(act.arg));
        break;
      case modkit::UiSelectActionKind::ExecuteCommands:
        execCommands(st, owner, keyCodec, act.arg, true, hint, execChronicleFn, selfExec);
        break;
      case modkit::UiSelectActionKind::SetDefault:
        keyCodec.setDefaultKeys("KEYSDEFAULT0");
        break;
      case modkit::UiSelectActionKind::SetAlternative:
        keyCodec.setDefaultKeys("KEYSDEFAULT1");
        break;
      }
    }

  execEventActions(it.node);
  execChgOption(st, it, slideDx);
  }

bool execItem(State& st, MenuRoot& owner, KeyCodec& keyCodec, Item& p, int slideDx,
              KeyCodec::Action hint, KeyCodec::Action keyClose,
              const std::function<void(Item&)>& execChronicleFn) {
  Item* it = &p;
  while(it != nullptr) {
    if(it == &p)
      execSingle(st, owner, keyCodec, *it, slideDx, hint, keyClose, execChronicleFn);
    else
      execChgOption(st, *it, slideDx);

    if((it->node.flags & modkit::UiNodeFlag::Effects) != 0) {
      Item* next = selectedNextItem(st, it);
      if(next != &p)
        it = next;
      else
        it = nullptr;
      } else {
      it = nullptr;
      }
    }

  if(st.closeFlag) {
    owner.closeAll();
    return false;
    }
  if(st.exitFlag) {
    owner.popMenu();
    return false;
    }
  return true;
  }

std::string_view trimWs(std::string_view s) noexcept {
  while(!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    s.remove_prefix(1);
  while(!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    s.remove_suffix(1);
  return s;
  }

bool evalMenuVisibleAtom(std::string_view atom, bool inGame) noexcept {
  atom = trimWs(atom);
  if(atom.empty() || atom == "true" || atom == "1")
    return true;
  if(atom == "false" || atom == "0")
    return false;
  if(atom.front() == '!')
    return !evalMenuVisibleAtom(atom.substr(1), inGame);
  if(atom == "only_ingame" || atom == "gothic.in_game")
    return inGame;
  if(atom == "only_outgame")
    return !inGame;
  if(atom == "gothic.show_fps")
    return GameHost::inst().doFrate();
  if(atom == "gothic.show_clock")
    return GameHost::inst().doClock();
  if(atom == "opt.showHealthBar")
    return Settings::exists() ? Settings::options().showHealthBar : true;
  if(atom == "opt.showManaBar")
    return Settings::exists() ? (Settings::options().showManaBar != 0) : false;
  if(atom == "opt.showSwimBar")
    return Settings::exists() ? (Settings::options().showSwimBar != 0) : false;
  return false;
  }

bool evalMenuVisibleExpr(std::string_view expr, bool inGame) noexcept {
  expr = trimWs(expr);
  if(expr.empty())
    return true;
  while(expr.size() >= 2 && expr.front() == '(' && expr.back() == ')') {
    int depth = 0;
    bool balanced = true;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      if(depth == 0) { balanced = false; break; }
      }
    if(!balanced)
      break;
    expr = trimWs(expr.substr(1, expr.size() - 2));
    }
  {
    int depth = 0;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      else if(depth == 0 && expr[i] == '|' && expr[i + 1] == '|')
        return evalMenuVisibleExpr(expr.substr(0, i), inGame) || evalMenuVisibleExpr(expr.substr(i + 2), inGame);
      }
  }
  {
    int depth = 0;
    for(size_t i = 0; i + 1 < expr.size(); ++i) {
      if(expr[i] == '(') ++depth;
      else if(expr[i] == ')') --depth;
      else if(depth == 0 && expr[i] == '&' && expr[i + 1] == '&')
        return evalMenuVisibleExpr(expr.substr(0, i), inGame) && evalMenuVisibleExpr(expr.substr(i + 2), inGame);
      }
  }
  if(expr.front() == '!')
    return !evalMenuVisibleExpr(expr.substr(1), inGame);
  return evalMenuVisibleAtom(expr, inGame);
  }

bool isStandaloneSystemNode(const modkit::UiNode& n) {
  switch(n.kind) {
    case modkit::UiNodeKind::VStack:
    case modkit::UiNodeKind::HStack:
    case modkit::UiNodeKind::Card:
    case modkit::UiNodeKind::Bar:
    case modkit::UiNodeKind::Badge:
    case modkit::UiNodeKind::ItemPreview:
    case modkit::UiNodeKind::Image:
    case modkit::UiNodeKind::Divider:
    case modkit::UiNodeKind::Spacer:
    case modkit::UiNodeKind::Tabs:
    case modkit::UiNodeKind::Toggle:
    case modkit::UiNodeKind::ItemGrid:
    case modkit::UiNodeKind::SaveSlotList:
    case modkit::UiNodeKind::DocumentView:
    case modkit::UiNodeKind::DialogChoices:
      return true;
    case modkit::UiNodeKind::Button:
    case modkit::UiNodeKind::Slider:
    case modkit::UiNodeKind::ChoiceBox:
    case modkit::UiNodeKind::List:
      return n.rect.coordMode != modkit::UiCoordMode::Gothic8192;
    default:
      return false;
    }
  }

std::string combineVisibleExpr(std::string_view parentVis, std::string_view childVis) {
  if(parentVis.empty())
    return std::string(childVis);
  if(childVis.empty())
    return std::string(parentVis);
  return "(" + std::string(parentVis) + ") && (" + std::string(childVis) + ")";
  }

void collectScreenItems(const modkit::UiNode& node, bool nested, uint32_t inheritedFlags,
                        bool inheritedHidden, std::string_view inheritedVis,
                        std::vector<Item>& out) {
  Item it;
  it.name         = node.id;
  it.node         = node;
  it.isNestedChild = nested;
  it.parentHidden = inheritedHidden;
  it.node.flags  |= inheritedFlags;
  if(nested && modkit::isInteractiveUiNode(it.node.kind))
    it.node.flags |= modkit::UiNodeFlag::Selectable;
  it.node.visibleWhen = combineVisibleExpr(inheritedVis, node.visibleWhen);
  if(!nested && !node.texture.empty())
    it.img = Resources::loadTexture(node.texture);
  if(!nested && node.kind == modkit::UiNodeKind::List)
    it.visible = false;
  updateItem(it);
  out.push_back(std::move(it));

  if(!node.children.empty()) {
    const uint32_t childFlags = inheritedFlags |
        (node.flags & (modkit::UiNodeFlag::OnlyIngame | modkit::UiNodeFlag::OnlyOutgame | modkit::UiNodeFlag::Disabled));
    const bool childHidden = inheritedHidden || isHidden(node);
    const std::string childVis = combineVisibleExpr(inheritedVis, node.visibleWhen);
    for(const auto& child : node.children)
      collectScreenItems(child, true, childFlags, childHidden, childVis, out);
    }
  }

void syncNodeFromItems(modkit::UiNode& node, const std::vector<Item>& items) {
  if(!node.id.empty()) {
    for(const auto& it : items) {
      if(it.name == node.id) {
        if(it.hasTextOverride) {
          node.text  = it.textOverride;
          node.value = it.textOverride;
          }
        if(node.kind == modkit::UiNodeKind::Slider && !node.onChange.empty() && !node.onChgAction.empty() && Settings::exists()) {
          node.numValue = Settings::getF(node.onChange, node.onChgAction);
          } else if(node.kind == modkit::UiNodeKind::Toggle && !node.onChange.empty() && !node.onChgAction.empty()) {
          node.checked = (it.value != 0);
          } else if(node.kind == modkit::UiNodeKind::ChoiceBox) {
          if(!it.choiceOverride.empty())
            node.choiceText = it.choiceOverride;
          if(!node.onChange.empty() && !node.onChgAction.empty())
            node.selected = std::to_string(it.value);
          }
        break;
        }
      }
    }
  for(auto& child : node.children)
    syncNodeFromItems(child, items);
  }

} // namespace

std::string canonicalId(std::string_view menuName) {
  return modkit::resolveSystemScreenId(menuName);
  }

const modkit::UiScreenDef* findScreen(std::string_view menuName) {
  const auto& reg = uiReg();
  const std::string cid = modkit::resolveSystemScreenId(menuName);
  if(const auto* scr = reg.findUiScreen(cid); scr != nullptr && !scr->disabled)
    return scr;

  // Fallback for custom MENU_* names exported as "gothic:<lower>".
  std::string local;
  local.reserve(menuName.size());
  for(char ch : menuName) {
    const char c = GothicText::asciiLower(ch);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '_' || c == '-' || c == '.';
    local.push_back(ok ? c : '_');
    }
  if(!local.empty()) {
    if(const auto* scr = reg.findUiScreen("gothic:" + local); scr != nullptr && !scr->disabled)
      return scr;
    }
  return nullptr;
  }

bool hasScreen(std::string_view menuName) {
  return findScreen(menuName) != nullptr;
  }

void computeLayout(const State& st, const Widget& widget, int ownerW, int ownerH,
                   Rect& outRect, Point& outInfoPos) {
  const auto* scr = findScreen(st.screenId);
  if(scr == nullptr) {
    outRect    = Rect(0, 0, ownerW, ownerH);
    outInfoPos = Point(int((1000.0f / scriptDiv) * float(ownerW)),
                       int((7500.0f / scriptDiv) * float(ownerH)));
    return;
    }

  const float scale = GameHost::inst().widgetInterfaceScale(&widget);
  modkit::UiRectSpec bounds = scr->bounds;
  if((scr->flags & modkit::UiNodeFlag::DontScaleDimension) != 0)
    bounds.dontScaleDim = true;
  if((scr->flags & modkit::UiNodeFlag::DontScalePosition) != 0)
    bounds.dontScalePos = true;
  if((scr->flags & modkit::UiNodeFlag::AlignCenter) != 0)
    bounds.alignCenter = true;

  if(bounds.coordMode == modkit::UiCoordMode::Gothic8192 && !bounds.alignCenter) {
    const float fx = 640.0f * scale;
    const float fy = 480.0f * scale;
    const int rw = bounds.dontScaleDim
        ? int(float(bounds.w > 0 ? bounds.w : 8192.f) * fx / scriptDiv)
        : int(float(bounds.w > 0 ? bounds.w : 8192.f) * float(ownerW) / scriptDiv);
    const int rh = bounds.dontScaleDim
        ? int(float(bounds.h > 0 ? bounds.h : 8192.f) * fy / scriptDiv)
        : int(float(bounds.h > 0 ? bounds.h : 8192.f) * float(ownerH) / scriptDiv);
    const int rx = int((bounds.x / scriptDiv) * fx);
    const int ry = int((bounds.y / scriptDiv) * fy);
    outRect = Rect(rx, ry, std::max(1, rw), std::max(1, rh));
    } else {
    outRect = (bounds.hasRect || bounds.coordMode != modkit::UiCoordMode::Auto)
        ? ModUiRenderer::resolveRect(bounds, 0, 0, ownerW, ownerH, scale)
        : Rect(0, 0, ownerW, ownerH);
    outRect.w = std::max(1, outRect.w);
    outRect.h = std::max(1, outRect.h);
    }

  const float infoX = (bounds.frameX > 0.f ? bounds.frameX : 1000.0f) / scriptDiv;
  const float infoY = (bounds.frameY > 0.f ? bounds.frameY : 7500.0f) / scriptDiv;
  outInfoPos = Point(int(infoX * float(ownerW)), int(infoY * float(ownerH)));
  }

void initItems(State& st) {
  st.items.clear();
  st.ctrlInput = nullptr;
  const auto* scr = findScreen(st.screenId);
  if(scr == nullptr)
    return;

  const auto& reg   = uiReg();
  const auto* theme = ModUiRenderer::resolveTheme(&reg, scr->ownerMod, "menu", scr->themeId);
  const std::string_view sliderTex = (theme != nullptr && !theme->sliderKnobTex.empty())
      ? std::string_view(theme->sliderKnobTex)
      : std::string_view("MENU_SLIDER_POS.TGA");
  if(!Resources::isStandaloneMode() || (!sliderTex.empty() && sliderTex != "MENU_SLIDER_POS.TGA"))
    st.slider = Resources::loadTexture(sliderTex);
  if(!Resources::isStandaloneMode()) {
    st.up   = Resources::loadTexture("O.TGA");
    st.down = Resources::loadTexture("U.TGA");
    }

  st.items.reserve(scr->root.size() + 2);
  for(const auto& node : scr->root)
    collectScreenItems(node, false, modkit::UiNodeFlag::None, false, {}, st.items);
  }

void reloadItems(State& st) {
  const auto* scr = findScreen(st.screenId);
  if(scr == nullptr)
    return;
  std::vector<Item> fresh;
  fresh.reserve(scr->root.size() + 2);
  for(const auto& node : scr->root)
    collectScreenItems(node, false, modkit::UiNodeFlag::None, false, {}, fresh);

  for(auto& it : st.items) {
    for(const auto& src : fresh) {
      if(src.name == it.name && src.isNestedChild == it.isNestedChild) {
        it.node         = src.node;
        it.parentHidden = src.parentHidden;
        it.img          = src.img;
        updateItem(it);
        break;
        }
      }
    }
  updateValues(st);
  }

void updateValues(State& st) {
  gtime time;
  if(auto* w = GameHost::inst().activeWorld())
    time = w->time();

  setItemText(st, "MENU_ITEM_PLAYERGUILD", "Debugger");
  setItemText(st, "MENU_ITEM_LEVEL", "0");
  for(auto& i : st.items) {
    if(i.name == "MENUITEM_AUDIO_PROVIDER_CHOICE")
      i.choiceOverride = "OpenGothic|GothicKit (Experimental)";
    if(i.name == "MENU_ITEM_CONTENT_VIEWER")
      i.visible = false;
    if(i.name == "MENU_ITEM_DAY" || i.node.bind == "journal.day") {
      i.textOverride    = std::to_string(time.day());
      i.hasTextOverride = true;
      }
    if(i.name == "MENU_ITEM_TIME" || i.node.bind == "journal.time") {
      char form[64] = {};
      std::snprintf(form, sizeof(form), "%d:%02d", int(time.hour()), int(time.minute()));
      i.textOverride    = form;
      i.hasTextOverride = true;
      }
    }

  if(auto* s = selectedItem(st))
    updateSavThumb(st, *s);
  updateVideo(st);
  }

void updateSavThumb(State& st, Item& sel) {
  if(!hasSaveLoadAction(sel))
    return;
  if(!implUpdateSavThumb(st, sel)) {
    setItemTexture(st, "MENUITEM_LOADSAVE_THUMBPIC", nullptr);
    setItemText(st, "MENUITEM_LOADSAVE_LEVELNAME_VALUE", "");
    setItemText(st, "MENUITEM_LOADSAVE_DATETIME_VALUE",  "");
    setItemText(st, "MENUITEM_LOADSAVE_GAMETIME_VALUE",  "");
    setItemText(st, "MENUITEM_LOADSAVE_PLAYTIME_VALUE",  "");
    }
  }

void setPlayer(State& st, const Npc& pl) {
  if(GameHost::inst().activeWorld() == nullptr)
    return;

  const auto* guilds  = GameHost::inst().stockStringTable("TXT_GUILDS");
  const auto* talents = GameHost::inst().stockStringTable("TXT_TALENTS");
  const auto* skills  = GameHost::inst().stockStringTable("TXT_TALENTS_SKILLS");
  if(guilds != nullptr && talents != nullptr && skills != nullptr) {
    const auto guild = size_t(pl.guild());
    if(guild < guilds->size() && talents->size() >= TALENT_MAX_G2 && skills->size() >= TALENT_MAX_G2) {
      setItemText(st, "MENU_ITEM_PLAYERGUILD", (*guilds)[guild]);
      for(uint16_t i = 0; i < TALENT_MAX_G2; ++i) {
        const auto& str = (*talents)[i];
        if(str.empty())
          continue;
        const int sk  = pl.talentSkill(Talent(i));
        const int val = pl.hitChance(Talent(i));
        setItemText(st, string_frm("MENU_ITEM_TALENT_", i, "_TITLE"), str);
        setItemText(st, string_frm("MENU_ITEM_TALENT_", i, "_SKILL"), strEnum((*skills)[i], sk, st.textBuf));
        setItemText(st, string_frm("MENU_ITEM_TALENT_", i),           string_frm(val, "%"));
        }
      }
    } else {
    // Standalone game fallback via ContentRegistry strings or readable defaults.
    const auto& reg = uiReg();
    const std::string_view locale = ModUiRenderer::defaultLocale();
    const auto guildKey = "gothic:const.txt_guilds_" + std::to_string(int(pl.guild()));
    const auto guildTxt = reg.findStringText(guildKey, locale);
    setItemText(st, "MENU_ITEM_PLAYERGUILD", !guildTxt.empty() ? guildTxt : std::string_view("Adventurer"));
    for(uint16_t i = 0; i < TALENT_MAX_G2; ++i) {
      const auto tKey = "gothic:const.txt_talents_" + std::to_string(i);
      const auto tTxt = reg.findStringText(tKey, locale);
      if(!tTxt.empty())
        setItemText(st, string_frm("MENU_ITEM_TALENT_", i, "_TITLE"), tTxt);
      setItemText(st, string_frm("MENU_ITEM_TALENT_", i), string_frm(pl.hitChance(Talent(i)), "%"));
      }
    }

  setItemText(st, "MENU_ITEM_LEVEL",      string_frm(pl.level()));
  setItemText(st, "MENU_ITEM_EXP",        string_frm(pl.experience()));
  setItemText(st, "MENU_ITEM_LEVEL_NEXT", string_frm(pl.experienceNext()));
  setItemText(st, "MENU_ITEM_LEARN",      string_frm(pl.learningPoints()));

  setItemText(st, "MENU_ITEM_ATTRIBUTE_1", string_frm(pl.attribute(ATR_STRENGTH)));
  setItemText(st, "MENU_ITEM_ATTRIBUTE_2", string_frm(pl.attribute(ATR_DEXTERITY)));
  setItemText(st, "MENU_ITEM_ATTRIBUTE_3", string_frm(pl.attribute(ATR_MANA), "/", pl.attribute(ATR_MANAMAX)));
  setItemText(st, "MENU_ITEM_ATTRIBUTE_4", string_frm(pl.attribute(ATR_HITPOINTS), "/", pl.attribute(ATR_HITPOINTSMAX)));

  setItemText(st, "MENU_ITEM_ARMOR_11", string_frm(pl.protection(PROT_EDGE)));
  setItemText(st, "MENU_ITEM_ARMOR_1",  string_frm(pl.protection(PROT_BLUNT)));
  setItemText(st, "MENU_ITEM_ARMOR_2",  string_frm(pl.protection(PROT_POINT)));
  setItemText(st, "MENU_ITEM_ARMOR_3",  string_frm(pl.protection(PROT_FIRE)));
  setItemText(st, "MENU_ITEM_ARMOR_4",  string_frm(pl.protection(PROT_MAGIC)));
  }

void processMusicTheme(const State& st) {
  const auto* scr = findScreen(st.screenId);
  if(scr == nullptr || scr->musicTheme.empty())
    return;
  if(const auto* defs = GameHost::inst().musicDefinitions()) {
    if(auto* theme = (*defs)[scr->musicTheme])
      GameMusic::inst().setMusic(*theme, GameMusic::mkTags(GameMusic::Std, GameMusic::Day));
    }
  }

void paint(State& st, Painter& p, const Widget& widget, const MenuRoot& owner, int w, int h,
           const std::function<void(Painter&, Item&, int, int, int, int)>& drawChronicleFn,
           const std::function<void(Painter&)>& drawChronicleFrameFn) {
  const auto* scr = findScreen(st.screenId);
  if(scr == nullptr)
    return;

  const float scale = GameHost::inst().widgetInterfaceScale(&widget);
  const auto& reg   = uiReg();
  const modkit::UiThemeDef* theme = ModUiRenderer::resolveTheme(&reg, scr->ownerMod, "menu", scr->themeId);
  const std::string_view locale = ModUiRenderer::defaultLocale();

  p.setScissor(-widget.x(), -widget.y(), owner.w(), owner.h());

  if((scr->flags & modkit::UiNodeFlag::Transparent) == 0 && !scr->backTex.empty()) {
    if(const Texture2d* back = Resources::loadTexture(scr->backTex); back != nullptr && !back->isEmpty()) {
      p.setBrush(*back);
      p.drawRect(0, 0, w, h, 0, 0, back->w(), back->h());
      }
    }

  if(st.diary && drawChronicleFrameFn)
    drawChronicleFrameFn(p);

  st.paintedHits.clear();

  const std::string_view selId = (st.curItem < st.items.size())
      ? std::string_view(st.items[st.curItem].name)
      : std::string_view{};
  const std::string_view editId = (st.ctrlInput != nullptr)
      ? std::string_view(st.ctrlInput->name)
      : std::string_view{};
  const std::string_view editText = (st.ctrlInput != nullptr)
      ? std::string_view(st.ctrlInput->textOverride)
      : std::string_view{};

  ModUiRenderer::UiDataResolver resolver;
  resolver.getString = [&](std::string_view key, std::string& out) -> bool {
    for(const auto& it : st.items) {
      if(it.node.bind == key && it.hasTextOverride) {
        out = it.textOverride;
        return true;
        }
      }
    return false;
    };
  resolver.getTexture = [&](std::string_view key) -> const Texture2d* {
    if(key == "save.thumb")
      return st.savThumb.isEmpty() ? nullptr : &st.savThumb;
    return nullptr;
    };

  ModUiRenderer::PaintContext ctx{
    p, scale, nullptr, nullptr, 0.f, nullptr, &st.paintedHits, nullptr, nullptr,
    selId, st.hoveredId, {}, editId, editText, (st.ctrlInput != nullptr), false, theme, &reg, locale, &resolver
    };

  const int clipTop = -widget.y();
  const int clipBot = owner.h() - widget.y();

  const int autoPad = (theme != nullptr) ? int(std::lround(float(theme->padding) * scale)) : int(12 * scale);
  const int autoGap = (theme != nullptr && theme->gap >= 0) ? int(std::lround(float(theme->gap) * scale)) : int(8 * scale);
  int autoCursorY = autoPad;
  std::vector<modkit::UiNode> autoBatch;
  const auto flushAutoBatch = [&]() {
    if(autoBatch.empty())
      return;
    const int innerW = std::max(1, w - autoPad * 2);
    ModUiRenderer::paintList(ctx, autoBatch, autoPad, autoCursorY, innerW, clipTop, clipBot, autoGap);
    const int batchH = ModUiRenderer::measureList(autoBatch, innerW, scale, false, autoGap, theme, &reg, locale);
    autoCursorY += batchH + autoGap;
    autoBatch.clear();
    };

  for(auto& it : st.items) {
    if(it.isNestedChild || !it.visible || it.parentHidden || it.name.empty() || isHidden(it.node))
      continue;
    if(!it.node.visibleWhen.empty() && !ModUiRenderer::evaluateVisibleWhen(ctx, it.node))
      continue;

    if(isStandaloneSystemNode(it.node)) {
      modkit::UiNode renderNode = it.node;
      syncNodeFromItems(renderNode, st.items);
      if(!renderNode.rect.hasRect && renderNode.rect.coordMode == modkit::UiCoordMode::Auto) {
        autoBatch.push_back(std::move(renderNode));
        continue;
        }
      flushAutoBatch();
      const Rect nr = ModUiRenderer::resolveNodeRect(it.node, 0, 0, w, h, scale);
      ModUiRenderer::paintNode(ctx, renderNode, nr.x, nr.y, nr.w, nr.h, clipTop, clipBot);
      continue;
      }

    flushAutoBatch();
    const Rect nr = ModUiRenderer::resolveNodeRect(it.node, 0, 0, w, h, scale);
    const int  x  = nr.x;
    const int  y  = nr.y;
    const int  szX = nr.w;
    const int  szY = nr.h;

    if(isSelectable(it.node) && isEnabled(it.node)) {
      ModUiRenderer::ControlHit hit;
      hit.kind    = it.node.kind;
      hit.id      = it.name;
      hit.enabled = true;
      hit.x = x; hit.y = y; hit.w = szX; hit.h = szY;
      st.paintedHits.push_back(std::move(hit));
      }

    if(it.img != nullptr && !it.img->isEmpty()) {
      p.setBrush(*it.img);
      p.drawRect(x, y, szX, szY, 0, 0, it.img->w(), it.img->h());
      }

    const auto& fnt = getTextFont(st, it, widget, theme);
    AlignFlag txtAlign = NoAlign;
    if((it.node.flags & modkit::UiNodeFlag::Centered) != 0 || it.node.align == modkit::UiAlign::Center)
      txtAlign = AlignHCenter | AlignVCenter;

    if(it.node.kind == modkit::UiNodeKind::Text ||
       it.node.kind == modkit::UiNodeKind::Button ||
       it.node.kind == modkit::UiNodeKind::ChoiceBox) {
      const std::string disp = itemDisplayText(st, it, reg, locale);
      int padd = 0;
      if((it.node.flags & modkit::UiNodeFlag::Multiline) != 0 &&
         std::min(szX, szY) > 100 * 2 + int(fnt.pixelSize()))
        padd = 100;
      Rect tRect(x + padd, y + int(fnt.pixelSize()) + padd, szX - 2 * padd, szY - 2 * padd);
      if((it.node.flags & modkit::UiNodeFlag::Multiline) != 0) {
        const int lineCnt     = fnt.lineCount(tRect.w, disp);
        const int linesInView = std::max(1, tRect.h / std::max(1, int(fnt.pixelSize())));
        it.scroll = std::clamp(it.scroll, 0, std::max(lineCnt - linesInView, 0));
        if(lineCnt > linesInView + it.scroll && st.down != nullptr) {
          p.setBrush(*st.down);
          p.drawRect(x + (szX - st.down->w()) / 2, y + szY - padd, st.down->w(), st.down->h());
          }
        if(it.scroll > 0 && st.up != nullptr) {
          p.setBrush(*st.up);
          p.drawRect(x + (szX - st.up->w()) / 2, y + padd - st.up->h(), st.up->w(), st.up->h());
          }
        } else {
        tRect.h = std::max(tRect.h, int(fnt.pixelSize()));
        }
      fnt.drawText(p, tRect.x, tRect.y, tRect.w, tRect.h, disp, txtAlign, it.scroll);
      }

    if(it.node.kind == modkit::UiNodeKind::Slider) {
      drawSlider(p, st, it, x, y, szX, szY);
      } else if(it.node.kind == modkit::UiNodeKind::List && isChronicleNode(it)) {
      const int px = int(float(w) * it.node.rect.frameW / scriptDiv);
      const int py = int(float(h) * it.node.rect.frameH / scriptDiv);
      if(drawChronicleFn)
        drawChronicleFn(p, it, x + px, y + py, szX - 2 * px, szY - 2 * py);
      } else if(it.node.kind == modkit::UiNodeKind::List) {
      if(auto* ql = GameHost::inst().activeQuestLog()) {
        const int px = int(float(w) * it.node.rect.frameW / scriptDiv);
        const int py = int(float(h) * it.node.rect.frameH / scriptDiv);
        const auto qst = toStatus(it.node.userStrings[0]);
        drawQuestList(p, st, it, x + px, y + py, szX - 2 * px, szY - 2 * py, widget, *ql, qst);
        }
      } else if(it.node.kind == modkit::UiNodeKind::Input || it.node.kind == modkit::UiNodeKind::KeyBind) {
      std::string buf;
      if(it.node.kind == modkit::UiNodeKind::KeyBind || upperAscii(it.node.onChange) == "KEYS") {
        if(&it != st.ctrlInput)
          buf = std::string(KeyCodec::keysStr(Settings::getS(it.node.onChange, it.node.onChgAction)));
        else
          buf = "_";
        } else {
        std::string str = it.hasTextOverride ? it.textOverride : it.node.text;
        str = ModUiRenderer::resolveLocalizedText(str, &reg, locale);
        if(str.empty() && &it != st.ctrlInput && saveSlotId(it) != size_t(-1))
          str = "---";
        buf = (&it != st.ctrlInput) ? str : (str + "_");
        }
      fnt.drawText(p, x, y + int(fnt.pixelSize()), szX, std::max(szY, int(fnt.pixelSize())), buf, txtAlign);
      }
    }
  flushAutoBatch();

  if((scr->flags & modkit::UiNodeFlag::ShowInfo) != 0) {
    if(auto* sel = selectedItem(st)) {
      if(!sel->node.title.empty()) {
        const std::string infoTxt = ModUiRenderer::resolveLocalizedText(sel->node.title, &reg, locale);
        const std::string fnName = resolveThemeFont(theme, {}, Resources::FontType::Normal);
        const auto& fnt = !fnName.empty() ? Resources::font(fnName, Resources::FontType::Normal, scale)
                                          : Resources::font(scale);
        const int tw = fnt.textSize(infoTxt).w;
        fnt.drawText(p, (w - tw) / 2, h - int(7 * scale), infoTxt);
        }
      }
    }

  if(auto* sel = selectedItem(st)) {
    if(isLoadGameItem(*sel) && sel->savModDiff.hasWarning()) {
      const auto& fntRed = Resources::font(Resources::FontType::Red, scale);
      const std::string warn = "Warning: " + sel->savModDiff.shortWarning();
      const int padX = int(14 * scale);
      const int boxH = std::max(int(fntRed.pixelSize()) + int(12 * scale), int(28 * scale));
      const int boxW = std::min(w - int(32 * scale), fntRed.textSize(warn).w + padX * 2);
      const int bx   = (w - boxW) / 2;
      const int by   = h - boxH - int(32 * scale);
      p.setBrush(Brush(Color(0.08f, 0.04f, 0.03f, 0.88f), Painter::Alpha));
      p.drawRect(bx, by, boxW, boxH);
      p.setBrush(Brush(Color(0.88f, 0.34f, 0.24f, 0.90f), Painter::Alpha));
      p.drawRect(bx, by, std::max(2, int(3 * scale)), boxH);
      fntRed.drawText(p, bx + padX, by + (boxH + int(fntRed.pixelSize())) / 2 - int(2 * scale), warn);
      }
    }

  if(owner.hasVersionLine()) {
    if(GameHost::inst().isInGame()) {
      if(auto* world = GameHost::inst().activeWorld()) {
        if(auto* mh = world->modHost(); mh != nullptr && mh->hasMods()) {
          const auto& fntHi = Resources::font(Resources::FontType::Hi, scale);
          const std::string hint = "Mods Hub: F11 / Alt+M";
          const int hw   = fntHi.textSize(hint).w;
          const int padX = int(10 * scale);
          const int bh   = int(fntHi.pixelSize()) + int(10 * scale);
          const int bw   = hw + padX * 2;
          const int bx   = w - bw - int(25 * scale);
          const int by   = h - int(25 * scale) - int(Resources::font(scale).pixelSize()) - bh - int(8 * scale);
          p.setBrush(Brush(Color(0.08f, 0.06f, 0.04f, 0.80f), Painter::Alpha));
          p.drawRect(bx, by, bw, bh);
          p.setBrush(Brush(Color(0.86f, 0.66f, 0.28f, 0.90f), Painter::Alpha));
          p.drawRect(bx, by, std::max(2, int(3 * scale)), bh);
          fntHi.drawText(p, bx + padX, by + (bh + int(fntHi.pixelSize())) / 2 - int(1 * scale), hint);
          }
        }
      }
    auto& fnt = Resources::font(scale);
    fnt.drawText(p, w - fnt.textSize(appBuild).w - int(25 * scale), h - int(25 * scale), appBuild);
    }
  }

bool onKeyboard(State& st, MenuRoot& owner, KeyCodec& keyCodec, KeyCodec::Action key,
                KeyCodec::Action keyClose, const std::function<void(Item&)>& execChronicleFn) {
  auto* sel = selectedItem(st);
  if(sel != nullptr && isHorSelectable(sel->node)) {
    if(key == KeyCodec::Left)
      key = KeyCodec::Forward;
    else if(key == KeyCodec::Right)
      key = KeyCodec::Back;
    }

  if(key == KeyCodec::Forward || key == KeyCodec::Back) {
    GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_BROWSE"));
    const int dy = (key == KeyCodec::Forward) ? -1 : +1;
    setSelection(st, int(st.curItem) + dy, dy);
    if(auto* s = selectedItem(st))
      updateSavThumb(st, *s);
    return true;
    }

  if((key == KeyCodec::Left || key == KeyCodec::Right) && sel != nullptr) {
    const int dx = (key == KeyCodec::Left) ? -1 : +1;
    return execItem(st, owner, keyCodec, *sel, dx, key, keyClose, execChronicleFn);
    }

  if(key == KeyCodec::ActionGeneric && sel != nullptr) {
    GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_SELECT"));
    return execItem(st, owner, keyCodec, *sel, 0, key, keyClose, execChronicleFn);
    }

  if(key == KeyCodec::K_Del && sel != nullptr) {
    GameHost::inst().emitGlobalSound(GameHost::inst().loadSoundFx("MENU_SELECT"));
    return execItem(st, owner, keyCodec, *sel, 0, key, keyClose, execChronicleFn);
    }
  return true;
  }

bool onMouseDown(State& st, MenuRoot& owner, KeyCodec& keyCodec, int localX, int localY,
                 KeyCodec::Action keyClose, const std::function<void(Item&)>& execChronicleFn) {
  for(const auto& hit : st.paintedHits) {
    if(hit.enabled &&
       localX >= hit.x && localX <= hit.x + hit.w &&
       localY >= hit.y && localY <= hit.y + hit.h) {
      for(size_t i = 0; i < st.items.size(); ++i) {
        if(st.items[i].name == hit.id) {
          setSelection(st, int(i), 1);
          if(auto* s = selectedItem(st))
            updateSavThumb(st, *s);
          break;
          }
        }
      break;
      }
    }
  return onKeyboard(st, owner, keyCodec, KeyCodec::ActionGeneric, keyClose, execChronicleFn);
  }

Item* selectedItem(State& st) {
  if(st.curItem < st.items.size())
    return &st.items[st.curItem];
  return nullptr;
  }

Item* selectedContentItem(State& st, Item* it) {
  if(st.items.empty())
    return nullptr;
  size_t cur = (st.curItem < st.items.size()) ? (st.curItem + 1) : 1;
  for(size_t i = 0; i < st.items.size(); ++i) {
    if(&st.items[i] == it) {
      cur = i + 1;
      break;
      }
    }
  for(size_t i = 0; i < st.items.size(); ++i) {
    const size_t idx = (cur + i) % st.items.size();
    if(isEnabled(st.items[idx].node) && st.items[idx].node.kind == modkit::UiNodeKind::Text)
      return &st.items[idx];
    }
  return nullptr;
  }

void setSelection(State& st, int desired, int seek) {
  const size_t n = st.items.size();
  if(n == 0) {
    st.curItem = uint32_t(-1);
    return;
    }
  if(seek == 0)
    seek = 1;
  int cur = (desired < 0 && seek > 0) ? 0 : (((desired % int(n)) + int(n)) % int(n));
  for(size_t step = 0; step < n; ++step) {
    const auto& item = st.items[size_t(cur)];
    const auto& node = item.node;
    if(item.visible && !item.parentHidden && !node.id.empty() && isSelectable(node) && isEnabled(node)) {
      st.curItem = uint32_t(cur);
      for(const auto& act : node.onSelectActions) {
        if(act.kind == modkit::UiSelectActionKind::ExecuteCommands &&
           act.arg.rfind("EFFECTS ", 0) == 0) {
          const char* arg0 = act.arg.data() + std::strlen("EFFECTS ");
          for(auto& item : st.items) {
            if(item.node.kind == modkit::UiNodeKind::List)
              item.visible = (item.name == arg0);
            }
          }
        }
      return;
      }
    cur = ((cur + seek) % int(n) + int(n)) % int(n);
    }
  st.curItem = uint32_t(-1);
  }

bool isSelectable(const modkit::UiNode& node) {
  if((node.flags & modkit::UiNodeFlag::Selectable) == 0 || isHidden(node))
    return false;
  if(!node.visibleWhen.empty() && !evalMenuVisibleExpr(node.visibleWhen, GameHost::inst().isInGameAndAlive()))
    return false;
  return true;
  }

bool isHorSelectable(const modkit::UiNode& node) {
  return ((node.flags & modkit::UiNodeFlag::HorSelectable) != 0) && !isHidden(node);
  }

bool isEnabled(const modkit::UiNode& node) {
  if(!node.enabled || (node.flags & modkit::UiNodeFlag::Disabled) != 0)
    return false;
  if((node.flags & modkit::UiNodeFlag::OnlyIngame) != 0 && !GameHost::inst().isInGameAndAlive())
    return false;
  if((node.flags & modkit::UiNodeFlag::OnlyOutgame) != 0 && GameHost::inst().isInGameAndAlive())
    return false;
  return true;
  }

bool isHidden(const modkit::UiNode& node) {
  if(node.hideOption.empty() || node.hideOptionSection.empty() || !Settings::exists())
    return false;
  return Settings::getI(node.hideOptionSection, node.hideOption) == node.hideOnValue;
  }

bool isChronicleNode(const Item& it) {
  return it.node.kind == modkit::UiNodeKind::List && it.node.userStrings[0] == "CHRONICLE";
  }

QuestStat toStatus(std::string_view str) {
  if(str == "CURRENTMISSIONS") return QuestStat::Current;
  if(str == "OLDMISSIONS")     return QuestStat::Old;
  if(str == "FAILEDMISSIONS")  return QuestStat::Failed;
  return QuestStat::Log;
  }

bool isCompatible(const QuestLog::Quest& q, QuestStat st) {
  if(q.section == QuestLog::Section::Note && st == QuestStat::Log)
    return true;
  return (uint8_t(q.status) == uint8_t(st) && q.section != QuestLog::Section::Note);
  }

int32_t numQuests(const QuestLog* ql, QuestStat st) {
  if(ql == nullptr)
    return 0;
  int32_t num = 0;
  for(size_t i = 0; i < ql->questCount(); ++i) {
    if(isCompatible(ql->quest(i), st))
      ++num;
    }
  return num;
  }

std::string_view strEnum(std::string_view en, int id, std::vector<char>& out) {
  int num = 0;
  size_t i = 0;
  for(size_t r = 0; r < en.size(); ++r) {
    if(en[r] == '#') {
      i = r + 1;
      break;
      }
    }
  for(; i < en.size(); ++i) {
    const size_t b = i;
    for(size_t r = i; r < en.size(); ++r, ++i) {
      if(en[r] == '|')
        break;
      }
    if(id == num) {
      const size_t sz = i - b;
      out.resize(sz + 1);
      std::memcpy(out.data(), en.data() + b, sz);
      out[sz] = '\0';
      return out.data();
      }
    ++num;
    }
  for(size_t j = 0; j < en.size(); ++j) {
    if(en[j] == '#' || en[j] == '|') {
      out.resize(j + 1);
      std::memcpy(out.data(), en.data(), j);
      out[j] = '\0';
      return out.data();
      }
    }
  return "";
  }

size_t strEnumSize(std::string_view en) {
  if(en.empty())
    return 0;
  size_t cnt = 0;
  for(size_t i = 0; i < en.size(); ++i) {
    if(en[i] == '#' || en[i] == '|') {
      cnt += (en[i] == '|') ? 2 : 1;
      ++i;
      for(; i < en.size(); ++i) {
        if(en[i] == '|')
          ++cnt;
        }
      }
    }
  return cnt;
  }

void setItemTexture(State& st, std::string_view item, const Texture2d* value) {
  for(auto& i : st.items) {
    if(i.name == item) {
      i.img = value;
      return;
      }
    }
  }

void setItemText(State& st, std::string_view item, std::string_view value) {
  for(auto& i : st.items) {
    if(i.name == item) {
      i.textOverride    = std::string(value);
      i.hasTextOverride = true;
      return;
      }
    }
  }

} // namespace SystemScreens
