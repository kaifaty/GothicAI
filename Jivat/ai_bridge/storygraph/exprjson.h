#pragma once

#include "expr.h"
#include "program.h"

#include <rapidjson/document.h>

#include <string>

namespace storygraph {

std::string toJson(const ExprP& e);

// An expression in the JSON form the converter writes (server/src/gothic_ai/gamedata/storygraph.py describes it):
// ["&&", ["==", ["var", "MIS_X"], ["int", 1]], ["call", "NPC_KNOWSINFO", ["inst", "OTHER"], ["sym", "DIA_X"]]].
// Names may be in any case; whether they exist is found out when the expression is evaluated.
// nullptr and `error` if the form is wrong.
ExprP readExpr(const rapidjson::Value& v, std::string& error);

// Steps in the JSON form toJson(Program) writes (program.h), plus what the director writes: {"do":"say",
// "speaker":"self"|"other","line":"DIA_X_15_00"} or with "text" (UTF-8) for a line of its own. Expressions are
// taken as written, nothing folded: they run as the program says (an `&&` of more terms is computed as the
// compiler builds it, left to right). `returns`: the function returns a value. Names are not looked up here.
// Stock catalogs written before AI_OUTPUT declared its line encoding use the original DAT keys.
// A program with `error` if the form is wrong.
Program readProgram(const rapidjson::Value& steps, bool returns, bool stockDat = false);

// Recover the original resource bytes from ident(), preserving case. Empty for an unrepresentable name.
std::string resourceName(std::string_view utf8);

// Recover the original DAT symbol bytes from ident()'s U+00xx representation; uppercase ASCII letters.
std::string symbolName(std::string_view utf8);

}
