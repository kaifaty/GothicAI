#include "frontmenu.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "game/gamehost.h"
#include "settings.h"
#include "ui/menubackdrop.h"

using namespace Tempest;
using modkit::UiNodeKind;
using modkit::UiSelectActionKind;

namespace {

constexpr std::string_view Column = "column";
constexpr float            TitleSize = 28, TitleSpacing = 0.08f; // of a window

std::string_view layout(const SystemScreens::State& st) {
  const auto* scr = SystemScreens::findScreen(st.screenId);
  return scr!=nullptr ? std::string_view(scr->layoutOutgame) : std::string_view();
  }

// the fields of a save beside the list (FrontMenu::details)
bool isSaveField(const SystemScreens::Item& it) {
  constexpr std::string_view Prefix = "MENUITEM_LOADSAVE_";
  constexpr std::string_view Fields[] = {"THUMBPIC","LEVELNAME","LEVELNAME_VALUE","DATETIME","DATETIME_VALUE",
                                         "GAMETIME","GAMETIME_VALUE","PLAYTIME_VALUE"};
  return it.name.starts_with(Prefix) && std::ranges::find(Fields,std::string_view(it.name).substr(Prefix.size()))!=std::end(Fields);
  }

bool has(const modkit::UiNode& n, uint32_t flag) {
  return (n.flags & flag)!=0;
  }

bool isShown(const SystemScreens::Item& it) {
  return it.visible && !it.isNestedChild && !it.parentHidden && !it.name.empty() && !SystemScreens::isHidden(it.node) &&
         SystemScreens::isVisibleNow(it.node);
  }

bool isLabel(const SystemScreens::Item& it) {
  return it.node.kind==UiNodeKind::Text || it.node.kind==UiNodeKind::Button;
  }

// A label without a text is a picture: the registry takes a screen out of its layout when a mod changes one.
bool isBlank(const SystemScreens::Item& it) {
  return isLabel(it) && (it.hasTextOverride ? it.textOverride : it.node.text).empty();
  }

const modkit::UiSelectAction* action(const modkit::UiNode& n, UiSelectActionKind kind) {
  for(const auto& a:n.onSelectActions)
    if(a.kind==kind)
      return &a;
  return nullptr;
  }

bool loadsGame(const modkit::UiNode& n) {
  return std::ranges::any_of(n.onSelectActions,[](const auto& a) {
    return a.kind==UiSelectActionKind::SaveGameLoad || a.arg=="SAVEGAME_LOAD";
    });
  }

std::string_view trim(std::string_view s) {
  while(!s.empty() && s.front()==' ')
    s.remove_prefix(1);
  while(!s.empty() && s.back()==' ')
    s.remove_suffix(1);
  return s;
  }

// "    - Quick save -    "
std::string_view plain(std::string_view s) {
  s = trim(s);
  if(s.size()>4 && s.front()=='-' && s.back()=='-' && s!="---")
    s = trim(s.substr(1,s.size()-2));
  return s;
  }

struct Range {
  float lo = 0, hi = 1;
  };

Range rangeOf(const modkit::UiNode& n) {
  Range r;
  r.lo = std::isfinite(n.minVal) ? n.minVal : 0.f;
  r.hi = (std::isfinite(n.maxVal) && n.maxVal>r.lo) ? n.maxVal : r.lo+1.f;
  return r;
  }

}

bool FrontMenu::supports(State& st) {
  if(GameHost::inst().isInGame() || st.diary || st.items.empty() || layout(st).empty() || FrontFont::get()==nullptr)
    return false;
  const auto page = read(st,layout(st));
  if(!page.whole)
    return false;
  if(page.heading!=nullptr &&
     FrontFont::get()->width({TitleSize,TitleSize*TitleSpacing},SystemScreens::displayText(st,*page.heading))>windowWidth(page)-80)
    return false;
  return std::ranges::all_of(st.items,[](const Item& it) {
    switch(it.node.kind) {
      case UiNodeKind::Text:
      case UiNodeKind::Button:
      case UiNodeKind::Slider:
      case UiNodeKind::ChoiceBox:
      case UiNodeKind::Input:
      case UiNodeKind::KeyBind:
        return !it.isNestedChild && it.node.rect.coordMode==modkit::UiCoordMode::Gothic8192;
      default:
        return false;
      }
    });
  }

