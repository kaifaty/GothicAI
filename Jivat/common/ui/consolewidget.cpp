#include "consolewidget.h"

#include <Tempest/Painter>
#include <Tempest/UiOverlay>
#include <Tempest/Application>

#include "mainwindow.h"
#include "utils/gthfont.h"
#include "utils/utf8.h"
#include "resources.h"
#include "gothic.h"
#include "build.h"

using namespace Tempest;

struct ConsoleWidget::Overlay : public Tempest::UiOverlay {
  ConsoleWidget& owner;

  Overlay(ConsoleWidget& owner):owner(owner){}

  void mouseDownEvent(MouseEvent& e) override {
    e.accept();
    }

  void mouseMoveEvent(MouseEvent& e) override {
    e.accept();
    }

  void mouseWheelEvent(MouseEvent& e) override {
    e.accept();
    }

  void paintEvent(PaintEvent&) override {
    }

  void keyDownEvent(Tempest::KeyEvent& e) override {
    owner.keyDownEvent(e);
    e.accept();
    }

  void textInputEvent(TextInputEvent& e) override { owner.textInputEvent(e); }

  void keyRepeatEvent(Tempest::KeyEvent& e) override {
    owner.keyRepeatEvent(e);
    e.accept();
    }

  void keyUpEvent(Tempest::KeyEvent& e) override {
    owner.keyUpEvent(e);
    e.accept();
    }

  void closeEvent(Tempest::CloseEvent& e) override {
    e.ignore();
    }
  };

ConsoleWidget::ConsoleWidget(const MainWindow& owner)
  :mainWindow(owner) {
  updateSizeHint();

  setMargins(Margin(8,8,8,8));
  setSizePolicy(Fixed);

  log.emplace_back(appBuild);
  log.emplace_back("");

  closeSk = Shortcut(*this,Event::M_NoModifier,Event::K_F2);
  closeSk.onActivated.bind(this,&ConsoleWidget::close);

  background = Resources::loadTexture("CONSOLE.TGA");

  marvin.print.bind(this,&ConsoleWidget::printLine);
  }

ConsoleWidget::~ConsoleWidget() {
  close();
  }

void ConsoleWidget::close() {
  if(overlay==nullptr)
    return;
  Tempest::UiOverlay* ov = overlay;
  overlay = nullptr;

  setVisible(false);
  CloseEvent e;
  this->closeEvent(e);

  ov->takeWidget(this);
  delete ov;
  }

int ConsoleWidget::exec() {
  if(overlay==nullptr){
    overlay = new Overlay(*this);

    SystemApi::addOverlay(std::move(overlay));
    overlay->setLayout(Vertical);
    overlay->addWidget(this);
    overlay->addWidget(new Widget());
    }

  updateSizeHint();
  setVisible(true);
  while(overlay && Application::isRunning()) {
    Application::processEvents();
    }
  return 0;
  }

void ConsoleWidget::paintEvent(PaintEvent& e) {
  Painter p(e);
  if(background!=nullptr)
    p.setBrush(*background);
  p.drawRect(0,0,w(),h(),
             0,0,p.brush().w(),p.brush().h());

  const float scale = Gothic::interfaceScale(&mainWindow);
  auto& fnt = Resources::font(scale);
  int   y   = h() - margins().bottom;

  for(size_t i=log.size(); i>0;) {
    --i;
    fnt.drawText(p, margins().left, y, log[i]);
    y-=fnt.pixelSize();
    if(i+1==log.size()) {
      int x = margins().left + fnt.textSize(log[i].data(),log[i].data()+cursPos).w;
      float a = float(Application::tickCount()%2000)/2000.f;
      p.setBrush(Color(1,1,1,a));
      p.drawRect(x,y,1,fnt.pixelSize());
      update();
      }
    if(y<0)
      break;
    }
  }

void ConsoleWidget::keyDownEvent(KeyEvent& e) {
  if(Event::K_F1<=e.key && e.key<=Event::K_F12) {
    e.ignore();
    return;
    }

  if(e.key==Event::K_ESCAPE) {
    close();
    }

  if(e.key==Event::K_Left) {
    cursPos = GothicText::prevGrapheme(log.back(),cursPos);
    return;
    }
  if(e.key==Event::K_Right) {
    cursPos = GothicText::nextGrapheme(log.back(),cursPos);
    return;
    }
  if(e.key==Event::K_Up) {
    histPos++;
    if(histPos<cmdHist.size()) {
      if(histPos==0)
        currCmd = log.back();
      log.back() = cmdHist[cmdHist.size()-1-histPos];
      cursPos    = log.back().size();
      }
    else {
      histPos = size_t(cmdHist.size()-1);
      }
    return;
    }
  if(e.key==Event::K_Down) {
    if(histPos==size_t(-1))
      return;
    histPos--;
    if(histPos<cmdHist.size())
      log.back() = cmdHist[cmdHist.size()-1-histPos];
    else
      log.back() = currCmd;
    cursPos = log.back().size();
    return;
    }

  if(e.key==Event::K_C && (e.modifier&Event::M_Command)==Event::M_Command) {
    log.emplace_back("");
    cursPos = 0;
    currCmd = "";
    histPos = size_t(-1);
    return;
    }

  if(e.key==Event::K_Back) {
    if(0<cursPos && cursPos<=log.back().size()) {
      const size_t start = GothicText::prevGrapheme(log.back(),cursPos);
      log.back().erase(start,cursPos-start);
      cursPos = start;
      alignCursorAfterEdit();
      }
    return;
    }
  if(e.key==Event::K_Delete) {
    if(log.back().size()>cursPos) {
      log.back().erase(cursPos,GothicText::nextGrapheme(log.back(),cursPos)-cursPos);
      alignCursorAfterEdit();
      }
    return;
    }
  if(e.key==Event::K_Tab) {
    if(log.back().size()>0 && marvin.autoComplete(log.back()))
      cursPos = log.back().size();
    return;
    }
  if(e.key==Event::K_Return) {
    if(log.back().size()>0) {
      const auto   cmd   = log.back();
      const size_t cmdId = log.size()-1;
      cmdHist.emplace_back(cmd);
      log.push_back("");
      if(!marvin.exec(cmd) && cmdId<log.size()) {
        log[cmdId] = "Unknown command : " + cmd;
        }
      cursPos = 0;
      currCmd = "";
      histPos = size_t(-1);
      }
    }
  }

void ConsoleWidget::textInputEvent(TextInputEvent& e) {
  log.back().insert(cursPos,e.text);
  cursPos += e.text.size();
  alignCursorAfterEdit();
  update();
  }

void ConsoleWidget::alignCursorAfterEdit() {
  // Insertion or removal can join clusters on either side of the edit.
  if(cursPos!=log.back().size() && cursPos!=0)
    cursPos = GothicText::nextGrapheme(log.back(),GothicText::prevGrapheme(log.back(),cursPos));
  }

void ConsoleWidget::keyRepeatEvent(KeyEvent& e) {
  keyDownEvent(e);
  }

void ConsoleWidget::printLine(std::string_view s) {
  auto cmd = std::move(log.back());
  log.back() = s;
  log.emplace_back(std::move(cmd));
  }

void ConsoleWidget::updateSizeHint() {
  const float scale = Gothic::interfaceScale(this);
  setSizeHint(int(1024*scale), int(256*scale));
  }


