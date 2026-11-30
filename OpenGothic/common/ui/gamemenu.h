#pragma once

#include <Tempest/Widget>
#include <Tempest/Texture2d>
#include <Tempest/Timer>
#include <Tempest/Color>

#include "game/definitions/menurecord.h"

#include <memory>
#include <unordered_map>
#include <vector>

#include "game/savegameheader.h"
#include "game/chronicle.h"
#include "game/questlog.h"
#include "modkit/modcontent.h"
#include "utils/keycodec.h"

class Gothic;
class MenuRoot;
class Npc;
class GthFont;

class GameMenu : public Tempest::Widget {
  public:
    GameMenu(MenuRoot& owner, KeyCodec& keyCodec, std::string_view menuSection, KeyCodec::Action keyClose);
    ~GameMenu() override;
    void reloadItems();

    void setPlayer(const Npc& pl);

    void onKeyboard(KeyCodec::Action k);
    void onTick();
    void processMusicTheme();

    KeyCodec::Action keyClose() const { return kClose; }

    // the bench's `diary` command: the next diary opens on «Летопись» as set here, then it is reset
    struct BenchDiary {
      bool    chronicle = false;
      int32_t feat      = -1;
      bool    open      = false;
      };
    static BenchDiary benchDiary;

  protected:
    void paintEvent (Tempest::PaintEvent& event) override;
    void resizeEvent(Tempest::SizeEvent&  event) override;

  private:
    enum class QuestStat : uint8_t {
      Current   = uint8_t(QuestLog::Status::Running),
      Old       = uint8_t(QuestLog::Status::Failed),
      Failed    = uint8_t(QuestLog::Status::Success),
      Log       = uint8_t(5),
      };

    struct ListContentDialog;
    struct ListViewDialog;
    struct KeyEditDialog;
    struct SavNameDialog;
    struct ModMismatchDialog;
    struct ChronicleDialog;
    struct ChronicleRow;
    struct Item {
      std::string                         name;
      std::shared_ptr<MenuDefinitions::MenuItem>  handle={};
      const Tempest::Texture2d*           img=nullptr;
      SaveGameHeader                      savHdr;
      Tempest::Pixmap                     savPriview;
      modkit::SaveModDiff                 savModDiff;
      int32_t                             value   = 0;
      int32_t                             scroll  = 0;
      bool                                visible = true;
      };

    MenuRoot&                             owner;
    KeyCodec&                             keyCodec;
    Tempest::Timer                        timer;
    const Tempest::Texture2d*             up   = nullptr;
    const Tempest::Texture2d*             down = nullptr;

    std::shared_ptr<MenuDefinitions::Menu>        menu={};
    const Tempest::Texture2d*             back=nullptr;
    const Tempest::Texture2d*             slider=nullptr;
    Tempest::Texture2d                    savThumb;
    std::vector<char>                     textBuf;

    Item                                  hItems[MenuDefinitions::Menu::item_count];
    Item*                                 ctrlInput = nullptr;
    uint32_t                              curItem=0;
    bool                                  exitFlag=false;
    bool                                  closeFlag=false;

    KeyCodec::Action                      kClose = KeyCodec::Escape;

    // the diary's «Летопись» tab (gamemenuchronicle.cpp)
    bool                                  diary         = false;  // MENU_LOG: it has the tab
    bool                                  chronicleOpen = false;  // one feat shown in full
    std::unordered_map<std::string,std::unique_ptr<Tempest::Texture2d>> chronicleImages;

    void                                  drawItem(Tempest::Painter& p, Item& it);
    void                                  addChronicleItems();
    static bool                           isChronicle(const Item& it);
    static bool                           isChronicleSlot(const Item& it);
    std::vector<ChronicleRow>             chronicleRows() const;
    int32_t                               chronicleFeatCount() const;
    const Tempest::Texture2d*             chronicleImage(const std::string& path);
    void                                  drawChronicle(Tempest::Painter& p, Item& it, int x, int y, int w, int h);
    void                                  execChronicle(Item& list);
    void                                  applyBenchDiary();
    void                                  drawChronicleFrame(Tempest::Painter& p);
    void                                  drawSlider(Tempest::Painter& p, Item& it, int x, int y, int w, int h);
    void                                  drawQuestList(Tempest::Painter& p, Item& it, int x, int y, int w, int h,
                                                        const QuestLog& log, QuestStat st);

    Item*                                 selectedItem();
    Item*                                 selectedNextItem(Item* cur);
    Item*                                 selectedContentItem(Item* it);
    void                                  setSelection(int cur, int seek=1);
    void                                  initItems();
    void                                  getText(const Item &it, std::vector<char>& out);
    const GthFont&                        getTextFont(const Item &it);

    static bool                           isSelectable(const std::shared_ptr<MenuDefinitions::MenuItem>& item);
    static bool                           isHorSelectable(const std::shared_ptr<MenuDefinitions::MenuItem>& item);
    static bool                           isEnabled(const std::shared_ptr<MenuDefinitions::MenuItem>& item);
    static bool                           isHidden(const std::shared_ptr<MenuDefinitions::MenuItem>& item);

    void                                  exec         (Item &item, int slideDx, KeyCodec::Action hint);
    void                                  execSingle   (Item &it,   int slideDx, KeyCodec::Action hint);
    void                                  execChgOption(Item &item, int slideDx);
    void                                  execSaveGame (const Item& item);
    bool                                  execLoadGame (const Item& item);
    void                                  execCommands (std::string str, bool isClick, KeyCodec::Action hint);

    bool                                  implUpdateSavThumb(Item& sel);
    size_t                                saveSlotId(const Item& sel);

    std::string_view                      strEnum(std::string_view en, int id, std::vector<char> &out);
    size_t                                strEnumSize(std::string_view en);

    void                                  updateValues();
    void                                  updateItem    (Item &item);
    void                                  updateSavTitle(Item& sel);
    void                                  updateSavThumb(Item& sel);
    void                                  updateVideo();
    void                                  setDefaultKeys(std::string_view preset);

    static QuestStat                      toStatus(std::string_view str);
    static bool                           isCompatible(const QuestLog::Quest& q, QuestStat st);
    static int32_t                        numQuests(const QuestLog* q, QuestStat st);

    void                                  set(std::string_view item, const Tempest::Texture2d* value);
    void                                  set(std::string_view item, const uint32_t value);
    void                                  set(std::string_view item, const int32_t  value);
    void                                  set(std::string_view item, const int32_t  value, const int32_t max);
    void                                  set(std::string_view item, std::string_view value);
  };