bool FrontMenu::placesAll(const State& st, std::string_view layout) {
  return read(st,layout).whole;
  }

FrontMenu::Page FrontMenu::read(const State& st, std::string_view layout) {
  Page   ret;
  size_t first = st.items.size(); // the first row
  for(size_t i=0; i<st.items.size(); ++i) {
    const auto& it = st.items[i];
    if(!isShown(it) || !has(it.node,modkit::UiNodeFlag::Selectable))
      continue;
    first = std::min(first,i);
    Row row;
    row.item = i;
    if(has(it.node,modkit::UiNodeFlag::Effects) && i+1<st.items.size()) {
      const auto& next = st.items[i+1];
      if(!has(next.node,modkit::UiNodeFlag::Selectable) && next.node.kind!=UiNodeKind::Text)
        row.value = &next;
      }
    if(const auto* run = action(it.node,UiSelectActionKind::ExecuteCommands); run!=nullptr && run->arg.starts_with("RUN "))
      for(const auto& to:st.items)
        if(to.name==trim(std::string_view(run->arg).substr(4)))
          row.value = &to;
    ret.values |= row.value!=nullptr;
    ret.saves  |= loadsGame(it.node);
    ret.whole  &= row.value!=nullptr ? layout!=Column && !isLabel(*row.value) : isLabel(it) || loadsGame(it.node);
    const bool back = layout!=Column && action(it.node,UiSelectActionKind::Back)!=nullptr;
    (back ? ret.buttons : ret.rows).push_back(row);
    }
  if(ret.rows.size()==1 && ret.buttons.size()==1 && !ret.values && !ret.saves) { // a question: yes and no
    ret.buttons.insert(ret.buttons.begin(),ret.rows.front());
    ret.rows.clear();
    }
  for(size_t i=0; i<st.items.size(); ++i) {
    const auto& it = st.items[i];
    if(!isShown(it) || has(it.node,modkit::UiNodeFlag::Selectable) || isBlank(it) || (ret.saves && isSaveField(it)) ||
       std::ranges::any_of(ret.rows,[&](const Row& r) { return r.value==&it; }))
      continue;
    if(layout!=Column && ret.heading==nullptr && it.node.kind==UiNodeKind::Text && i<first)
      ret.heading = &it; else
      ret.whole   = false;
    }
  return ret;
  }

int FrontMenu::windowWidth(const Page& page) {
  if(page.rows.empty() || (!page.values && !page.saves))
    return 420;
  return page.saves ? 1000 : 820;
  }

std::string FrontMenu::title(State& st, const Page& page) {
  auto ret = page.heading!=nullptr ? SystemScreens::displayText(st,*page.heading) : std::string();
  return ret.empty() ? opener(st) : ret;
  }

// The text of the row that opens this screen.
std::string FrontMenu::opener(const State& st) {
  std::vector<std::string> todo = {SystemScreens::canonicalId(GameHost::inst().menuMainName())};
  for(size_t i=0; i<todo.size() && i<16; ++i) {
    const auto* scr = SystemScreens::findScreen(todo[i]);
    if(scr==nullptr)
      continue;
    for(const auto& n:scr->root)
      if(const auto* open = action(n,UiSelectActionKind::StartMenu)) {
        const auto id = SystemScreens::canonicalId(open->arg);
        if(id==st.screenId)
          return SystemScreens::localized(n.text);
        if(std::ranges::find(todo,id)==todo.end())
          todo.push_back(id);
        }
    }
  return {};
  }

void FrontMenu::paint(State& st, Painter& p, int w, int h) {
  // a rem of the page: the height of the screen decides, a narrow window makes everything smaller
  draw.setScale(std::max(0.4f,std::min(float(h)/1080.f,float(w)/1200.f)));
  hits.clear();

  if(const float dark = MenuBackdrop::darkness(); dark>0.f)
    draw.fill(p,0,0,w,h,Color(FrontDraw::Dark.r(),FrontDraw::Dark.g(),FrontDraw::Dark.b(),dark));
  draw.shade(p,w,h);

  const auto page = read(st,layout(st));
  if(layout(st)==Column)
    column(st,page,p,h); else
    window(st,page,p,w,h);
  }

