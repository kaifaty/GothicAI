#pragma once

#include "camera.h"
#include "resources.h"

#include <Tempest/Window>
#include <Tempest/CommandBuffer>
#include <Tempest/Fence>
#include <Tempest/VulkanApi>
#include <Tempest/Device>
#include <Tempest/VertexBuffer>
#include <Tempest/UniformBuffer>
#include <Tempest/VectorImage>
#include <Tempest/Event>
#include <Tempest/Pixmap>
#include <Tempest/Sprite>
#include <Tempest/Font>
#include <Tempest/TextureAtlas>
#include <Tempest/Timer>
#include <Tempest/Swapchain>

#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <optional>

#include "world/world.h"
#include "world/focus.h"
#include "game/playercontrol.h"
#include "graphics/renderer.h"
#include "ui/gameframe.h"
#include "ui/dialogmenu.h"
#include "ui/craftingmenu.h"
#include "ui/modhudoverlay.h"
#include "ui/modpanelmenu.h"
#include "ui/inventorymenu.h"
#include "ui/chapterscreen.h"
#include "ui/documentmenu.h"
#include "ui/videowidget.h"
#include "ui/menuroot.h"
#include "ui/consolewidget.h"
#include "ui/touchinput.h"
#include "input/handmotion.h"

#include "utils/keycodec.h"
#include "resources.h"

class MenuRoot;
class GameSession;
class Interactive;

class MainWindow : public Tempest::Window {
  public:
    explicit MainWindow(Tempest::Device& device);
    ~MainWindow() override;

    float uiScale() const;

  private:
    void paintEvent     (Tempest::PaintEvent& event) override;
    void resizeEvent    (Tempest::SizeEvent & event) override;

    void mouseDownEvent (Tempest::MouseEvent& event) override;
    void mouseUpEvent   (Tempest::MouseEvent& event) override;
    void mouseDragEvent (Tempest::MouseEvent& event) override;
    void mouseMoveEvent (Tempest::MouseEvent& event) override;
    void mouseWheelEvent(Tempest::MouseEvent& event) override;

    void textInputEvent (Tempest::TextInputEvent& event) override;
    void keyDownEvent   (Tempest::KeyEvent&   event) override;
    void keyRepeatEvent (Tempest::KeyEvent&   event) override;
    void keyUpEvent     (Tempest::KeyEvent&   event) override;

    void focusEvent     (Tempest::FocusEvent&  event) override;

    void paintFocus     (Tempest::Painter& p, const Focus& fc, const Tempest::Matrix4x4& vp);
    void paintFocus     (Tempest::Painter& p, Tempest::Rect rect);
    void paintCrosshair (Tempest::Painter& p, const Tempest::Matrix4x4& vp);

    void drawBar(Tempest::Painter& p, const Tempest::Texture2d *bar, int x, int y, float v, Tempest::AlignFlag flg,
                 float height = 1.f, const Tempest::Color& tint = Tempest::Color(1,1,1,1), float mark = -1.f);
    int  barHeight() const;
    void drawStamina(Tempest::Painter& p, const Npc& pl, bool aboveHealth);
    void drawMsg(Tempest::Painter& p);
    void drawChunks(Tempest::Painter& p, const World& world, const Camera& camera);
    void drawProgress(Tempest::Painter& p, int x, int y, int w, int h, float v);
    void drawLoading (Tempest::Painter& p,int x,int y,int w,int h);
    void drawSaving  (Tempest::Painter& p);
    void drawSaving  (Tempest::Painter& p, const Tempest::Texture2d& back, int w, int h, float scale);

    void startGame(std::string_view slot);
    void loadGame (std::string_view slot);
    void saveGame (std::string_view slot, std::string_view name);

    void onVideo(std::string_view fname, bool explicitRequest);
    void onStartLoading();
    void onWorldLoaded();
    void onSessionExit();
    void onBenchmarkFinished();
    void setGameImpl(std::unique_ptr<GameSession>&& w);
    void clearInput();
    void setFullscreen(bool fs);

    void processMouse(Tempest::MouseEvent& event, bool enable);
    bool mouseCaught = false; // aiming by hand in a window: the mouse is caught as in full screen
    bool aimCatchesMouse();
    void tickMouse(uint64_t dt);
    void onSettings();

    void setupUi();

    void render() override;
    // the test bench: the frame as the player sees it, the interface on top
    Tempest::Attachment screenshotWithUi(Tempest::Attachment&& reuse);
    // the image render() draws the frame into: the swapchain's, or with TEMPEST_OFFSCREEN=1 our own
    Tempest::Attachment& frameImage();
    uint32_t             frameW() const;
    uint32_t             frameH() const;

