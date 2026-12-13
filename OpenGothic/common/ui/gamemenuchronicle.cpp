#include "gamemenu.h"

#include <Tempest/Dialog>
#include <Tempest/Log>
#include <Tempest/Painter>
#include <Tempest/Pixmap>

#include <algorithm>
#include <utility>

#include "game/gamehost.h"
#include "resources.h"
#include "ui/menuroot.h"
#include "utils/gthfont.h"

using namespace Tempest;

// The «Летопись» tab of the diary (MENU_LOG): the hero's feats of this branch and his other fates by
// save fork (docs/achievements.md). The game scripts know nothing of it: the tab and its list are copies
// of the diary's own «Общее» items, added when the diary opens.

namespace {
constexpr float       scriptDiv     = 8192.0f;  // the scripts' menu units
constexpr const char* SelChronicle  = "MENU_ITEM_SEL_CHRONICLE";
constexpr const char* ListChronicle = "MENU_ITEM_LIST_CHRONICLE";
constexpr const char* Chronicle     = "CHRONICLE";

constexpr const char* TabTitle  = "Летопись";
constexpr const char* TabInfo   = "Поступки героя и его другие судьбы";
constexpr const char* Others    = "Другие судьбы";
constexpr const char* Chapter   = "Глава ";
constexpr const char* Day       = ", день ";
constexpr const char* Empty     = "Летопись пока пуста.";
constexpr const char* OtherFate = "Другая судьба: глава ";
constexpr const char* EndMark   = "Итог: ";
constexpr const char* Killer    = ". Убийца: ";

std::string when(const char* prefix, int64_t chapter, int64_t day) {
  return std::string(prefix) + std::to_string(chapter) + Day + std::to_string(day);
  }

// how another fate ended, as the line under its name
std::string howEnded(const ChronicleEnd& e) {
  if(e.kind == "wrath")
    return "Гнев Ксардаса";
  if(e.kind == "finale")
    return "Финал игры";
  std::string s = "Смерть героя";
  if(!e.name.empty())
    s += Killer + e.name;
  return s;
  }
} // namespace

GameMenu::BenchDiary GameMenu::benchDiary;

struct GameMenu::ChronicleRow {
  const ChronicleFeat* feat  = nullptr;  // a feat, or a header line when null and no end
  const ChronicleFork* fork  = nullptr;  // the fork of another fate's feat, end or header
  std::string          title;
  const ChronicleEnd*  end   = nullptr;  // how another fate ended, after its feats

  bool selectable() const { return feat != nullptr || end != nullptr; }
  };

struct GameMenu::ChronicleDialog : Dialog {
  ChronicleDialog(GameMenu& owner, SystemScreens::Item& list) : owner(owner), list(list) {
    setFocusPolicy(ClickFocus);
    setCursorShape(CursorShape::Hidden);
    setFocus(true);
    }

  void mouseDownEvent(MouseEvent& e) override {
    if(e.button == Event::ButtonLeft)
      toggle();
    if(e.button == Event::ButtonRight)
      back();
    }

  void mouseWheelEvent(MouseEvent& e) override { onMove(-e.delta); }
  void keyDownEvent   (KeyEvent& e)   override { e.accept(); }
  void keyRepeatEvent (KeyEvent& e)   override { keyUpEvent(e); }

  void keyUpEvent(KeyEvent& e) override {
    if(e.key == Event::K_Return)
      toggle();
    else if(e.key == Event::K_ESCAPE)
      back();
    else if(e.key == Event::K_W || e.key == Event::K_Up)
      onMove(-1);
    else if(e.key == Event::K_S || e.key == Event::K_Down)
      onMove(+1);
    }

  void toggle() {
    owner.state.chronicleOpen = !owner.state.chronicleOpen;
    owner.update();
    }

  void back() {
    if(owner.state.chronicleOpen) {
      owner.state.chronicleOpen = false;
      owner.update();
      return;
      }
    close();
    }

  void onMove(int dy) {
    if(owner.state.chronicleOpen)
      return;
    const int32_t num = owner.chronicleFeatCount();
    list.value = std::clamp(list.value + dy, 0, std::max(num - 1, 0));
    owner.update();
    }