void FrontMenu::column(State& st, const Page& page, Painter& p, int h) {
  const int x = draw.px(150), width = draw.px(420);
  text(p,style(84,0.06f),x,draw.px(240),draw.px(84),SystemScreens::localized(SystemScreens::findScreen(st.screenId)->title),FrontDraw::Text);

  const int leaf = draw.px(FrontDraw::Leaf);
  draw.leaf(p,x,draw.px(356));
  draw.fade(p,x+leaf+draw.px(10),draw.px(356)+leaf/2,width-leaf-draw.px(10),true);

  int        y    = draw.px(430);
  const int  line = std::max(1,std::min(draw.px(62),(h-y-draw.px(30))/std::max(1,int(page.rows.size()))));
  const auto fnt  = style(std::min(28.f,float(line)/draw.scale()*0.46f),0.06f);
  for(const auto& row:page.rows) {
    const auto& it     = st.items[row.item];
    const bool  on     = SystemScreens::isEnabled(it.node);
    const bool  chosen = on && st.curItem==row.item;
    Color       color  = chosen ? FrontDraw::Gold : FrontDraw::Text;
    if(!on)
      color = Color(FrontDraw::TextDim.r(),FrontDraw::TextDim.g(),FrontDraw::TextDim.b(),0.5f);
    if(chosen)
      draw.diamond(p,x+draw.px(8.5f),y+line/2+draw.px(1));
    text(p,fnt,x+(chosen ? draw.px(30) : 0),y,line,SystemScreens::displayText(st,it),color);
    if(on)
      hits.push_back({row.item,0,0,false,Rect(x,y,draw.px(352),line)});
    y += line;
    }
  }

void FrontMenu::window(State& st, const Page& page, Painter& p, int w, int h) {
  const int  rows     = int(page.rows.size());
  const bool question = rows==0;
  const bool plainRows= !page.values && !page.saves;
  const int  width    = draw.px(float(windowWidth(page)));
  const int  head     = draw.px(87), foot = draw.px(question ? 80 : 114);
  const int  room     = std::max(1,h-draw.px(110)-head-foot);
  const int  line     = std::min(draw.px(plainRows ? 54 : page.saves ? 34 : 56),room/std::max(1,rows));
  const float size    = std::min(plainRows ? 22.f : 18.f,float(line)/draw.scale()*0.58f);

  Rect win(0,0,width,head+rows*line+foot);
  win.x = (w-win.w)/2;
  win.y = (h-win.h)/2;
  draw.window(p,win);

  const auto big  = style(TitleSize,TitleSpacing);
  const auto name = FrontFont::get()->elide(big,title(st,page),win.w-draw.px(80));
  text(p,big,win.x+(win.w-FrontFont::get()->width(big,name))/2,win.y+draw.px(16),draw.px(39),name,FrontDraw::Text);
  draw.divider(p,win,win.y+draw.px(61));

  const int margin = draw.px(page.saves ? 40 : 56);
  Rect      row(win.x+margin,win.y+head,page.saves ? draw.px(500) : win.w-2*margin,line);
  if(page.saves) {
    const int x = row.x+row.w+draw.px(40);
    details(st,p,Rect(x,row.y,win.x+win.w-margin-x,rows*line));
    }
  for(const auto& i:page.rows) {
    const auto& it     = st.items[i.item];
    const bool  on     = SystemScreens::isEnabled(it.node);
    const bool  chosen = on && st.curItem==i.item;
    if(chosen)
      draw.band(p,row);
    if(on)
      hits.push_back({i.item,0,0,false,row});
    if(page.saves && loadsGame(it.node))
      save(st,i,p,row,size);
    else {
      const auto fnt = style(size,plainRows ? 0.06f : 0.f);
      const auto txt = FrontFont::get()->elide(fnt,SystemScreens::displayText(st,it),plainRows ? row.w : draw.px(i.value ? 330 : 700));
      const int  x   = plainRows ? row.x+(row.w-FrontFont::get()->width(fnt,txt))/2 : row.x;
      text(p,fnt,x,row.y,line,txt,!on ? FrontDraw::TextDim : chosen ? FrontDraw::Gold : FrontDraw::Text);
      if(i.value!=nullptr)
        value(st,i,p,row,size);
      }
    if(!plainRows)
      draw.fill(p,row.x,row.y+row.h-std::max(1,draw.px(1)),row.w,std::max(1,draw.px(1)),FrontDraw::LineLow);
    row.y += line;
    }

  int y = win.y+head+rows*line;
  if(!question) {
    const auto* sel = st.ctrlInput!=nullptr ? st.ctrlInput : SystemScreens::selectedItem(st);
    const auto  fnt = style(16);
    if(sel!=nullptr && !sel->node.title.empty()) {
      const auto tip = FrontFont::get()->elide(fnt,SystemScreens::localized(sel->node.title),win.w-draw.px(40));
      text(p,fnt,win.x+(win.w-FrontFont::get()->width(fnt,tip))/2,y+draw.px(12),draw.px(22),tip,FrontDraw::TextDim);
      }
    y += draw.px(34);
    }
  buttons(st,page,p,win.x+win.w/2,y+draw.px(20));
  }

