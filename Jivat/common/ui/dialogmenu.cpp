#include "dialogmenu.h"

#include <Tempest/Painter>
#include <Tempest/Log>
#include <algorithm>
#include <cassert>

#include "utils/gthfont.h"
#include "utils/string_frm.h"
#include "world/objects/npc.h"
#include "game/gamehost.h"
#include "modkit/contentregistry.h"
#include "modkit/contentregistry.h"
#include "settings.h"
#include "inventorymenu.h"
#include "resources.h"
#include "ui/moduirenderer.h"

using namespace Tempest;

bool DialogMenu::Pipe::output(Npc &npc, std::string_view text) {
  return owner.aiOutput(npc,text);
  }

bool DialogMenu::Pipe::outputSvm(Npc &npc, std::string_view text, std::string_view, Npc*) {
  return owner.aiOutput(npc,text);
  }

bool DialogMenu::Pipe::outputOv(Npc &npc, std::string_view text, std::string_view, Npc*) {
  return owner.aiOutput(npc,text);
  }

bool DialogMenu::Pipe::printScr(Npc& npc, int time, std::string_view msg, int x, int y, std::string_view font) {
  return owner.aiPrintScr(npc,time,msg,x,y,font);
  }

bool DialogMenu::Pipe::close() {
  return owner.aiClose();
  }

bool DialogMenu::Pipe::isFinished() {
  return !owner.isNpcInDialog(nullptr);
  }

DialogMenu::DialogMenu(InventoryMenu &trade)
  :trade(trade), pipe(*this) {
  tex     = Resources::loadTexture("DLG_CHOICE.TGA");
  ambient = Resources::loadTexture("DLG_AMBIENT.TGA");

  setCursorShape(CursorShape::Hidden);
  setFocusPolicy(NoFocus);

  Settings::inst().onSettingsChanged.bind(this,&DialogMenu::setupSettings);
  setupSettings();
  }

DialogMenu::~DialogMenu() {
  Settings::inst().onSettingsChanged.ubind(this,&DialogMenu::setupSettings);
  }

void DialogMenu::setupSettings() {
  dlgAnimation        = Settings::getI("GAME","animatedWindows");
  showSubtitles       = Settings::getI("GAME","subTitles");
  showSubtitlesPlayer = Settings::getI("GAME","subTitlesPlayer");

  const float volume = Settings::soundVolume();
  soundDevice.setGlobalVolume(volume);
  }

void DialogMenu::tick(uint64_t dt) {
  if(state==State::PreStart) {
    except.clear();
    dlgTrade=false;
    trade.close();
    onStart(*this->pl,*this->other);
    return;
    }

  if(remPrint>0 || choiceAnimTime>0 || current.time>0 || pscreen.size()>0)
    update();

  if(remPrint<dt) {
    for(size_t i=1;i<MAX_PRINT;++i)
      printMsg[i-1u]=printMsg[i];
    printMsg[MAX_PRINT-1]=PScreen();
    remPrint=1500;
    } else {
    remPrint-=dt;
    }

  if(isChoiceMenuActive()) {
    if(choiceAnimTime+dt>ANIM_TIME)
      choiceAnimTime = ANIM_TIME; else
      choiceAnimTime+=dt;
    } else {
    if(choiceAnimTime<dt)
      choiceAnimTime = 0; else
      choiceAnimTime-=dt;
    }

  if(current.time<=dt){
    current.time = 0;
    if(dlgTrade && !haveToWaitOutput()) {
      startTrade();
      }
    else if(choice.size()==0 && state!=State::Idle && !haveToWaitOutput()) {
      close();
      }
    } else {
    current.time-=dt;
    }

  for(size_t i=0;i<pscreen.size();){
    auto& p=pscreen[i];
    if(p.time<dt){
      pscreen.erase(pscreen.begin()+int(i));
      } else {
      p.time-=dt;
      ++i;
      }
    }

  // update();
  }

void DialogMenu::drawTextMultiline(Painter &p, int x, int y, int w, int h, std::string_view txt, bool isPl) {
  auto sz = processTextMultiline(nullptr,0,0,w,h,txt,isPl);
  y+=std::max(0, (h-sz.h)/2);
  processTextMultiline(&p,x,y,w,h,txt,isPl);
  }