  void paintEvent (PaintEvent&) override {}
  void paintShadow(PaintEvent&) override {}

  GameMenu&            owner;
  SystemScreens::Item& list;
  };

bool GameMenu::isChronicle(const SystemScreens::Item& it) {
  return SystemScreens::isChronicleNode(it);
  }

bool GameMenu::isChronicleSlot(const SystemScreens::Item& it) {
  return it.name == SelChronicle || it.name == ListChronicle;
  }

void GameMenu::addChronicleItems() {
  auto findIdx = [this](std::string_view name) -> size_t {
    for(size_t i = 0; i < state.items.size(); ++i) {
      if(state.items[i].name == name)
        return i;
      }
    return size_t(-1);
    };
  const size_t selLogIdx  = findIdx("MENU_ITEM_SEL_LOG");
  const size_t selPrevIdx = findIdx("MENU_ITEM_SEL_MISSIONS_FAILED");
  const size_t listLogIdx = findIdx("MENU_ITEM_LIST_LOG");
  if(selLogIdx == size_t(-1) || selPrevIdx == size_t(-1) || listLogIdx == size_t(-1)) {
    Log::e("[chronicle] the diary has no «Общее» items: no chronicle tab");
    return;
    }

  const float step = state.items[selLogIdx].node.rect.y - state.items[selPrevIdx].node.rect.y;
  for(auto& i : state.items) {
    if(i.name == "MENU_ITEM_DAY_TITLE" || i.name == "MENU_ITEM_DAY" ||
       i.name == "MENU_ITEM_TIME_TITLE" || i.name == "MENU_ITEM_TIME")
      i.node.rect.y += step;
    }

  SystemScreens::Item sel;
  sel.name = SelChronicle;
  sel.node = state.items[selLogIdx].node;
  sel.img  = state.items[selLogIdx].img;
  sel.node.id    = SelChronicle;
  sel.node.text  = TabTitle;
  sel.node.title = TabInfo;
  sel.node.rect.y += step;
  for(auto& action : sel.node.onSelectActions) {
    if(action.kind == modkit::UiSelectActionKind::ExecuteCommands &&
       action.arg.rfind("EFFECTS ", 0) == 0)
      action.arg = std::string("EFFECTS ") + ListChronicle;
    }
  sel.node.onEventActions.clear();

  SystemScreens::Item list;
  list.name    = ListChronicle;
  list.node    = state.items[listLogIdx].node;
  list.img     = state.items[listLogIdx].img;
  list.visible = false;
  list.node.id = ListChronicle;
  list.node.userStrings[0] = Chronicle;

  // Insert right after MENU_ITEM_SEL_LOG so keyboard tab navigation steps directly onto it.
  const size_t insertPos = selLogIdx + 1;
  state.items.insert(state.items.begin() + ptrdiff_t(insertPos), std::move(sel));
  state.items.push_back(std::move(list));
  }

std::vector<GameMenu::ChronicleRow> GameMenu::chronicleRows() const {
  const auto& book = GameHost::inst().chronicle();
  std::vector<ChronicleRow> rows;
  for(const auto& f : book.fate)
    rows.push_back({&f, nullptr, f.title});
  bool others = false;
  for(const auto& fork : book.others) {
    if(fork.feats.empty())
      continue;
    if(!others)
      rows.push_back({nullptr, nullptr, Others});
    others = true;
    rows.push_back({nullptr, &fork, when(Chapter, fork.chapter, fork.day)});
    for(const auto& f : fork.feats)
      rows.push_back({&f, &fork, f.title});
    for(const auto& e : fork.ends)
      rows.push_back({nullptr, &fork, e.title, &e});
    }
  return rows;
  }

int32_t GameMenu::chronicleFeatCount() const {
  const auto rows = chronicleRows();
  return int32_t(std::count_if(rows.begin(), rows.end(), [](const ChronicleRow& r) { return r.selectable(); }));
  }