void FrontMenu::buttons(State& st, const Page& page, Painter& p, int middle, int y) {
  const auto  fnt = style(16,0.08f);
  const auto* f   = FrontFont::get();
  const int   gap = draw.px(22), h = draw.px(FrontDraw::ButtonHeight);
  int         all = -gap;
  for(const auto& i:page.buttons)
    all += f->width(fnt,SystemScreens::displayText(st,st.items[i.item]))+draw.px(48)+gap;
  int x = middle-all/2;
  for(const auto& i:page.buttons) {
    const auto txt    = SystemScreens::displayText(st,st.items[i.item]);
    const bool chosen = st.curItem==i.item;
    const Rect r(x,y,f->width(fnt,txt)+draw.px(48),h);
    draw.button(p,r,chosen);
    text(p,fnt,r.x+draw.px(24),r.y,r.h,txt,chosen ? FrontDraw::Gold : FrontDraw::Text);
    hits.push_back({i.item,0,0,false,r});
    x += r.w+gap;
    }
  }

void FrontMenu::value(State& st, const Row& row, Painter& p, const Rect& r, float size) {
  const auto& it    = *row.value;
  const auto* f     = FrontFont::get();
  const auto  fnt   = style(size);
  const int   right = r.x+r.w, mid = r.y+r.h/2;

  if(it.node.kind==UiNodeKind::Slider) {
    const auto  range = rangeOf(it.node);
    const float v     = Settings::exists() ? Settings::getF(it.node.onChange,it.node.onChgAction) : range.lo;
    const float k     = std::clamp((v-range.lo)/(range.hi-range.lo),0.f,1.f);
    const Rect  bar(r.x+draw.px(250),r.y,r.w-draw.px(250+74),r.h);
    const int   t = std::max(1,draw.px(2)), at = int(std::lround(float(bar.w)*k));
    draw.fill(p,bar.x,mid-t/2,bar.w,t,FrontDraw::LineLow);
    draw.fill(p,bar.x,mid-t/2,at,   t,FrontDraw::LineHigh);
    draw.diamond(p,bar.x+at,mid);
    const auto num = std::to_string(int(std::lround(k*100.f)))+" %";
    const auto sm  = style(16);
    text(p,sm,right-f->width(sm,num),r.y,r.h,num,FrontDraw::Text);
    hits.push_back({row.item,size_t(row.value-st.items.data()),0,true,bar});
    return;
    }

  if(it.node.kind==UiNodeKind::ChoiceBox) {
    const auto txt  = SystemScreens::displayText(st,it);
    const bool many = SystemScreens::choiceCount(it)>1;
    const auto sign = style(size*1.33f);
    const int  aw   = f->width(sign,"›")+draw.px(28), vw = std::max(draw.px(176),f->width(fnt,txt));
    const int  x    = right-aw-vw;
    text(p,fnt,x+(vw-f->width(fnt,txt))/2,r.y,r.h,txt,FrontDraw::Text);
    if(many) {
      text(p,sign,right-aw+draw.px(14),r.y,r.h,"›",FrontDraw::LineHigh);
      text(p,sign,x-aw+draw.px(14),    r.y,r.h,"‹",FrontDraw::LineHigh);
      hits.push_back({row.item,0,+1,false,Rect(right-aw,r.y,aw,r.h)});
      hits.push_back({row.item,0,-1,false,Rect(x-aw,r.y,aw,r.h)});
      }
    return;
    }

  // a key
  const bool wait = st.ctrlInput==&it;
  const std::string txt = wait ? std::string("…") : SystemScreens::keyText(it);
  const auto shown = f->elide(fnt,txt,r.w-draw.px(340));
  text(p,fnt,right-f->width(fnt,shown),r.y,r.h,shown,wait ? FrontDraw::Gold : FrontDraw::Text);
  }