Size DialogMenu::processTextMultiline(Painter* p, int x, int y, int w, int h, std::string_view txt, bool isPl) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  const int   pdd   = int(10*scale);

  auto fnt = Resources::font(scale);
  Size ret = {0,0};
  if(!isPl && other!=nullptr) {
    y += fnt.pixelSize();
    auto txt  = other->displayName();
    auto sz   = fnt.textSize(w,txt.data());
    if(p!=nullptr)
      fnt.drawText(*p,x+(w-sz.w)/2,y,txt.data());
    h     -= int(sz.h);
    ret.w  = std::max(ret.w,sz.w);
    ret.h += sz.h;
    }

  fnt = Resources::font(isPl ? Resources::FontType::Normal : Resources::FontType::Yellow, scale);

  y     += fnt.pixelSize();
  ret.h += fnt.pixelSize();
  if(p!=nullptr) {
    fnt.drawText(*p,x+pdd, y,
                 w-2*pdd, h, txt, Tempest::AlignHCenter);
    }
  auto sz = fnt.textSize(w,txt);
  ret.w  = std::max(ret.w,sz.w);
  ret.h += sz.h;

  return ret;
  }

void DialogMenu::clear() {
  for(auto& i:printMsg)
    i=PScreen();
  pscreen.clear();
  }

void DialogMenu::onWorldChanged() {
  close();
  clear();
  }

bool DialogMenu::isMobsiDialog() const {
  return pl!=nullptr && other==pl && pl->interactive()!=nullptr;
  }

void DialogMenu::dialogCamera(Camera& camera) {
  if(pl && other){
    auto p0 = pl   ->cameraBone();
    auto p1 = other->cameraBone();
    camera.setTarget((p0+p1)*0.5f + Vec3(0,50,0));
    p0 -= p1;

    if(pl==other) {
      // float a = pl->rotation();
      // camera.setSpin(PointF(0,a));
      } else {
      float l = p0.length();
      float a = 0;
      if(curentIsPl) {
        a = other->rotation()-45;
        } else {
        a = pl->rotation()+45;
        }

      camera.setDialogDistance(l);
      const auto speakerHead = (curentIsPl ? pl->cameraBone() : other->cameraBone()) + Vec3(0,52,0);
      camera.setDialogFocus(speakerHead);
      camera.setSpin(PointF(0,a));
      if(camSide!=int(curentIsPl))
        camera.markCut();
      camSide = int(curentIsPl);
      }
    }
  }

void DialogMenu::openPipe(Npc &player, Npc &npc, AiOuputPipe *&out) {
  out    = &pipe;
  pl     = &player;
  other  = &npc;
  state  = State::PreStart;
  }

bool DialogMenu::isNpcInDialog(const Npc* npc) const {
  if(state==State::Idle)
    return false;
  return npc==pl || npc==other || npc==nullptr;
  }

bool DialogMenu::aiOutput(Npc &npc, std::string_view msg) {
  if(&npc!=pl && &npc!=other){
    Log::e("unexpected aiOutput call: ",msg.data());
    return true;
    }

  if(current.time>0)
    return false;
  // the other one may still be saying its line: a voice that streams in (ai_bridge) learns its length late
  if(Npc* said = &npc==pl ? other : pl; said!=nullptr && said->speechLeft()>0)
    return false;

  // the one who spoke before: its hands come to rest
  if(pl==&npc) {
    if(other!=nullptr)
      other->stopDlgAnim(true);
    } else {
    if(pl!=nullptr)
      pl->stopDlgAnim(true);
    }

  current.txt     = GameHost::inst().messageByName(msg);
  current.msgTime = GameHost::inst().messageTime(msg);
  current.time    = current.msgTime + (dlgAnimation ? ANIM_TIME*2 : 0);
  const auto cue  = GameHost::inst().messageAudio(msg);
  const auto line = Resources::loadSpeech(cue);
  currentSnd      = soundDevice.load(line->sound);
  curentIsPl      = (pl==&npc);
  npc.startSpeech(line->lips);  // named as WorldSound::addDlgSound names a line

  currentSnd.play();
  npc.setAiOutputBarrier(current.msgTime,false);
  update();
  return true;
  }

