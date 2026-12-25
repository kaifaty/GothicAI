#pragma once

#include <Tempest/Color>
#include <Tempest/Painter>
#include <Tempest/Pixmap>
#include <Tempest/Point>
#include <Tempest/Rect>
#include <Tempest/Texture2d>
#include <Tempest/Widget>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "game/questlog.h"
#include "game/savegameheader.h"
#include "modkit/modcontent.h"
#include "modkit/modui.h"
#include "modkit/modui_screens.h"
#include "ui/moduirenderer.h"
#include "utils/keycodec.h"

class GthFont;
class MenuRoot;
class Npc;

// Declarative system menu engine driven by `ui_screens` + `ui_themes` in `GameHost::activeUiRegistry()`
// and rendered via `ModUiRenderer` (zero runtime dependency on binary MENU.DAT).
namespace SystemScreens {

enum class QuestStat : uint8_t {
  Current = uint8_t(QuestLog::Status::Running),
  Old     = uint8_t(QuestLog::Status::Failed),
  Failed  = uint8_t(QuestLog::Status::Success),
  Log     = uint8_t(5),
  };

struct Item final {
  std::string                  name;
  modkit::UiNode               node;
  const Tempest::Texture2d*    img            = nullptr;
  SaveGameHeader               savHdr;
  Tempest::Pixmap              savPriview;
  bool                         savCompatible  = true;
  int32_t                      value          = 0;
  int32_t                      scroll         = 0;
  bool                         visible        = true;
  bool                         isNestedChild  = false;
  bool                         parentHidden   = false;
  bool                         hasTextOverride = false;
  std::string                  textOverride;
  std::string                  choiceOverride;
  };

struct State final {
  std::string                       screenId;
  std::vector<Item>                 items;
  Item*                             ctrlInput = nullptr;
  uint32_t                          curItem   = uint32_t(-1);
  bool                              exitFlag  = false;
  bool                              closeFlag = false;
  bool                              diary     = false;
  bool                              chronicleOpen = false;
  const Tempest::Texture2d*         up        = nullptr;
  const Tempest::Texture2d*         down      = nullptr;
  const Tempest::Texture2d*         slider    = nullptr;
  Tempest::Texture2d                savThumb;
  std::vector<char>                 textBuf;
  std::vector<ModUiRenderer::ControlHit> paintedHits;
  std::string                       hoveredId;
  std::unordered_map<std::string, std::unique_ptr<Tempest::Texture2d>> chronicleImages;
  };

std::string canonicalId(std::string_view menuName);
bool        hasScreen(std::string_view menuName);
const modkit::UiScreenDef* findScreen(std::string_view menuName);

void computeLayout(const State& st, const Tempest::Widget& widget,
                   int ownerW, int ownerH,
                   Tempest::Rect& outRect, Tempest::Point& outInfoPos);

void initItems(State& st);
void reloadItems(State& st);
void updateValues(State& st);
void updateSavThumb(State& st, Item& sel);
void setPlayer(State& st, const Npc& pl);
void processMusicTheme(const State& st);

void paint(State& st, Tempest::Painter& p, const Tempest::Widget& widget,
           const MenuRoot& owner, int w, int h,
           const std::function<void(Tempest::Painter&, Item&, int, int, int, int)>& drawChronicleFn,
           const std::function<void(Tempest::Painter&)>& drawChronicleFrameFn);

bool onKeyboard(State& st, MenuRoot& owner, KeyCodec& keyCodec,
                KeyCodec::Action key, KeyCodec::Action keyClose,
                const std::function<void(Item&)>& execChronicleFn);

bool onMouseDown(State& st, MenuRoot& owner, KeyCodec& keyCodec,
                 int localX, int localY, KeyCodec::Action keyClose,
                 const std::function<void(Item&)>& execChronicleFn);

Item* selectedItem(State& st);
Item* selectedContentItem(State& st, Item* it);
void  setSelection(State& st, int desired, int seek = 1);

bool  isSelectable(const modkit::UiNode& node);
bool  isHorSelectable(const modkit::UiNode& node);
bool  isEnabled(const modkit::UiNode& node);
bool  isHidden(const modkit::UiNode& node);
bool  isVisibleNow(const modkit::UiNode& node); // its `visible_when`
bool  isChronicleNode(const Item& it);

QuestStat toStatus(std::string_view str);
bool      isCompatible(const QuestLog::Quest& q, QuestStat st);
int32_t   numQuests(const QuestLog* q, QuestStat st);

std::string_view strEnum(std::string_view en, int id, std::vector<char>& out);
size_t           strEnumSize(std::string_view en);

// What a row says, and how many values a choice has; for the look out of a game (ui/frontmenu.h)
std::string displayText(State& st, const Item& it);
std::string localized(std::string_view raw);
std::string keyText(const Item& it);
int         choiceCount(const Item& it);

void setItemTexture(State& st, std::string_view item, const Tempest::Texture2d* value);
void setItemText(State& st, std::string_view item, std::string_view value);

} // namespace SystemScreens