const Texture2d* GameMenu::chronicleImage(const std::string& path) {
  if(path.empty())
    return nullptr;
  auto found = state.chronicleImages.find(path);
  if(found != state.chronicleImages.end())
    return found->second.get();
  std::unique_ptr<Texture2d> tex;
  try {
    tex = std::make_unique<Texture2d>(Resources::loadTexturePm(Pixmap(path.c_str())));
    }
  catch(...) {
    Log::e("[chronicle] can't load the picture ", path);
    }
  auto* ret = tex.get();
  state.chronicleImages[path] = std::move(tex);
  return ret;
  }

void GameMenu::drawChronicle(Painter& p, SystemScreens::Item& it, int x, int y, int w, int h) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const auto& fntN  = Resources::font(it.node.font, Resources::FontType::Normal,   scale);
  const auto& fntH  = Resources::font(it.node.font, Resources::FontType::Hi,       scale);
  const auto& fntD  = Resources::font(it.node.font, Resources::FontType::Disabled, scale);
  const int   line  = fntN.pixelSize();

  const auto rows = chronicleRows();
  if(rows.empty()) {
    fntD.drawText(p, x, y + line, w, line, Empty, AlignLeft);
    return;
    }

  const ChronicleRow* selected = nullptr;
  int32_t selectedRow = 0;
  {
    int32_t id = -1;
    for(size_t i = 0; i < rows.size(); ++i) {
      if(rows[i].selectable() && ++id == it.value) {
        selected    = &rows[i];
        selectedRow = int32_t(i);
        break;
        }
      }
  }
  const bool active = SystemScreens::selectedItem(state) == &it;

  if(state.chronicleOpen && selected != nullptr && selected->end != nullptr) {
    const auto& e  = *selected->end;
    const int   tw = w;
    int         ty = y;
    auto draw = [&](const GthFont& fnt, const std::string& s) {
      const auto sh = fnt.textSize(tw, s).h;
      fnt.drawText(p, x, ty + line, tw, sh, s, AlignLeft);
      ty += sh + line;
      };
    draw(fntH, e.title);
    draw(fntD, when(OtherFate, e.chapter, e.day));
    draw(fntD, howEnded(e));
    draw(fntN, e.text);
    return;
    }

  if(state.chronicleOpen && selected != nullptr) {
    const auto& f    = *selected->feat;
    const int   side = std::min(h, w * 2 / 5);
    if(auto* img = chronicleImage(f.engraving.empty() ? f.icon : f.engraving)) {
      p.setBrush(*img);
      p.drawRect(x, y, side, side, 0, 0, img->w(), img->h());
      }
    const int tx = x + side + line;
    const int tw = w - side - line;
    int       ty = y;
    const auto titleH = fntH.textSize(tw, f.title).h;
    fntH.drawText(p, tx, ty + line, tw, titleH, f.title, AlignLeft);
    ty += titleH + line;
    if(selected->fork != nullptr) {
      const auto fate  = when(OtherFate, selected->fork->chapter, selected->fork->day);
      const auto fateH = fntD.textSize(tw, fate).h;
      fntD.drawText(p, tx, ty + line, tw, fateH, fate, AlignLeft);
      ty += fateH + line;
      }
    const auto textH = fntN.textSize(tw, f.text).h;
    fntN.drawText(p, tx, ty + line, tw, textH, f.text, AlignLeft);
    ty += textH + line;
    if(!f.epilogue.empty()) {
      const auto epiH = fntD.textSize(tw, f.epilogue).h;
      fntD.drawText(p, tx, ty + line, tw, epiH, f.epilogue, AlignLeft);
      }
    return;
    }

  const int rowH    = line * 2;
  const int visible = std::max(h / rowH, 1);
  if(selectedRow < it.scroll)
    it.scroll = selectedRow;
  if(selectedRow >= it.scroll + visible)
    it.scroll = selectedRow - visible + 1;
  it.scroll = std::clamp(it.scroll, 0, std::max(int32_t(rows.size()) - visible, 0));
  if(selectedRow > 0 && !rows[size_t(selectedRow - 1)].selectable() && it.scroll == selectedRow)
    it.scroll = std::max(it.scroll - 1, 0);

  int itY = y;
  for(size_t i = size_t(it.scroll); i < rows.size() && itY + rowH <= y + h; ++i) {
    const auto& r = rows[i];
    if(!r.selectable()) {
      const auto& fnt = r.fork == nullptr ? fntN : fntD;
      fnt.drawText(p, x, itY + line + line / 2, w, line, r.title, AlignLeft);
      itY += rowH;
      continue;
      }
    const int icon = rowH - line / 4;
    int       tx   = x + icon + line / 2;
    if(r.feat != nullptr) {
      if(auto* img = chronicleImage(r.feat->icon)) {
        p.setBrush(*img);
        p.drawRect(x, itY, icon, icon, 0, 0, img->w(), img->h());
        }
      } else {
      const int mark = fntD.textSize(w, EndMark).w;
      fntD.drawText(p, tx, itY + line + line / 2, mark, line, EndMark, AlignLeft);
      tx += mark;
      }
    const auto& fnt = (&r == selected && active) ? fntH : fntN;
    fnt.drawText(p, tx, itY + line + line / 2, w - (tx - x), line, r.title, AlignLeft);
    itY += rowH;
    }

  if(it.scroll + visible < int32_t(rows.size()) && state.down != nullptr) {
    p.setBrush(*state.down);
    p.drawRect(x + w - state.down->w(), y + h - state.down->h(), state.down->w(), state.down->h());
    }
  if(it.scroll > 0 && state.up != nullptr) {
    p.setBrush(*state.up);
    p.drawRect(x + w - state.up->w(), y, state.up->w(), state.up->h());
    }
  }