bool DialogMenu::aiPrintScr(Npc& npc, int time, std::string_view msg, int x, int y, std::string_view font) {
  if(current.time>0)
    return false;
  auto& f = Resources::font(font, Resources::FontType::Normal, 1.0);
  GameHost::inst().emitPrintScreen(msg,x,y,time,f);
  return true;
  }

bool DialogMenu::aiClose() {
  if(current.time>0){
    return false;
    }

  choice.clear();
  close();
  state=State::Idle;
  update();
  return true;
  }

bool DialogMenu::isActive() const {
  return (state!=State::Idle) || current.time>0;
  }

bool DialogMenu::hasContent() const {
  return (current.time>0 || choice.size()>0);
  }

bool DialogMenu::onStart(Npc &p, Npc &ot) {
  choice         = ot.dialogChoices(p,except,state==State::PreStart);
  state          = State::Active;
  depth          = 0;
  curentIsPl     = true;
  choiceAnimTime = 0;

  if(choice.size()>0 && choice[0].title.size()==0){
    // important dialog
    onEntry(choice[0]);
    }

  dlgSel=0;
  update();
  return true;
  }

void DialogMenu::printScreen(std::string_view msg, int x, int y, int time, const GthFont &font) {
  if(x>=0 && y>=0) {
    for(auto& sc:pscreen) {
      if(sc.x==x && sc.y==y) {
        sc.txt  = msg;
        sc.font = &font;
        sc.time = uint32_t(time*1000);
        return;
        }
      }
    }
  PScreen e;
  e.txt  = msg;
  e.font = &font;
  e.time = uint32_t(time*1000);
  e.x    = x;
  e.y    = y;
  pscreen.emplace_back(std::move(e));
  update();
  }

void DialogMenu::drawMsg(Tempest::Painter& p, int offsetY) {
  for(size_t i=0;i<MAX_PRINT;++i){
    auto& sc  = printMsg[i];
    if(sc.font==nullptr)
      continue;

    auto& fnt = *sc.font;
    auto  sz  = fnt.textSize(sc.txt);
    int   x   = (w()-sz.w)/2;
    fnt.drawText(p, x, offsetY + int(i*2+1)*sz.h, sc.txt);
    }
  }

void DialogMenu::print(std::string_view msg) {
  if(msg.empty())
    return;

  const float scale = GameHost::inst().widgetInterfaceScale(this);
  for(size_t i=1;i<MAX_PRINT;++i)
    printMsg[i-1u]=printMsg[i];

  remPrint=1500;
  PScreen& e=printMsg[MAX_PRINT-1];
  e.txt  = msg;
  e.font = &Resources::font(scale);
  e.time = remPrint;
  e.x    = -1;
  e.y    = -1;
  update();
  }

void DialogMenu::onDoneText() {
  choice = GameHost::inst().updateDialogChoices(selected,*pl,*other);
  dlgSel = 0;
  if(choice.size()==0){
    if(depth>0) {
      onStart(*pl,*other);
      } else {
      close();
      }
    }
  }

void DialogMenu::close() {
  auto prevPl  = pl;
  auto prevNpc = other;

  pl=nullptr;
  other=nullptr;
  depth=0;
  dlgTrade=false;
  current.time=0;
  choice.clear();
  state=State::Idle;
  currentSnd = SoundEffect();
  update();

  if(prevPl!=nullptr && prevPl==prevNpc){
    auto i = prevPl->interactive();
    if(i!=nullptr)
      prevPl->setInteraction(nullptr);
    }
  if(prevPl){
    prevPl->stopDlgAnim(true);
    }
  if(prevNpc && prevNpc!=prevPl){
    prevNpc->stopDlgAnim(true);
    }
  }

bool DialogMenu::haveToWaitOutput() const {
  if(pl && pl->haveOutput()){
    return true;
    }
  if(other && other->haveOutput()){
    return true;
    }
  return false;
  }