    uint64_t tick();
    void     tickCamera(uint64_t dt);
    void     isDialogClosed(bool& ret);

    template<Tempest::KeyEvent::KeyType k>
    void     onMarvinKey();

    Camera::Mode solveCameraMode() const;

    enum RuntimeMode : uint8_t {
      R_Normal,
      R_Suspended,
      R_Step,
      };

    Tempest::Device&      device;
    Tempest::Swapchain    swapchain;
    // TEMPEST_OFFSCREEN=1 (Linux): no swapchain, the frame goes into this image of the window's size
    Tempest::Attachment   offscreen;
    Tempest::Attachment   captureImage; // filming: the image of the last video frame, drawn into again
    Tempest::TextureAtlas atlas;
    Shaders               shaders;
    Renderer              renderer;

    Tempest::VectorImage  uiLayer, numOverlay;
    Tempest::VectorImage::Mesh uiMesh [Resources::MaxFramesInFlight];
    Tempest::VectorImage::Mesh numMesh[Resources::MaxFramesInFlight];

    Tempest::Fence         fence   [Resources::MaxFramesInFlight];
    Tempest::CommandBuffer commands[Resources::MaxFramesInFlight];
    uint8_t                cmdId = 0;

    // Render pipeline: frame N records on a dedicated thread while the main thread ticks N+1.
    // OPENGOTHIC_RENDER_PIPELINE=1 enables it; frames with capture/video/inventory stay serial.
    std::thread            recordTh;
    std::mutex             recMtx;
    std::condition_variable recCv;
    bool                   recTask = false;
    bool                   recDone = true;
    bool                   recStop = false;
    bool                   pipeUsedLast = false;
    void*                  recProfile = nullptr;
    std::exception_ptr     recErr;
    uint8_t                recFId = 0;
    Tempest::Attachment*   recResult = nullptr;
    WorldView*             recWview = nullptr;
    const Camera*          recCamera = nullptr;
    Tempest::Encoder<Tempest::CommandBuffer>* recEnc[Resources::MaxFramesInFlight] = {};
    void                   recordLoop();
    void                   joinRecord();

    Tempest::Texture2d        background;
    const Tempest::Texture2d* loadBox=nullptr;
    const Tempest::Texture2d* loadVal=nullptr;

    const Tempest::Texture2d* barBack=nullptr;
    const Tempest::Texture2d* barHp  =nullptr;
    const Tempest::Texture2d* barMisc=nullptr;
    const Tempest::Texture2d* barMana=nullptr;

    const Tempest::Texture2d* focusImg=nullptr;

    const Tempest::Texture2d* saveback=nullptr;

    bool                      mouseP[Tempest::MouseEvent::ButtonBack]={};

    KeyCodec                  keycodec;

    MenuRoot                  rootMenu;
    VideoWidget               video;
    InventoryMenu             inventory;
    CraftingMenu              crafting;
    ModHudOverlay             modHud;
    ModPanelMenu              modPanel;
    DialogMenu                dialogs;
    DocumentMenu              document;
    ChapterScreen             chapter;
    ConsoleWidget             console;
#if defined(__MOBILE_PLATFORM__)
    TouchInput                mobileUi;
#endif
    RuntimeMode               runtimeMode = R_Normal;

    Tempest::Widget*          uiKeyUp=nullptr;
    Tempest::Point            dMouse;
    PlayerControl             player;
    // hand motion over local UDP (docs/hand-motion.md): read every frame, no consumer before step 2
    HandMotionReceiver        handMotion;
    uint64_t                  lastTick=0;

    Tempest::Shortcut         funcKey[11];
    Tempest::Shortcut         displayPos;

    struct BenchmarkData {
      std::vector<uint64_t> low1procent;
      size_t                numFrames = 0;
      double                fpsSum = 0;
      void                  push(uint64_t t);
      void                  clear();
      };
    struct Fps {
      uint64_t dt[10]={};
      double   get() const;
      void     push(uint64_t t);
      };
    Fps           fps;
    BenchmarkData benchmark;
    uint64_t      maxFpsInv = 0;
    // TEMPEST_OFFSCREEN_FPS: nothing presents offscreen, so the limiter holds a frame this long (ms, 0: no limit)
    uint64_t      offscreenFrameInv = 0;
    // One early pipeline-cache write after the first seconds of play, so a crash still leaves a cache.
    uint64_t      pipelineCacheSaveAt = 0;
    bool          pipelineCacheSaved  = false;
  };