void GameMenu::execChronicle(SystemScreens::Item& list) {
  if(chronicleFeatCount() == 0)
    return;
  const uint32_t prev = state.curItem;
  for(size_t i = 0; i < state.items.size(); ++i) {
    if(&state.items[i] == &list) {
      state.curItem = uint32_t(i);
      break;
      }
    }
  ChronicleDialog dlg(*this, list);
  dlg.resize(owner.size());
  dlg.exec();
  state.chronicleOpen = false;
  state.curItem       = prev;
  }

void GameMenu::applyBenchDiary() {
  const auto preset = std::exchange(benchDiary, BenchDiary());
  for(size_t i = 0; i < state.items.size(); ++i) {
    if(state.items[i].name == SelChronicle) {
      SystemScreens::setSelection(state, int(i));
      break;
      }
    }
  for(size_t i = 0; i < state.items.size(); ++i) {
    if(state.items[i].name == ListChronicle && preset.feat >= 0) {
      state.items[i].value = preset.feat;
      state.curItem        = uint32_t(i);
      state.chronicleOpen  = preset.open;
      }
    }
  }

void GameMenu::drawChronicleFrame(Painter& p) {
  const auto* scr = SystemScreens::findScreen(state.screenId);
  if(scr == nullptr || scr->backTex.empty())
    return;
  const Texture2d* back = Resources::loadTexture(scr->backTex);
  if(back == nullptr)
    return;

  const SystemScreens::Item* sel  = nullptr;
  const SystemScreens::Item* prev = nullptr;
  const SystemScreens::Item* list = nullptr;
  for(const auto& i : state.items) {
    if(i.name == SelChronicle)
      sel = &i;
    if(i.name == "MENU_ITEM_SEL_LOG")
      prev = &i;
    if(i.name == ListChronicle)
      list = &i;
    }
  if(sel == nullptr || prev == nullptr || list == nullptr)
    return;

  const int right = int(float(w()) * list->node.rect.x / scriptDiv);
  const int top   = int(float(h()) * sel->node.rect.y / scriptDiv);
  const int step  = top - int(float(h()) * prev->node.rect.y / scriptDiv);
  const int above = step / 4;
  const int below = step / 10;
  const int v0    = int(float(back->h()) * float(top - above) / float(std::max(1, h())));
  const int v1    = int(float(back->h()) * float(top + below) / float(std::max(1, h())));
  p.setBrush(*back);
  const int u1 = int(float(back->w()) * float(right) / float(std::max(1, w())));
  p.drawRect(0, top + step - above, right, above + below, 0, v0, u1, v1);
  }