bool DialogMenu::haveToShowSubtitles(bool isPl) const {
  return showSubtitles && (showSubtitlesPlayer || !isPl);
  }

void DialogMenu::startTrade() {
  if(pl!=nullptr && other!=nullptr)
    trade.trade(*pl,*other);
  dlgTrade=false;
  }

void DialogMenu::skipPhrase() {
  if(current.time>0) {
    if(pl!=nullptr)
      pl->setAiOutputBarrier(0,false);
    if(other!=nullptr)
      other->setAiOutputBarrier(0,false);
    // the voice is cut off: so is the mouth
    if(pl!=nullptr)
      pl->stopSpeech();
    if(other!=nullptr)
      other->stopSpeech();
    currentSnd   = SoundEffect();
    current.time = 1;
    }
  }

void DialogMenu::onEntry(const ::DlgChoice &e) {
  if(pl && other) {
    selected = e;
    depth    = 1;
    dlgTrade = e.isTrade;
    except.push_back(e.scriptFn);
    const auto res = GameHost::inst().execDialogChoice(e,*pl,*other);
    if(res.openTrade)
      dlgTrade = true;
    if(res.endDialog) {
      if(dlgTrade || haveToWaitOutput() || current.time > 0) {
        choice.clear();
        depth = 0;
        return;
        }
      close();
      return;
      }

    onDoneText();
    }
  }