void FrontMenu::save(State& st, const Row& row, Painter& p, const Rect& r, float size) {
  const auto& it     = st.items[row.item];
  const auto  fnt    = style(size);
  const auto  full   = SystemScreens::displayText(st,it);
  const auto  name   = plain(full);
  const bool  empty  = name=="---" || name.empty();
  const bool  chosen = st.curItem==row.item;
  const auto  digits = it.name.find_last_not_of("0123456789")+1;
  if(digits<it.name.size() && it.name.substr(digits)!="0")
    text(p,style(size*0.88f),r.x+draw.px(6),r.y,r.h,std::string_view(it.name).substr(digits),FrontDraw::TextDim);
  const Color color = !it.savCompatible ? FrontDraw::Danger : chosen ? FrontDraw::Gold : empty ? FrontDraw::TextDim : FrontDraw::Text;
  const int   x     = r.x+draw.px(44);
  text(p,fnt,x,r.y,r.h,FrontFont::get()->elide(fnt,empty ? "—" : name,r.x+r.w-x),color);
  }

// The picture of the chosen save and what the header tells about it.
void FrontMenu::details(State& st, Painter& p, const Rect& r) {
  auto find = [&](std::string_view name) -> const Item* {
    for(const auto& i:st.items)
      if(i.name==name)
        return &i;
    return nullptr;
    };
  const auto* thumb = find("MENUITEM_LOADSAVE_THUMBPIC");
  Rect        pic(r.x,r.y+draw.px(6),r.w,r.w*3/4);
  const bool  shown = thumb!=nullptr && thumb->img!=nullptr && !thumb->img->isEmpty();
  if(shown)
    pic.h = std::min(pic.w*int(thumb->img->h())/std::max(1,int(thumb->img->w())),r.h/2);
  draw.fill(p,pic.x,pic.y,pic.w,pic.h,FrontDraw::Slot);
  if(shown) {
    p.setBrush(Brush(*thumb->img,Painter::NoBlend));
    p.drawRect(pic.x,pic.y,pic.w,pic.h,0,0,thumb->img->w(),thumb->img->h());
    }
  draw.frame(p,pic,FrontDraw::Line);

  int y = pic.y+pic.h+draw.px(20);
  auto line = [&](std::string_view label, std::string_view field) {
    const auto* a = find(label);
    const auto* b = find(field);
    if(b==nullptr || !b->hasTextOverride || b->textOverride.empty())
      return;
    const auto fnt = style(16);
    if(a!=nullptr)
      text(p,fnt,r.x,y,draw.px(28),SystemScreens::displayText(st,*a),FrontDraw::TextDim);
    text(p,fnt,r.x+r.w-FrontFont::get()->width(fnt,b->textOverride),y,draw.px(28),b->textOverride,FrontDraw::Text);
    y += draw.px(30);
    };
  line("MENUITEM_LOADSAVE_LEVELNAME","MENUITEM_LOADSAVE_LEVELNAME_VALUE");
  line("MENUITEM_LOADSAVE_DATETIME", "MENUITEM_LOADSAVE_DATETIME_VALUE");
  line("MENUITEM_LOADSAVE_GAMETIME", "MENUITEM_LOADSAVE_GAMETIME_VALUE");
  line("",                           "MENUITEM_LOADSAVE_PLAYTIME_VALUE");
  }

const FrontMenu::Hit* FrontMenu::at(const Point& pos) const {
  const Hit* ret = nullptr;
  for(const auto& i:hits) // an arrow or a bar comes after its row
    if(i.rect.contains(pos,true))
      ret = &i;
  return ret;
  }

void FrontMenu::slide(State& st, const Hit& bar, int x) {
  if(bar.value>=st.items.size() || !Settings::exists())
    return;
  const auto& n     = st.items[bar.value].node;
  const auto  range = rangeOf(n);
  const float k     = std::clamp(float(x-bar.rect.x)/float(std::max(1,bar.rect.w)),0.f,1.f);
  const float v     = modkit::quantizeSliderValue(range.lo,range.hi,std::isfinite(n.step) ? n.step : 0.f,range.lo+k*(range.hi-range.lo));
  Settings::setF(n.onChange,n.onChgAction,v);
  }
