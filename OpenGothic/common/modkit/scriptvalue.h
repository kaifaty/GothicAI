#pragma once

#include "scalarvalue.h"
#include "utils/utf8.h"

#include <lua.h>
#include <lualib.h>

#include <cmath>

namespace modkit::detail {

// Luau strings can contain arbitrary bytes; fields exported as UI text or JSON are UTF-8.
inline std::string_view checkedText(lua_State* L, int index) {
  size_t size = 0;
  const char* bytes = luaL_checklstring(L, index, &size);
  const std::string_view text(bytes, size);
  if(!GothicText::valid(text))
    luaL_error(L, "expected valid UTF-8 text");
  return text;
  }

inline void pushPropValue(lua_State* L, const ItemPropValue& v) {
  switch(v.index()) {
    case 0:
      lua_pushnumber(L, double(std::get<int64_t>(v)));
      break;
    case 1:
      lua_pushnumber(L, std::get<double>(v));
      break;
    case 2:
      lua_pushboolean(L, std::get<bool>(v) ? 1 : 0);
      break;
    case 3: {
      const auto& s = std::get<std::string>(v);
      lua_pushlstring(L, s.data(), s.size());
      break;
      }
    }
  }

inline bool readLuaPropValue(lua_State* L, int idx, ItemPropValue& out) {
  const int t = lua_type(L, idx);
  if(t == LUA_TBOOLEAN) {
    out = (lua_toboolean(L, idx) != 0);
    return true;
    }
  if(t == LUA_TNUMBER) {
    const double d = lua_tonumber(L, idx);
    if(!std::isfinite(d))
      return false;
    const double truncated = std::trunc(d);
    if(truncated == d && d >= -9007199254740992.0 && d <= 9007199254740992.0)
      out = int64_t(truncated); else
      out = d;
    return true;
    }
  if(t == LUA_TSTRING) {
    out = std::string(checkedText(L, idx));
    return true;
    }
  return false;
  }

inline std::string popLuaError(lua_State* L, int status = LUA_ERRRUN) {
  if(lua_gettop(L) == 0)
    return status == LUA_ERRMEM ? std::string("not enough memory") : std::string("unknown Luau error");
  std::string out;
  if(lua_type(L, -1) == LUA_TSTRING) {
    size_t len = 0;
    const char* msg = lua_tolstring(L, -1, &len);
    const std::string_view text(msg, len);
    out.reserve(len);
    for(size_t offset = 0; offset < text.size();)
      GothicText::append(out, GothicText::next(text, offset));
    } else {
    out = status == LUA_ERRMEM ? std::string("not enough memory") : std::string("non-string Luau error");
    }
  lua_pop(L, 1);
  return out;
  }

} // namespace modkit::detail