void DialogMenu::paintEvent(Tempest::PaintEvent &e) {
  const float scale = GameHost::inst().widgetInterfaceScale(this);
  Painter p(e);

  const auto* reg = GameHost::inst().activeUiRegistry();
  const auto* scr = reg ? reg->findUiScreen("gothic:dialog") : nullptr;
  const modkit::UiThemeDef* theme = (scr != nullptr)
      ? ModUiRenderer::resolveTheme(reg, scr->ownerMod, "dialog", scr->themeId)
      : ModUiRenderer::resolveTheme(reg, {}, "dialog", {});
  const std::string_view locale = ModUiRenderer::defaultLocale();

  const uint64_t da = dlgAnimation ? ANIM_TIME : 0;
  const bool showSub = (current.time > 0 && trade.isOpen() == InventoryMenu::State::Closed &&
                        haveToShowSubtitles(curentIsPl));
  const bool showChoices = (!choice.empty() && trade.isOpen() == InventoryMenu::State::Closed &&
                            (choiceAnimTime > 0 || isChoiceMenuActive()));

  if(showSub || showChoices || choiceAnimTime > 0) {
    if(scr != nullptr && !scr->disabled) {
      modkit::UiScreenDef renderScreen = *scr;
      renderScreen.backTex.clear();
      if(renderScreen.bounds.coordMode == modkit::UiCoordMode::LogicalPx &&
         renderScreen.bounds.w > 0.f && renderScreen.bounds.h > 0.f) {
        const float rw = renderScreen.bounds.w;
        const float rh = renderScreen.bounds.h;
        auto normNodes = [&](auto& self, std::vector<modkit::UiNode>& nodes) -> void {
          for(auto& n : nodes) {
            if(n.rect.hasRect && n.rect.coordMode == modkit::UiCoordMode::LogicalPx) {
              n.rect.x /= rw;
              n.rect.y /= rh;
              n.rect.w /= rw;
              n.rect.h /= rh;
              n.rect.coordMode = modkit::UiCoordMode::Normalized;
              }
            if(!n.children.empty())
              self(self, n.children);
            }
          };
        normNodes(normNodes, renderScreen.root);
        renderScreen.bounds.x = 0.f;
        renderScreen.bounds.y = 0.f;
        renderScreen.bounds.w = 1.f;
        renderScreen.bounds.h = 1.f;
        renderScreen.bounds.coordMode = modkit::UiCoordMode::Normalized;
        }

      ModUiRenderer::UiDataResolver resolver;
      resolver.evalCondition = [&](std::string_view expr, bool& out) -> bool {
        if(expr == "dialog.show_subtitle") { out = showSub; return true; }
        if(expr == "dialog.has_choices")   { out = showChoices; return true; }
        return false;
        };
      resolver.getString = [&](std::string_view key, std::string& out) -> bool {
        if(key == "dialog.subtitle") {
          out = (showSub && current.time > da && current.time < current.msgTime + da)
              ? current.txt
              : std::string{};
          return true;
          }
        if(key == "dialog.pscreen") {
          out.clear();
          return true;
          }
        return false;
        };
      resolver.getDialogChoices = [&](std::string_view, std::vector<ModUiRenderer::DialogChoiceItem>& out) -> bool {
        out.clear();
        out.reserve(choice.size());
        for(size_t i = 0; i < choice.size(); ++i) {
          ModUiRenderer::DialogChoiceItem item;
          item.index    = i;
          item.id       = std::to_string(i);
          item.text     = choice[i].title;
          item.enabled  = true;
          item.selected = (i == dlgSel);
          out.push_back(std::move(item));
          }
        return true;
        };

      ModUiRenderer::PaintContext ctx{
        p, scale, nullptr, nullptr, 0.f, nullptr, nullptr, nullptr, nullptr,
        {}, {}, {}, {}, {}, false, false, theme, reg, locale, &resolver, nullptr
        };

      std::vector<modkit::UiNode> filteredRoot;
      filteredRoot.reserve(renderScreen.root.size());
      for(const auto& node : renderScreen.root) {
        if(!node.enabled || (node.flags & modkit::UiNodeFlag::Disabled) != 0)
          continue;
        if(!ModUiRenderer::evaluateVisibleWhen(ctx, node))
          continue;
        if(node.bind == "dialog.pscreen")
          continue;

        if(node.bind == "dialog.ambient_back") {
          if(showSub && ambient == nullptr && !current.txt.empty()) {
            const Texture2d* ambTex = !node.texture.empty() ? Resources::loadTexture(node.texture) : nullptr;
            if(ambTex == nullptr || ambTex->isEmpty()) {
              // ModUiRenderer renders fallback box only when subtitle is active
              filteredRoot.push_back(node);
              continue;
              }
            filteredRoot.push_back(node);
            }
          continue;
          }

        if(node.bind == "dialog.subtitle") {
          if(!showSub)
            continue;
          const Texture2d* ambTex = !node.texture.empty() ? Resources::loadTexture(node.texture) : ambient;
          if(ambTex == nullptr || ambTex->isEmpty())
            ambTex = ambient;
          if(ambTex != nullptr && !ambTex->isEmpty()) {
            const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w(), h(), scale);
            int dlgW = nr.w;
            int dlgH = nr.h;
            if(current.time > current.msgTime + da) {
              const float k = 1.f - float(current.time - current.msgTime - da) / float(std::max<uint64_t>(1, da));
              dlgW = int(float(dlgW) * k);
              dlgH = int(float(dlgH) * k);
              } else if(current.time < da) {
              const float k = float(current.time) / float(std::max<uint64_t>(1, da));
              dlgW = int(float(dlgW) * k);
              dlgH = int(float(dlgH) * k);
              }
            p.setBrush(*ambTex);
            p.drawRect(nr.x + (nr.w - dlgW) / 2, nr.y + (nr.h - dlgH) / 2, dlgW, dlgH,
                       0, 0, ambTex->w(), ambTex->h());
            if(current.time > da && current.time < current.msgTime + da)
              drawTextMultiline(p, nr.x, nr.y, nr.w, nr.h, current.txt, curentIsPl);
            continue;
            }
          filteredRoot.push_back(node);
          continue;
          }

        if(node.bind == "dialog.choice_back") {
          // DialogChoices already draws its own panel frame/texture cleanly; skip redundant outer frame.
          continue;
          }

        if(node.kind == modkit::UiNodeKind::DialogChoices || node.bind == "dialog.choices") {
          if(!showChoices && choiceAnimTime == 0)
            continue;
          const Texture2d* chTex = !node.texture.empty() ? Resources::loadTexture(node.texture) : nullptr;
          if(chTex == nullptr && theme != nullptr && !theme->disabled && theme->id != "gothic:default" && !theme->panelBackTex.empty())
            chTex = Resources::loadTexture(theme->panelBackTex);
          if(chTex == nullptr)
            chTex = tex;
          if((chTex != nullptr && !chTex->isEmpty()) || (choiceAnimTime < ANIM_TIME && dlgAnimation)) {
            const Rect nr = ModUiRenderer::resolveNodeRect(node, 0, 0, w(), h(), scale);
            const GthFont* hiF = (theme != nullptr && !theme->disabled && !theme->fontHighlight.empty() && theme->id != "gothic:default")
                ? &Resources::font(theme->fontHighlight, Resources::FontType::Hi, scale)
                : nullptr;
            const GthFont* normF = (!node.font.empty())
                ? &Resources::font(node.font, Resources::FontType::Normal, scale)
                : ((theme != nullptr && !theme->disabled && !theme->fontNormal.empty() && theme->id != "gothic:default")
                       ? &Resources::font(theme->fontNormal, Resources::FontType::Normal, scale)
                       : nullptr);
            paintChoice(p, nr.x, nr.y, nr.w, nr.h, chTex, hiF, normF);
            continue;
            }
          filteredRoot.push_back(node);
          continue;
          }

        filteredRoot.push_back(node);
        }
      renderScreen.root = std::move(filteredRoot);

      ModUiRenderer::paintScreen(ctx, renderScreen, 0, 0, w(), h());
      } else {
      const int dw = std::min(w(), int(600 * scale));
      const int dh = int(100 * scale);
      if(showSub) {
        if(ambient != nullptr) {
          int dlgW = dw;
          int dlgH = dh;
          if(current.time > current.msgTime + da) {
            const float k = 1.f - float(current.time - current.msgTime - da) / float(std::max<uint64_t>(1, da));
            dlgW = int(float(dlgW) * k);
            dlgH = int(float(dlgH) * k);
            } else if(current.time < da) {
            const float k = float(current.time) / float(std::max<uint64_t>(1, da));
            dlgW = int(float(dlgW) * k);
            dlgH = int(float(dlgH) * k);
            }
          p.setBrush(*ambient);
          p.drawRect((w() - dlgW) / 2, 20 + (dh - dlgH) / 2, dlgW, dlgH,
                     0, 0, ambient->w(), ambient->h());
          }
        if(current.time > da && current.time < current.msgTime + da)
          drawTextMultiline(p, (w() - dw) / 2, 20, dw, dh, current.txt, curentIsPl);
        }
      paintChoice(p, (w() - dw) / 2, 0, dw, h() - int(20 * scale), tex, nullptr, nullptr);
      }
    }

  for(size_t i=0;i<pscreen.size();++i){
    auto& sc   = pscreen[i];
    auto  fnt  = *sc.font;
    fnt.setScale(GameHost::inst().widgetInterfaceScale(this));

    auto  sz   = fnt.textSize(sc.txt);
    auto  area = this->size();

    int x = sc.x;
    int y = sc.y;
    if(x<0){
      x = (area.w-sz.w)/2;
      } else {
      x = (area.w*x)/100;
      }
    if(y<0){
      y = (area.h-sz.h)/2;
      } else {
      y = ((area.h-sz.h)*y)/100+sz.h;
      }
    fnt.drawText(p, x, y, sc.txt);
    }
  }

void DialogMenu::paintChoice(Painter& p, int rx, int ry, int rw, int rh,
                             const Texture2d* choiceTex, const GthFont* hiFont, const GthFont* normFont) {
  if(choice.size()==0)
    return;

  const float scale    = GameHost::inst().widgetInterfaceScale(this);
  const int   padd     = int(20*scale);
  const int   dw       = std::min(w(), rw > 0 ? rw : int(600*scale));
  const bool  isActive = isChoiceMenuActive();
  const auto& baseFnt  = normFont != nullptr ? *normFont : Resources::dialogFont(scale);

  int  dh = padd*2;
  for(size_t i=0;i<choice.size();++i){
    Size choiceTextSize = baseFnt.textSize(dw-padd, choice[i].title);
    dh += choiceTextSize.h;
    }

  const int y = (ry + rh) - dh;
  const int baseX = rx + (rw - dw) / 2;
  const Texture2d* bgTex = choiceTex != nullptr ? choiceTex : tex;

  if(bgTex!=nullptr && (choiceAnimTime>0 || isActive)) {
    float k    = dlgAnimation ? (float(choiceAnimTime)/float(ANIM_TIME)) : 1.f;
    int   dlgW = int(float(dw)*k);
    int   dlgH = int(float(dh)*k);

    p.setBrush(*bgTex);
    p.drawRect(baseX + (dw-dlgW)/2, y+(dh-dlgH)/2, dlgW, dlgH,
               0, 0, bgTex->w(), bgTex->h());
    }

  if(choiceAnimTime<ANIM_TIME && dlgAnimation)
    return;

  if(!isChoiceMenuActive())
    return;

  int textHeightOffset = padd;
  const auto& hiF = hiFont != nullptr ? *hiFont : Resources::font(Resources::FontType::Hi, scale);
  for(size_t i=0;i<choice.size();++i){
    const auto& fnt = (i == dlgSel) ? hiF : baseFnt;
    Size choiceTextSize = fnt.textSize(dw-padd, choice[i].title);
    fnt.drawText(p, baseX+padd, y+padd+textHeightOffset, dw-padd, 0, choice[i].title, AlignLeft);
    textHeightOffset += choiceTextSize.h;
    }
  }

std::vector<std::string> DialogMenu::entries() const {
  std::vector<std::string> ret;
  if(state==State::Idle || !isChoiceMenuActive())
    return ret;
  for(auto& c : choice)
    ret.push_back(c.title);
  return ret;
  }

bool DialogMenu::pick(size_t i) {
  if(state==State::Idle || !isChoiceMenuActive() || i>=choice.size())
    return false;
  dlgSel = i;
  onSelect();
  return true;
  }

bool DialogMenu::isChoiceMenuActive() const {
  return choice.size()!=0 && current.time==0 && !haveToWaitOutput() && trade.isOpen()==InventoryMenu::State::Closed;
  }

void DialogMenu::onSelect() {
  if(current.time>0 || haveToWaitOutput()){
    return;
    }

  if(dlgSel<choice.size()) {
    onEntry(choice[dlgSel]);
    choiceAnimTime = dlgAnimation ? ANIM_TIME : 0;
    }
  }

void DialogMenu::mouseDownEvent(MouseEvent &event) {
  if(state==State::Idle || trade.isOpen()!=InventoryMenu::State::Closed){
    event.ignore();
    return;
    }

  if(event.button==MouseEvent::ButtonLeft) {
    onSelect();
    }
  if(event.button==MouseEvent::ButtonRight) {
    skipPhrase();
    }
  }

void DialogMenu::mouseWheelEvent(MouseEvent &e) {
  if(state==State::Idle || trade.isOpen()!=InventoryMenu::State::Closed){
    e.ignore();
    return;
    }

  if(e.delta>0)
    dlgSel--;
  if(e.delta<0)
    dlgSel++;
  dlgSel = (dlgSel+choice.size())%std::max<size_t>(choice.size(),1);
  update();
  }

void DialogMenu::keyDownEvent(KeyEvent &e) {
  if(state==State::Idle || trade.isOpen()!=InventoryMenu::State::Closed){
    e.ignore();
    return;
    }

  if(e.key==Event::K_Return){
    onSelect();
    return;
    }
  if(e.key==Event::K_W || e.key==Event::K_S || e.key==Event::K_Up || e.key==Event::K_Down || e.key==Event::K_ESCAPE){
    if(e.key==Event::K_W || e.key==Event::K_Up){
      dlgSel--;
      }
    if(e.key==Event::K_S || e.key==Event::K_Down){
      dlgSel++;
      }
    if(e.key==Event::K_ESCAPE){
      skipPhrase();
      }
    dlgSel = (dlgSel+choice.size())%std::max<size_t>(choice.size(),1);
    update();
    return;
    }
  e.ignore();
  }

void DialogMenu::keyUpEvent(KeyEvent &event) {
  if(state==State::Idle && current.time>0){
    event.ignore();
    return;
    }
  }

