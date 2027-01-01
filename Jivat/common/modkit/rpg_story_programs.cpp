#include "rpg_story_programs.h"

#include "contentregistry.h"
#include "modgamerules.h"
#include "modkit/modhooks.h"
#include "modhost.h"
#include "modkit_text.h"
#include "rpg_rules.h"
#include "worldadapter.h"

#include "basestore.h"
#include "game/definitions/basescripts.h"
#include "game/definitions/dialoginfodata.h"
#include "game/definitions/menurecord.h"
#include "game/gamehost.h"
#include "game/serialize.h"
#include "resources.h"
#include "storygraph/exprjson.h"
#include "storygraph/vocab.h"
#include "utils/codepage.h"
#include "utils/hotpath.h"
#include "world/aiqueue.h"
#include "world/objects/item.h"
#include "world/objects/npc.h"
#include "world/world.h"
#include "world/worldsaveitemindex.h"

#include <rapidjson/document.h>
#include <Tempest/Log>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cstring>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace modkit {

namespace {

using namespace storygraph;

#include "world/records/storyrecordfields.h"

template<auto Member, class Record>
decltype(auto) recordElement(Record& record, size_t index) {
  auto& field = record.*Member;
  if constexpr(std::is_array_v<std::remove_reference_t<decltype(field)>>)
    return (field[index]);
  else
    return (field);
  }

template<class Record>
struct RecordField {
  size_t            size = 0;
  NativeValue::Type type = NativeValue::Int;
  NativeValue (*read)(const Record&, size_t) = nullptr;
  void (*write)(Record&, size_t, const NativeValue&) = nullptr;
  };

template<class Record, auto Member>
RecordField<Record> recordFieldDescriptor() {
  using Field = std::remove_reference_t<decltype(std::declval<Record&>().*Member)>;
  using Value = std::remove_extent_t<Field>;
  constexpr size_t size = std::is_array_v<Field> ? std::extent_v<Field> : 1;
  constexpr bool text   = std::is_same_v<Value, std::string>;
  constexpr bool real   = std::is_same_v<Value, float>;
  static_assert(text || real || std::is_same_v<Value, int32_t> || std::is_enum_v<Value>);
  return {size, text ? NativeValue::Str : real ? NativeValue::Float : NativeValue::Int,
          [](const Record& record, size_t index) {
            const auto& value = recordElement<Member>(record, index);
            if constexpr(text)
              return NativeValue::str(value);
            else if constexpr(real)
              return NativeValue::real(value);
            else if constexpr(std::is_enum_v<Value>)
              return NativeValue::integer(std::bit_cast<int32_t>(static_cast<std::underlying_type_t<Value>>(value)));
            else
              return NativeValue::integer(value);
            },
          [](Record& record, size_t index, const NativeValue& value) {
            auto& field = recordElement<Member>(record, index);
            if constexpr(text)
              field = value.s;
            else if constexpr(real)
              field = value.type == NativeValue::Float ? value.f : std::bit_cast<float>(value.i);
            else if constexpr(std::is_enum_v<Value>)
              field = static_cast<Value>(std::bit_cast<std::underlying_type_t<Value>>(value.i));
            else
              field = value.i;
            }};
  }

template<class Record>
const RecordField<Record>* recordField(std::string_view name) {
  static const auto fields = [] {
    std::map<std::string_view, RecordField<Record>, std::less<>> result;
    recordFields(static_cast<Record*>(nullptr), [&]<auto Member>(std::string_view fieldName) {
      result.emplace(fieldName, recordFieldDescriptor<Record, Member>());
      });
    return result;
    }();
  constexpr auto prefix = recordPrefix(static_cast<Record*>(nullptr));
  if(name.starts_with(prefix))
    name.remove_prefix(prefix.size());
  const auto found = fields.find(name);
  return found != fields.end() ? &found->second : nullptr;
  }

template<class Record>
std::optional<NativeValue> readRecordField(const Record& record, const NativeSlot& slot, std::string& error) {
  if(const auto* field = recordField<Record>(slot.name); field != nullptr && slot.index < field->size)
    return field->read(record, slot.index);
  error = "Invalid member field or index: " + ident(slot.name);
  return std::nullopt;
  }

template<class Record>
bool writeRecordField(Record& record, const NativeSlot& slot, const NativeValue& value, std::string& error) {
  if(const auto* field = recordField<Record>(slot.name); field != nullptr && slot.index < field->size) {
    if(value.type == field->type || (field->type == NativeValue::Float && value.type == NativeValue::Int)) {
      field->write(record, slot.index, value);
      return true;
      }
    }
  error = "Invalid member field, index or value: " + ident(slot.name);
  return false;
  }

template<class... Records>
struct RecordFields {
  static bool contains(std::string_view name, uint16_t index) {
    const auto valid = [index](const auto* field) { return field != nullptr && index < field->size; };
    return (valid(recordField<Records>(name)) || ...);
    }

  static NativeValue readNull(std::string_view name) {
    auto type = NativeValue::Int;
    const auto first = [&](const auto* field) {
      if(field == nullptr)
        return false;
      type = field->type;
      return true;
      };
    (void)(first(recordField<Records>(name)) || ...);
    return type == NativeValue::Str ? NativeValue::str("") : NativeValue::integer(0);
    }

  template<class Visitor>
  static bool visit(RecordInstance* context, Visitor visit) {
    const auto apply = [&]<class Record>() {
      if(auto* record = dynamic_cast<Record*>(context)) {
        visit(*record);
        return true;
        }
      return false;
      };
    return (apply.template operator()<Records>() || ...);
    }
  };

using StoryRecordFields = RecordFields<NpcRecord, ItemRecord, DialogInstance, FocusRecord, MenuDefinitions::MenuItem>;

NativeValue::Type valueType(uint32_t type) {
  switch(type) {
    case 1: return NativeValue::Float;
    case 2:
    case 5: return NativeValue::Int;
    case 3: return NativeValue::Str;
    case 7: return NativeValue::Inst;
    default: throw BaseStore::Error("Unsupported prepared story operation type");
    }
  }

NativeFunction preparedSignature(const StockStoryPrograms::Entry& entry) {
  NativeFunction fn;
  fn.parameters.reserve(entry.parameters.size());
  for(const auto parameter : entry.parameters)
    fn.parameters.push_back(valueType(parameter));
  if(entry.returnType != 0)
    fn.result = valueType(entry.returnType);
  return fn;
  }

constexpr size_t kUpperStackLimit = 128;

template<class Fn>
auto withUpperOpName(std::string_view name, Fn&& fn) {
  char buf[kUpperStackLimit];
  if(name.size() <= kUpperStackLimit) {
    for(size_t i = 0; i < name.size(); ++i)
      buf[i] = char(std::toupper(static_cast<unsigned char>(name[i])));
    return fn(std::string_view(buf, name.size()));
    }
  const std::string heap = nativeOperationName(name);
  return fn(std::string_view(heap));
  }

using detail::toLowerAscii;
using detail::toUpperAscii;

std::shared_ptr<RecordInstance> actorRecord(Npc* npc) {
  if(npc == nullptr || !npc->handlePtr())
    return {};
  return std::static_pointer_cast<NpcInstance>(npc->handlePtr());
  }

std::shared_ptr<RecordInstance> actorRecord(const std::shared_ptr<NpcRecord>& rec) {
  if(!rec)
    return {};
  return std::static_pointer_cast<NpcInstance>(rec);
  }

struct ScopeObject final {
  ScriptVars::Object* slot = nullptr;
  ScriptVars::Object  saved;
  ScopeObject(ScriptVars::Object* target, ScriptVars::Object value) : slot(target) {
    if(slot != nullptr)
      saved = std::exchange(*slot, std::move(value));
    }
  ~ScopeObject() {
    if(slot != nullptr)
      *slot = std::move(saved);
    }
  };

void sortChoices(std::vector<DlgChoice>& choices) {
  std::stable_sort(choices.begin(), choices.end(), [](const DlgChoice& a, const DlgChoice& b) {
    return a.sort < b.sort;
    });
  }

bool hasModStoryFlag(const ModStateStore* store, std::string_view name, std::string& resolvedName) {
  if(store == nullptr || name.empty())
    return false;
  const auto* storyBucket = store->bucket(RpgStoryRuntime::StoryNamespace);
  if(storyBucket == nullptr || storyBucket->values.empty())
    return false;
  const auto prefix = RpgStoryRuntime::FlagPrefix;
  const size_t totalLen = prefix.size() + name.size();
  char buf[128];
  if(totalLen <= sizeof(buf)) {
    std::memcpy(buf, prefix.data(), prefix.size());
    std::memcpy(buf + prefix.size(), name.data(), name.size());
    if(storyBucket->values.find(std::string_view(buf, totalLen)) != storyBucket->values.end()) {
      resolvedName.assign(name);
      return true;
      }
    for(size_t i = 0; i < name.size(); ++i)
      buf[prefix.size() + i] = GothicText::asciiUpper(name[i]);
    if(storyBucket->values.find(std::string_view(buf, totalLen)) != storyBucket->values.end()) {
      resolvedName.assign(buf + prefix.size(), name.size());
      return true;
      }
    return false;
    }
  std::string exact(prefix);
  exact.append(name);
  if(storyBucket->values.find(exact) != storyBucket->values.end()) {
    resolvedName.assign(name);
    return true;
    }
  const std::string up = toUpperAscii(name);
  std::string upperKey(prefix);
  upperKey.append(up);
  if(storyBucket->values.find(upperKey) != storyBucket->values.end()) {
    resolvedName = up;
    return true;
    }
  return false;
  }

Program parsePatchedStoryIr(std::string_view jsonText, bool isCondition) {
  Program prog;
  if(jsonText.empty())
    return prog;
  rapidjson::Document doc;
  doc.Parse(jsonText.data(), jsonText.size());
  if(doc.HasParseError() || !doc.IsArray()) {
    prog.error = "malformed StoryIR JSON";
    return prog;
    }
  if(isCondition && !doc.Empty() && doc[0].IsString()) {
    std::string err;
    auto expr = storygraph::readExpr(doc, err);
    if(!expr) {
      prog.error = err;
      return prog;
      }
    prog.returns = true;
    Step st;
    st.kind  = Step::Return;
    st.value = std::move(expr);
    prog.steps.push_back(std::move(st));
    return prog;
    }
  return storygraph::readProgram(doc, isCondition);
  }

} // namespace

// ---------------------------------------------------------------------------
// RpgStoryProgramRunner::Host (storygraph::NativeExecutionHost)
// ---------------------------------------------------------------------------

class RpgStoryProgramRunner::Host final : public NativeExecutionHost {
  public:
    Host(RpgStoryProgramRunner& owner, bool effects) : owner(owner), effects(effects) {}
    ~Host() override {
      if(selfAlias != nullptr)
        *selfAlias = std::move(savedSelf);
      if(otherAlias != nullptr)
        *otherAlias = std::move(savedOther);
      }

    void bindContext(Npc* self, Npc* other) {
      if(auto* s = owner.storyOwnedInstance("SELF")) {
        selfAlias = s;
        savedSelf = std::exchange(*s, actorRecord(self));
        }
      if(auto* o = owner.storyOwnedInstance("OTHER")) {
        otherAlias = o;
        savedOther = std::exchange(*o, actorRecord(other));
        }
      }

    bool hasVariable(std::string_view name, bool instanceOnly) const override {
      if(name == "$INSTANCE_HELP")
        return true;
      if(const auto* slot = owner.state.find(name))
        return !instanceOnly || std::holds_alternative<ScriptVars::Object>(*slot);
      if(!instanceOnly) {
        std::string resolved;
        if(hasModStoryFlag(owner.rules.modStateStore(), name, resolved))
          return true;
        if(withUpperOpName(name, [&](std::string_view key) { return owner.findConstantByName(name, key) != nullptr; }))
          return true;
        if(owner.prepared.integers.contains(name) || owner.prepared.strings.contains(name))
          return true;
        }
      return false;
      }

    bool hasMember(std::string_view name, uint16_t index) const override {
      return StoryRecordFields::contains(name, index);
      }

    bool acceptsCall(std::string_view name, bool external) const override {
      return withUpperOpName(name, [&](std::string_view key) {
        if(const auto found = owner.nativeExternals.find(key); found != owner.nativeExternals.end())
          return found->second.external == external;
        return !external && owner.programByUpperName(key) != nullptr;
        });
      }

    std::optional<int32_t> symbolIndex(std::string_view name) const override {
      return owner.symbolIndex(name);
      }

    void resolveOutputKey(std::string& key, bool originalLine) const override {
      (void)originalLine;
      if(!owner.rules.story().resolveString(key).empty())
        return;
      std::string_view text;
      uint32_t         time = 0;
      if(GameHost::inst().externalMessageFn && GameHost::inst().externalMessageFn(key, text, time))
        return;
      }

    std::string instanceName(NativeInstance id) const override {
      if(auto value = resolveInstance(id))
        return std::string(owner.symbolName(value->symbol_index()));
      return {};
      }

    std::optional<NativeValue> read(const NativeSlot& slot, std::string& error) override {
      if(slot.kind == NativeSlot::Member) {
        const auto context = resolveInstance(slot.context);
        if(context == nullptr)
          return StoryRecordFields::readNull(slot.name);
        std::optional<NativeValue> result;
        if(!StoryRecordFields::visit(context.get(), [&](const auto& record) {
              result = readRecordField(record, slot, error);
              }))
          error = "Invalid member context: " + ident(slot.name);
        return result;
        }
      try {
        if(slot.index == 0 && slot.name == "$INSTANCE_HELP")
          return NativeValue::instance(0);
        if(const auto* st = owner.state.find(slot.name)) {
          if(const auto* object = std::get_if<ScriptVars::Object>(st)) {
            if(slot.index != 0)
              throw std::runtime_error("Invalid runtime instance index");
            return NativeValue::instance(bind(*object));
            }
          if(slot.kind == NativeSlot::Instance)
            throw std::runtime_error("Invalid runtime instance reference");
          return readState(*st, slot.index);
          }
        if(slot.index == 0 && slot.kind != NativeSlot::Instance) {
          std::string resolved;
          if(hasModStoryFlag(owner.rules.modStateStore(), slot.name, resolved))
            return NativeValue::integer(RpgStoryRuntime::flag(*owner.rules.modStateStore(), resolved));
          }
        if(const auto* constant = NativeBaseCatalog::findConstant(owner.catalog, slot.name)) {
          if(slot.kind == NativeSlot::Instance)
            throw std::runtime_error("Expected a runtime actor or item reference");
          return std::visit([&](const auto& field) -> NativeValue {
            using T = std::remove_cvref_t<decltype(field)>;
            if constexpr(std::is_same_v<T, NativeBaseCatalog::Alias>)
              throw std::runtime_error("Invalid constant type");
            else
              return readValues(std::span(field), slot.index);
            }, constant->values);
          }
        if(slot.index == 0 && slot.kind != NativeSlot::Instance) {
          if(const auto it = owner.prepared.integers.find(slot.name); it != owner.prepared.integers.end())
            return NativeValue::integer(it->second);
          if(const auto it = owner.prepared.strings.find(slot.name); it != owner.prepared.strings.end())
            return NativeValue::str(it->second);
          }
        }
      catch(const std::exception& e) {
        error = e.what();
        return std::nullopt;
        }
      error = "Unknown native story slot " + ident(slot.name);
      return std::nullopt;
      }

    bool write(const NativeSlot& slot, const NativeValue& value, std::string& error) override {
      if(!effects) {
        error = "Cannot write story slot " + ident(slot.name);
        return false;
        }
      if(slot.kind == NativeSlot::Member) {
        const auto context = resolveInstance(slot.context);
        if(context != nullptr && context->isImmutableTemplate()) {
          error = "Cannot mutate immutable template record: " + ident(slot.name);
          return false;
          }
        bool written = false;
        if(!StoryRecordFields::visit(context.get(), [&](auto& record) {
              written = writeRecordField(record, slot, value, error);
              }))
          error = "Invalid member context: " + ident(slot.name);
        return written;
        }
      if(slot.kind == NativeSlot::Instance && slot.index == 0 && value.type == NativeValue::Inst) {
        if(auto* actor = owner.storyOwnedInstance(slot.name)) {
          auto record = resolveInstance(value.inst);
          if(value.inst == 0 || record != nullptr) {
            *actor = std::move(record);
            return true;
            }
          }
        }
      if(auto* st = owner.state.find(slot.name)) {
        if(writeState(*st, slot, value)) {
          // Keep RpgStoryRuntime chapter & flags mirrored on bound variable writes.
          if(slot.index == 0 && value.type == NativeValue::Int) {
            if(auto* store = owner.rules.modStateStore()) {
              if(owner.isChapterGlobal(slot.name))
                owner.mirrorChapter(*store, value.i);
              std::string resolved;
              if(hasModStoryFlag(store, slot.name, resolved))
                RpgStoryRuntime::setFlag(*store, resolved, value.i);
              } else if(owner.isChapterGlobal(slot.name)) {
              owner.rules.story().setStoryFlag("__chapter_shadow", value.i);
              }
            }
          return true;
          }
        error = "Invalid value for runtime field " + ident(slot.name);
        return false;
        }
      if(slot.kind == NativeSlot::Variable && slot.index == 0 && value.type == NativeValue::Int) {
        if(auto* store = owner.rules.modStateStore()) {
          std::string resolved;
          if(hasModStoryFlag(store, slot.name, resolved)) {
            RpgStoryRuntime::setFlag(*store, resolved, value.i);
            return true;
            }
          }
        }
      error = "Cannot write native story slot " + ident(slot.name);
      return false;
      }

    std::optional<NativeFunction> findFunction(std::string_view name) const override {
      if(!effects) {
        static const auto kAllowedReadOnly = [] {
          std::unordered_set<std::string_view> allowed;
          allowed.reserve(vocab::PredicateExternals.size() + vocab::PureExternals.size());
          for(const auto& s : vocab::PredicateExternals)
            allowed.insert(s);
          for(const auto& s : vocab::PureExternals)
            allowed.insert(s);
          return allowed;
          }();
        const bool allowed = withUpperOpName(name, [&](std::string_view key) {
          return kAllowedReadOnly.contains(key);
          });
        if(!allowed)
          return std::nullopt;
        }
      return owner.function(name);
      }

    std::optional<NativeValue> invoke(std::string_view name, const std::vector<NativeValue>& args,
                                      std::string& error) override {
      auto call = invokeBound(name, args, error);
      if(!call)
        return std::nullopt;
      if(call->reference)
        return read(*call->reference, error);
      return std::move(call->value);
      }

    std::optional<NativeCall> invokeBound(std::string_view name, const std::vector<NativeValue>& args,
                                          std::string& error) override {
      const auto fn = findFunction(name);
      if(!fn || fn->program != nullptr ||
         !std::equal(args.begin(), args.end(), fn->parameters.begin(), fn->parameters.end(),
                     [](const NativeValue& actual, NativeValue::Type expected) { return actual.type == expected; })) {
        error = "Unknown native story operation " + ident(name);
        return std::nullopt;
        }
      return withUpperOpName(name, [&](std::string_view key) -> std::optional<NativeCall> {
        if(const auto direct = owner.nativeExternals.find(key); direct != owner.nativeExternals.end()) {
          const auto resolve   = [this](NativeInstance id) { return resolveInstance(id); };
          const auto bindValue = [this](const auto& value) { return bind(value); };
          try {
            return direct->second.call(args, resolve, bindValue);
            }
          catch(const std::exception& ex) {
            error = "Native function " + ident(key) + " failed: " + ex.what();
            return std::nullopt;
            }
          }
        error = "Missing native story operation " + ident(key);
        return std::nullopt;
        });
      }

    NativeInterpreter::Result run(std::string_view name, const std::vector<NativeValue>& args) {
      const auto fn = findFunction(name);
      if(!fn || fn->parameters.size() != args.size())
        return {false, "Unavailable story function or wrong signature: " + ident(name), {}, false};

      std::vector<ExprP> parameters;
      parameters.reserve(args.size());
      for(size_t i = 0; i < args.size(); ++i)
        parameters.push_back(ex::param(int32_t(i)));
      Program prog;
      prog.returns = fn->result.has_value();
      auto& step = prog.steps.emplace_back();
      auto call = acceptsCall(name, true) ? ex::call(std::string(name), std::move(parameters))
                                          : ex::fn(std::string(name), std::move(parameters));
      if(prog.returns) {
        step.kind  = Step::Return;
        step.value = std::move(call);
        } else {
        step.kind = Step::Call;
        step.call = std::move(call);
        }
      return NativeInterpreter(*this).run(prog, args);
      }

    NativeInstance bind(const std::shared_ptr<RecordInstance>& value) {
      if(value == nullptr)
        return 0;
      const auto found = std::find(instances.begin(), instances.end(), value);
      if(found != instances.end())
        return NativeInstance(found - instances.begin() + 1);
      instances.push_back(value);
      return instances.size();
      }

  private:
    template<class T>
    static NativeValue readValues(std::span<T> values, uint16_t index) {
      if(index >= values.size())
        throw std::runtime_error("Runtime field index out of range");
      using Value = typename decltype(values)::value_type;
      if constexpr(std::is_same_v<Value, int32_t>)
        return NativeValue::integer(values[index]);
      else if constexpr(std::is_same_v<Value, float>)
        return NativeValue::real(values[index]);
      else
        return NativeValue::str(values[index]);
      }

    static NativeValue readState(const ScriptVars::Slot& st, uint16_t index) {
      return std::visit([&](const auto& field) -> NativeValue {
        using T = std::remove_cvref_t<decltype(field)>;
        if constexpr(std::is_same_v<T, ScriptVars::Object>)
          throw std::runtime_error("Invalid runtime instance reference");
        else
          return readValues(field.values, index);
        }, st);
      }

    static bool writeState(ScriptVars::Slot& st, const NativeSlot& slot, const NativeValue& value) {
      if(slot.kind != NativeSlot::Variable)
        return false;
      const auto store = [&]<class T>(const T& update) {
        if(auto* array = std::get_if<ScriptVars::Array<T>>(&st);
           array != nullptr && slot.index < array->values.size()) {
          array->values[slot.index] = update;
          return true;
          }
        return false;
        };
      switch(value.type) {
        case NativeValue::Int:   return store(value.i) || store(std::bit_cast<float>(value.i));
        case NativeValue::Float: return store(value.f);
        case NativeValue::Str:   return store(value.s);
        case NativeValue::Inst:  break;
        }
      return false;
      }

    std::shared_ptr<RecordInstance> resolveInstance(NativeInstance index) const {
      if(index == 0 || index > instances.size())
        return {};
      return instances[size_t(index) - 1];
      }

    RpgStoryProgramRunner&                       owner;
    bool                                         effects    = false;
    ScriptVars::Object*                          selfAlias  = nullptr;
    ScriptVars::Object*                          otherAlias = nullptr;
    ScriptVars::Object                           savedSelf;
    ScriptVars::Object                           savedOther;
    std::vector<std::shared_ptr<RecordInstance>> instances;
  };

// ---------------------------------------------------------------------------
// RpgStoryProgramRunner lifecycle & initialization
// ---------------------------------------------------------------------------

RpgStoryProgramRunner::RpgStoryProgramRunner(ModGameRules& rules)
  : rules(rules), own(state) {
  registerBuiltinExternals();
  }

RpgStoryProgramRunner::~RpgStoryProgramRunner() = default;

World* RpgStoryProgramRunner::activeWorld() const {
  return boundWorld != nullptr ? boundWorld : GameHost::inst().activeWorld();
  }

void RpgStoryProgramRunner::indexDialogs() {
  dialogsById.clear();
  for(const auto& dlg : dialogsInfo) {
    if(dlg == nullptr)
      continue;
    dialogsById[dlg->symbol_index()] = dlg.get();
    if(auto* slot = ownedInstance(dlg->symbol_index()))
      *slot = dlg;
    }
  rebuildDialogsByNpc();
  }

void RpgStoryProgramRunner::rebuildDialogsByNpc() {
  dialogsByNpc.clear();
  for(const auto& dlg : dialogsInfo) {
    if(dlg != nullptr)
      dialogsByNpc[dlg->npc].push_back(dlg.get());
    }
  }

std::vector<AmbientDialogSelector> RpgStoryProgramRunner::defaultG2AmbientSelectors() {
  constexpr uint32_t kAmbient    = 1u << uint32_t(NpcType::G2_AMBIENT);
  constexpr uint32_t kOldCamp    = 1u << uint32_t(NpcType::G2_OC_AMBIENT);
  constexpr uint32_t kBanditCamp = 1u << uint32_t(NpcType::G2_BL_AMBIENT);
  constexpr uint32_t kValley     = 1u << uint32_t(NpcType::G2_TAL_AMBIENT);
  constexpr int32_t  kAnyVoice   = -1;
  return {
    {3,  kAmbient,            1,         "VLK_1",            {}},
    {3,  kAmbient,            6,         "VLK_6",            {}},
    {3,  kAmbient,            8,         "VLK_8",            {}},
    {3,  kAmbient,            16,        "VLK_16",           {}},
    {3,  kAmbient,            17,        "VLK_17",           {}},
    {2,  kAmbient,            6,         "MIL_6",            {}},
    {2,  kAmbient,            7,         "MIL_7",            {}},
    {2,  kOldCamp,            1,         "OCVLK_1",          {}},
    {2,  kOldCamp,            6,         "OCVLK_6",          {}},
    {1,  kAmbient,            4,         "PAL_4",            {}},
    {1,  kAmbient,            9,         "PAL_9",            {}},
    {1,  kAmbient,            12,        "PAL_12",           {}},
    {1,  kOldCamp,            4,         "OCPAL_4",          {}},
    {1,  kOldCamp,            9,         "OCPAL_9",          {}},
    {8,  kAmbient,            1,         "BAU_1",            {}},
    {8,  kAmbient,            7,         "BAU_7",            {}},
    {8,  kAmbient,            13,        "BAU_13",           {}},
    {8,  kAmbient,            16,        "BAU_16",           {}},
    {7,  kAmbient,            6,         "SLD_6",            {}},
    {7,  kAmbient,            7,         "SLD_7",            {}},
    {5,  kAmbient,            3,         "NOV_3",            {}},
    {5,  kAmbient,            8,         "NOV_8",            {}},
    {13, kAmbient,            6,         "ADDON_PIR_6",      {}},
    {13, kAmbient,            7,         "ADDON_PIR_7",      {}},
    {12, kAmbient,            1,         "OUT_1",            {}},
    {12, kAmbient,            7,         "OUT_7",            {}},
    {12, kAmbient,            13,        "OUT_13",           {}},
    {12, kOldCamp,            4,         "OWPAL_4",          {}},
    {10, kAmbient | kOldCamp, 1,         "STRF_1",           {}},
    {10, kAmbient | kOldCamp, 13,        "STRF_13",          {}},
    {10, kBanditCamp,         kAnyVoice, "ADDON_SKLAVEN_3",  {}},
    {9,  kAmbient | kOldCamp, 1,         "BDT_1",            {}},
    {9,  kAmbient | kOldCamp, 13,        "BDT_13",           {}},
    {9,  kBanditCamp,         1,         "ADDON_BL_BDT_1",   {}},
    {9,  kBanditCamp,         13,        "ADDON_BL_BDT_13",  {}},
    {9,  kValley,             1,         "ADDON_TAL_BDT_1",  {}},
    {9,  kValley,             13,        "ADDON_TAL_BDT_13", {}},
    {11, kAmbient | kOldCamp, 19,        "",                 {}},
    };
  }

void RpgStoryProgramRunner::syncAmbientFromRegistry() {
  const auto* reg = rules.contentRegistry();
  if(reg == nullptr || reg->ambientDialogs().empty())
    return;
  for(const auto& def : reg->ambientDialogs()) {
    AmbientDialogSelector sel;
    sel.guild  = def.guild;
    sel.types  = def.npcTypes;
    sel.voice  = def.voice;
    sel.suffix = def.suffix;
    for(const auto& d : def.dialogs) {
      if(const auto idx = symbolIndex(d); idx && *idx > 0) {
        sel.topics.push_back(uint32_t(*idx));
        } else {
        try {
          sel.topics.push_back(uint32_t(std::stoul(d)));
          }
        catch(...) {}
        }
      }
    auto match = std::find_if(ambientSelectors.begin(), ambientSelectors.end(), [&](const AmbientDialogSelector& cur) {
      if(!sel.suffix.empty() && !cur.suffix.empty())
        return toUpperAscii(cur.suffix) == toUpperAscii(sel.suffix);
      return cur.guild == sel.guild && cur.types == sel.types && cur.voice == sel.voice;
      });
    if(match != ambientSelectors.end())
      *match = std::move(sel);
    else
      ambientSelectors.push_back(std::move(sel));
    }
  }

bool RpgStoryProgramRunner::initFromBase(const std::filesystem::path& baseDir,
                                         const NativeBaseCatalog::Selection& nativeCatalog,
                                         std::string* errorOut) {
  try {
    const std::string_view sha = nativeCatalog.profile != nullptr ? nativeCatalog.profile->gameSha256 : std::string_view{};
    if(sha.empty()) {
      if(errorOut)
        *errorOut = "missing native catalog profile sha256";
      return false;
      }
    const auto spPath = StockStoryPrograms::section(baseDir, sha);
    if(!std::filesystem::is_regular_file(spPath)) {
      if(errorOut)
        *errorOut = "missing story-programs.json at " + spPath.string();
      return false;
      }

    auto programCatalog = StockStoryPrograms::read(baseDir, sha);
    std::vector<std::shared_ptr<DialogInstance>> loadedDialogs;
    const auto* reg = rules.contentRegistry();
    const bool  hasUiPatch = reg != nullptr && std::any_of(
      reg->patchHistory().begin(), reg->patchHistory().end(),
      [](const auto& r) { return r.domain == "strings"; });
    if(const auto rows = DialogInfoData::load(baseDir, sha)) {
      const RulesDef& rulesDef = reg != nullptr ? reg->rules() : RulesDef{};
      static constexpr std::array<int32_t DialogInstance::*, DialogInfoData::memberNames.size()> kMembers = {
        &DialogInstance::npc, &DialogInstance::nr, &DialogInstance::important,
        &DialogInstance::condition, &DialogInstance::information, nullptr,
        &DialogInstance::trade, &DialogInstance::permanent
        };
      const std::string_view stockCostText =
        programCatalog.strings.contains("PRINT_KOSTEN") ? std::string_view(programCatalog.strings.at("PRINT_KOSTEN")) : " (";
      const std::string_view stockLpText =
        programCatalog.strings.contains("PRINT_LP") ? std::string_view(programCatalog.strings.at("PRINT_LP")) : " LP)";
      const std::string_view costText = hasUiPatch ? rules.stringSymbol("PRINT_KOSTEN") : stockCostText;
      const std::string_view lpText   = hasUiPatch ? rules.stringSymbol("PRINT_LP") : stockLpText;

      loadedDialogs.reserve(nativeCatalog.identities.dialogs.size());
      for(const auto& identity : nativeCatalog.identities.dialogs) {
        const auto rowIt = rows->find(identity.id);
        if(rowIt == rows->end())
          continue;
        auto info = std::make_shared<DialogInstance>();
        info->setRecordIdentity(identity.id);
        for(const auto& field : rowIt->second) {
          if(field.member >= kMembers.size())
            continue;
          if(const auto mem = kMembers[field.member]) {
            if(const auto* iv = std::get_if<int32_t>(&field.value))
              info.get()->*mem = *iv;
            } else if(const auto* sv = std::get_if<std::string>(&field.value)) {
            info->description = *sv;
            } else if(const auto* lv = std::get_if<DialogInfoData::Lesson>(&field.value)) {
            const int32_t cost = RpgProgression::talentLearnCost(rulesDef, lv->talent, lv->skill, 0);
            info->description = lv->title;
            info->description.append(costText).append(std::to_string(cost)).append(lpText);
            }
          }
        loadedDialogs.push_back(std::move(info));
        }
      }

    std::vector<AmbientDialogSelector> ambient = defaultG2AmbientSelectors();
    if(const auto ambientData = DialogInfoData::loadAmbient(baseDir, sha)) {
      for(auto& sel : ambient) {
        if(sel.suffix.empty())
          continue;
        const std::string key = std::string("B_ASSIGNAMBIENTINFOS_").append(sel.suffix);
        if(const auto it = ambientData->find(key); it != ambientData->end())
          sel.topics = it->second.topics;
        }
      }

    npcGlobals = NpcWorldData::loadGlobals(baseDir, sha);
    initFromCatalog(std::move(programCatalog), nativeCatalog, std::move(loadedDialogs), std::move(ambient),
                    baseStoryBindings(baseDir, nativeCatalog));
    return true;
    }
  catch(const std::exception& ex) {
    if(errorOut)
      *errorOut = ex.what();
    return false;
    }
  }

void RpgStoryProgramRunner::initFromCatalog(StockStoryPrograms::Catalog programCatalog,
                                            NativeBaseCatalog::Selection nativeCatalog,
                                            std::vector<std::shared_ptr<DialogInstance>> dialogs,
                                            std::vector<AmbientDialogSelector> ambient,
                                            StoryBindings bindings) {
  for(const auto* op : {&links.attributeCost, &links.talentCost})
    if(!op->function.empty())
      nativeExternals.erase(storygraph::nativeOperationName(op->function));
  clearCatalogIndices();
  links = std::move(bindings);
  prepared = std::move(programCatalog);
  catalog  = std::move(nativeCatalog);
  rebuildCatalogIndices();
  state    = ScriptVars::State{};
  finishChapterChange();
  std::vector<NativeBaseCatalog::InitialRow> combined = catalog.initialState;
  static constexpr std::array<std::pair<uint32_t, std::string_view>, 5> kCoreSlots = {{
    {0x7F000001u, "SELF"},
    {0x7F000002u, "OTHER"},
    {0x7F000003u, "VICTIM"},
    {0x7F000004u, "HERO"},
    {0x7F000005u, "ITEM"},
    }};
  for(const auto& [fallbackId, name] : kCoreSlots) {
    const bool present = std::any_of(combined.begin(), combined.end(),
                                     [name](const NativeBaseCatalog::InitialRow& r) { return r.name == name; });
    if(!present) {
      NativeBaseCatalog::InitialRow row;
      row.id    = fallbackId;
      row.name  = std::string(name);
      row.value = (name == "ITEM") ? NativeBaseCatalog::Alias::Item : NativeBaseCatalog::Alias::Npc;
      combined.push_back(std::move(row));
      }
    }
  state.loadInitial(combined);
  state.declareArchetypes(catalog.identities.npcs);
  state.declareArchetypes(catalog.identities.items);
  state.declareArchetypes(catalog.identities.dialogs);
  own.useNativeCatalog(catalog);
  dialogsInfo      = std::move(dialogs);
  baselineDialogs.clear();
  for(const auto& info : dialogsInfo) {
    if(info)
      baselineDialogs.emplace(info->symbol_index(), *info);
    }
  ambientSelectors = std::move(ambient);
  indexDialogs();
  syncAmbientFromRegistry();
  loaded = true;
  ++catalogRev;
  syncRegistryPatches();
  }

// ---------------------------------------------------------------------------
// Symbol & program lookups
// ---------------------------------------------------------------------------

void RpgStoryProgramRunner::clearCatalogIndices() noexcept {
  preparedSymbolByName.clear();
  scriptFnIdByName.clear();
  programNameById.clear();
  storyIdentityByName.clear();
  storyIdentityById.clear();
  dialogIdentityByName.clear();
  dialogIdentityById.clear();
  routineVariantsByNpcId.clear();
  }

void RpgStoryProgramRunner::rebuildCatalogIndices() {
  clearCatalogIndices();

  preparedSymbolByName.reserve(prepared.symbols.size());
  for(const auto& [symName, symId] : prepared.symbols)
    preparedSymbolByName.emplace(std::string_view(symName), symId);

  const size_t totalFns =
      prepared.symbols.size() + catalog.states.size() + catalog.routines.size() +
      catalog.npcCallbacks.size() + catalog.itemCallbacks.size() + catalog.npcConstructor.calls.size();
  scriptFnIdByName.reserve(totalFns);
  programNameById.reserve(prepared.programs.size() + catalog.states.size() + catalog.routines.size() +
                          catalog.npcCallbacks.size() + catalog.itemCallbacks.size() +
                          catalog.npcConstructor.calls.size());

  // Exact scriptFunctionId(name) precedence: prepared.programs > states > routines > npcCallbacks > itemCallbacks > npcConstructor.calls
  for(const auto& [symName, symId] : prepared.symbols) {
    if(const auto* entry = program(symId))
      scriptFnIdByName.emplace(std::string_view(symName), entry->id);
    }
  for(const auto& [progId, entry] : prepared.programs)
    programNameById.emplace(progId, std::string_view(entry.name));

  for(const auto& st : catalog.states) {
    scriptFnIdByName.emplace(std::string_view(st.name), st.id);
    programNameById.emplace(st.id, std::string_view(st.name));
    }
  for(const auto& routine : catalog.routines) {
    scriptFnIdByName.emplace(std::string_view(routine.name), routine.id);
    programNameById.emplace(routine.id, std::string_view(routine.name));
    }
  for(const auto& cb : catalog.npcCallbacks) {
    scriptFnIdByName.emplace(std::string_view(cb.name), cb.id);
    programNameById.emplace(cb.id, std::string_view(cb.name));
    }
  for(const auto& cb : catalog.itemCallbacks) {
    scriptFnIdByName.emplace(std::string_view(cb.name), cb.id);
    programNameById.emplace(cb.id, std::string_view(cb.name));
    }
  for(const auto& [cbName, cb] : catalog.npcConstructor.calls) {
    scriptFnIdByName.emplace(std::string_view(cbName), cb.id);
    programNameById.emplace(cb.id, std::string_view(cbName));
    }

  // Exact nativeStoryIdentity precedence: npcs > items > dialogs (first-wins).
  const size_t totalIdentities =
      catalog.identities.npcs.size() + catalog.identities.items.size() + catalog.identities.dialogs.size();
  storyIdentityByName.reserve(totalIdentities);
  storyIdentityById.reserve(totalIdentities);
  auto indexIdentities = [&](const std::vector<NativeBaseCatalog::Identity>& rows, StorySymbolKind kind) {
    for(const auto& entry : rows) {
      const StoryIdentityRef ref{&entry, kind};
      storyIdentityByName.emplace(std::string_view(entry.name), ref);
      storyIdentityById.emplace(entry.id, ref);
      }
    };
  indexIdentities(catalog.identities.npcs,    StorySymbolKind::Npc);
  indexIdentities(catalog.identities.items,   StorySymbolKind::Item);
  indexIdentities(catalog.identities.dialogs, StorySymbolKind::Info);

  dialogIdentityByName.reserve(catalog.identities.dialogs.size());
  dialogIdentityById.reserve(catalog.identities.dialogs.size());
  for(const auto& entry : catalog.identities.dialogs) {
    dialogIdentityByName.emplace(std::string_view(entry.name), &entry);
    dialogIdentityById.emplace(entry.id, &entry);
    }

  // Pre-index canonical "RTN_<variant>_<npcId>" suffixes (matching "_" + std::to_string(npcId) verbatim).
  constexpr std::string_view kRtnPrefix = "RTN_";
  for(const auto& routine : catalog.routines) {
    const std::string_view nm = routine.name;
    if(!nm.starts_with(kRtnPrefix))
      continue;
    const size_t sep = nm.rfind('_');
    if(sep == std::string_view::npos || sep <= kRtnPrefix.size())
      continue;
    const std::string_view idStr = nm.substr(sep + 1u);
    if(idStr.empty() || idStr[0] == '+')
      continue;
    if(idStr.size() > 1u && idStr[0] == '0')
      continue;
    if(idStr.size() >= 2u && idStr[0] == '-' && idStr[1] == '0')
      continue;
    int32_t npcId = 0;
    const auto [ptr, ec] = std::from_chars(idStr.data(), idStr.data() + idStr.size(), npcId);
    if(ec == std::errc{} && ptr == idStr.data() + idStr.size())
      routineVariantsByNpcId[npcId].push_back(nm.substr(kRtnPrefix.size(), sep - kRtnPrefix.size()));
    }
  }

const StockStoryPrograms::Entry* RpgStoryProgramRunner::programByUpperName(std::string_view upperName) const noexcept {
  const auto it = preparedSymbolByName.find(upperName);
  return it != preparedSymbolByName.end() ? program(it->second) : nullptr;
  }

std::optional<uint32_t> RpgStoryProgramRunner::scriptFunctionIdByUpperName(std::string_view upperName) const noexcept {
  const auto it = scriptFnIdByName.find(upperName);
  return it != scriptFnIdByName.end() ? std::optional<uint32_t>(it->second) : std::nullopt;
  }

const NativeBaseCatalog::Constant*
RpgStoryProgramRunner::findConstantByName(std::string_view name, std::string_view upperName) const noexcept {
  if(catalog.constants.empty())
    return nullptr;
  if(const auto it = catalog.constants.find(name); it != catalog.constants.end())
    return &it->second;
  if(upperName != name) {
    if(const auto it = catalog.constants.find(upperName); it != catalog.constants.end())
      return &it->second;
    }
  return nullptr;
  }

RpgStoryProgramRunner::StoryIdentityRef
RpgStoryProgramRunner::findStoryIdentityByUpperName(std::string_view upperName) const noexcept {
  const auto it = storyIdentityByName.find(upperName);
  return it != storyIdentityByName.end() ? it->second : StoryIdentityRef{};
  }

RpgStoryProgramRunner::StoryIdentityRef
RpgStoryProgramRunner::findStoryIdentityById(uint32_t id) const noexcept {
  const auto it = storyIdentityById.find(id);
  return it != storyIdentityById.end() ? it->second : StoryIdentityRef{};
  }

const StockStoryPrograms::Entry* RpgStoryProgramRunner::program(uint32_t id) const {
  const auto it = prepared.programs.find(id);
  return it != prepared.programs.end() ? &it->second : nullptr;
  }

const StockStoryPrograms::Entry* RpgStoryProgramRunner::program(std::string_view name) const {
  return withUpperOpName(name, [&](std::string_view key) {
    return programByUpperName(key);
    });
  }

std::optional<NativeFunction> RpgStoryProgramRunner::function(std::string_view name) const {
  return withUpperOpName(name, [&](std::string_view key) -> std::optional<NativeFunction> {
    if(const auto direct = nativeExternals.find(key); direct != nativeExternals.end())
      return direct->second.signature;
    if(const auto* entry = programByUpperName(key)) {
      auto fn = preparedSignature(*entry);
      fn.program = &entry->program;
      return fn;
      }
    return std::nullopt;
    });
  }

std::optional<uint32_t> RpgStoryProgramRunner::scriptFunctionId(std::string_view name) const {
  HotPath::slow("RpgStoryProgramRunner::scriptFunctionId");
  return withUpperOpName(name, [&](std::string_view key) {
    return scriptFunctionIdByUpperName(key);
    });
  }

std::string_view RpgStoryProgramRunner::programName(uint32_t id) const {
  const auto it = programNameById.find(id);
  return it != programNameById.end() ? it->second : std::string_view{};
  }

std::string_view RpgStoryProgramRunner::symbolName(uint32_t id) const {
  HotPath::slow("RpgStoryProgramRunner::symbolName");
  if(const auto* reg = rules.contentRegistry()) {
    if(id >= ContentRegistry::ModNpcIdBase) {
      if(const auto* arch = reg->findNpcByRuntimeId(id))
        return arch->id;
      } else if(id >= ContentRegistry::ModItemIdBase) {
      if(const auto* arch = reg->findItemByRuntimeId(id))
        return arch->id;
      }
    }
  if(const auto ref = findStoryIdentityById(id); ref.entry != nullptr)
    return ref.entry->name;
  if(const auto* entry = own.find(id))
    return entry->name;
  return programName(id);
  }

std::optional<int32_t> RpgStoryProgramRunner::symbolIndex(std::string_view name) const {
  HotPath::slow("RpgStoryProgramRunner::symbolIndex");
  if(const auto id = state.id(name))
    return int32_t(*id);
  return withUpperOpName(name, [&](std::string_view key) -> std::optional<int32_t> {
    if(const auto* constant = findConstantByName(name, key))
      return int32_t(constant->id);
    if(const auto ref = findStoryIdentityByUpperName(key); ref.entry != nullptr)
      return int32_t(ref.entry->id);
    if(const auto* entry = own.find(name))
      return int32_t(entry->index);
    if(const auto found = preparedSymbolByName.find(key); found != preparedSymbolByName.end())
      return int32_t(found->second);
    HotPath::slow("RpgStoryProgramRunner::scriptFunctionId");
    if(const auto id = scriptFunctionIdByUpperName(key))
      return int32_t(*id);
    return std::nullopt;
    });
  }

std::optional<StorySymbolKind> RpgStoryProgramRunner::symbolKind(std::string_view name) const {
  return withUpperOpName(name, [&](std::string_view key) -> std::optional<StorySymbolKind> {
    if(const auto ref = findStoryIdentityByUpperName(key); ref.entry != nullptr)
      return ref.kind;
    if(const auto* entry = own.find(name))
      return entry->kind == OwnSymbols::Kind::Int ? StorySymbolKind::Variable : StorySymbolKind::Npc;
    if(const auto id = state.id(name)) {
      const auto row = std::ranges::lower_bound(catalog.initialState, *id, {}, &NativeBaseCatalog::InitialRow::id);
      if(row != catalog.initialState.end() && row->id == *id) {
        if(const auto* alias = std::get_if<NativeBaseCatalog::Alias>(&row->value))
          return *alias == NativeBaseCatalog::Alias::Npc ? StorySymbolKind::Npc : StorySymbolKind::Item;
        }
      return StorySymbolKind::Variable;
      }
    if(findConstantByName(name, key) != nullptr ||
       prepared.integers.contains(name) || prepared.strings.contains(name))
      return StorySymbolKind::Constant;
    if(nativeExternals.contains(key))
      return StorySymbolKind::Function;
    HotPath::slow("RpgStoryProgramRunner::scriptFunctionId");
    if(scriptFunctionIdByUpperName(key).has_value())
      return StorySymbolKind::Function;
    return std::nullopt;
    });
  }

bool RpgStoryProgramRunner::slotWritable(std::string_view name) const {
  if(state.find(name) != nullptr) {
    const bool isStoryIdentity = withUpperOpName(name, [&](std::string_view key) {
      return findStoryIdentityByUpperName(key).entry != nullptr;
      });
    if(!isStoryIdentity)
      return true;
    }
  std::string resolved;
  return hasModStoryFlag(rules.modStateStore(), name, resolved);
  }

std::vector<std::string_view> RpgStoryProgramRunner::routineVariants(int32_t npcId) const {
  const auto it = routineVariantsByNpcId.find(npcId);
  if(it != routineVariantsByNpcId.end())
    return it->second;
  return {};
  }

std::string_view RpgStoryProgramRunner::stockGameSha256() const noexcept {
  return catalog.profile != nullptr ? catalog.profile->gameSha256 : std::string_view{};
  }

// ---------------------------------------------------------------------------
// Runtime state, actor slots & variables
// ---------------------------------------------------------------------------

ScriptVars::Object* RpgStoryProgramRunner::ownedInstance(uint32_t id) {
  return std::get_if<ScriptVars::Object>(state.find(id));
  }

ScriptVars::Object* RpgStoryProgramRunner::storyOwnedInstance(std::string_view name) {
  return std::get_if<ScriptVars::Object>(state.find(name));
  }

ScriptVars::Object& RpgStoryProgramRunner::actorSlot(std::string_view name) {
  if(auto* obj = storyOwnedInstance(name))
    return *obj;
  throw std::runtime_error("Missing runtime story actor " + ident(name));
  }

void RpgStoryProgramRunner::setActor(std::string_view name, Npc* npc) {
  if(auto* slot = storyOwnedInstance(name))
    *slot = actorRecord(npc);
  }

void RpgStoryProgramRunner::setItemSlot(Item* item) {
  if(auto* slot = storyOwnedInstance("ITEM"))
    *slot = (item != nullptr && item->handlePtr()) ? std::static_pointer_cast<ItemInstance>(item->handlePtr()) : nullptr;
  }

Npc* RpgStoryProgramRunner::resolveNpc(const std::shared_ptr<RecordInstance>& inst) const {
  if(!inst)
    return nullptr;
  if(auto* npcInst = dynamic_cast<NpcInstance*>(inst.get())) {
    if(npcInst->user_ptr != nullptr)
      return static_cast<Npc*>(npcInst->user_ptr);
    return rules.findNpc(npcInst);
    }
  return nullptr;
  }

Npc* RpgStoryProgramRunner::resolveNpc(NpcRecord* rec) const {
  if(rec == nullptr)
    return nullptr;
  return rules.findNpc(rec);
  }

Npc* RpgStoryProgramRunner::findNpcById(uint32_t symbolId) const {
  if(auto* wrld = activeWorld())
    return wrld->findNpcByInstance(symbolId);
  return nullptr;
  }

Item* RpgStoryProgramRunner::resolveItem(const std::shared_ptr<RecordInstance>& inst) const {
  if(!inst)
    return nullptr;
  if(auto* itmInst = dynamic_cast<ItemInstance*>(inst.get())) {
    if(itmInst->user_ptr != nullptr)
      return static_cast<Item*>(itmInst->user_ptr);
    }
  return nullptr;
  }

std::pair<Npc*, Npc*> RpgStoryProgramRunner::storyActors() {
  Npc* self  = nullptr;
  Npc* other = nullptr;
  if(const auto* s = storyOwnedInstance("SELF"))
    self = resolveNpc(*s);
  if(const auto* o = storyOwnedInstance("OTHER"))
    other = resolveNpc(*o);
  return {self, other};
  }

Npc* RpgStoryProgramRunner::directorNpc(std::string_view name) {
  if(const auto* alias = storyOwnedInstance(name))
    return resolveNpc(*alias);
  return nullptr;
  }

std::optional<int32_t> RpgStoryProgramRunner::globalInt(std::string_view name) const {
  if(const auto v = own.intValue(name))
    return v;
  if(const auto* slot = state.find(name)) {
    if(const auto* arr = std::get_if<ScriptVars::Array<int32_t>>(slot); arr != nullptr && !arr->values.empty())
      return arr->values.front();
    }
  std::string resolved;
  if(hasModStoryFlag(rules.modStateStore(), name, resolved))
    return RpgStoryRuntime::flag(*rules.modStateStore(), resolved);
  if(const auto c = intConstant(name))
    return c;
  return std::nullopt;
  }

bool RpgStoryProgramRunner::isChapterGlobal(std::string_view name) const {
  return !links.chapterGlobal.empty() && detail::eqIgnoreCase(name, links.chapterGlobal);
  }

void RpgStoryProgramRunner::mirrorChapter(ModStateStore& store, int32_t value) {
  const auto previous = RpgStoryRuntime::chapter(store);
  // Preserve the immediate mirror for script queries. Rewriting the same
  // target before the banner must not overwrite the rollback value.
  if(previous != value)
    pendingChapter = ChapterChange{previous, value};
  RpgStoryRuntime::setChapter(store, value);
  }

void RpgStoryProgramRunner::commitChapter(int32_t value) {
  if(!links.chapterGlobal.empty())
    setGlobalInt(links.chapterGlobal, value);
  if(auto* store = rules.modStateStore())
    RpgStoryRuntime::setChapter(*store, value);
  finishChapterChange();
  }

int32_t RpgStoryProgramRunner::chapterBeforeIntroduction(int32_t current, int32_t stored) const {
  if(pendingChapter && pendingChapter->to == current && stored == current)
    return pendingChapter->from;
  return stored;
  }

bool RpgStoryProgramRunner::setGlobalInt(std::string_view name, int32_t value) {
  if(own.setInt(name, value))
    return true;
  if(auto* slot = state.find(name)) {
    if(auto* arr = std::get_if<ScriptVars::Array<int32_t>>(slot); arr != nullptr && !arr->values.empty()) {
      arr->values.front() = value;
      if(auto* store = rules.modStateStore()) {
        if(isChapterGlobal(name))
          mirrorChapter(*store, value);
        std::string resolved;
        if(hasModStoryFlag(store, name, resolved))
          RpgStoryRuntime::setFlag(*store, resolved, value);
        }
      return true;
      }
    }
  if(auto* store = rules.modStateStore()) {
    std::string resolved;
    if(hasModStoryFlag(store, name, resolved)) {
      RpgStoryRuntime::setFlag(*store, resolved, value);
      return true;
      }
    }
  return false;
  }

std::optional<int32_t> RpgStoryProgramRunner::intConstant(std::string_view name) const {
  const auto* c = withUpperOpName(name, [&](std::string_view key) {
    return findConstantByName(name, key);
    });
  if(c != nullptr) {
    if(const auto* v = std::get_if<std::vector<int32_t>>(&c->values); v != nullptr && !v->empty())
      return v->front();
    }
  if(const auto it = prepared.integers.find(name); it != prepared.integers.end())
    return it->second;
  return std::nullopt;
  }

std::string_view RpgStoryProgramRunner::stringSymbol(std::string_view name, std::string_view fallback) const {
  if(const auto* slot = state.find(name)) {
    if(const auto* arr = std::get_if<ScriptVars::Array<std::string>>(slot); arr != nullptr && !arr->values.empty())
      return arr->values.front();
    }
  const auto* c = withUpperOpName(name, [&](std::string_view key) {
    return findConstantByName(name, key);
    });
  if(c != nullptr) {
    if(const auto* v = std::get_if<std::vector<std::string>>(&c->values); v != nullptr && !v->empty())
      return v->front();
    }
  if(const auto it = prepared.strings.find(name); it != prepared.strings.end())
    return it->second;
  return fallback;
  }

// ---------------------------------------------------------------------------
// Execution API
// ---------------------------------------------------------------------------

bool RpgStoryProgramRunner::runProgram(uint32_t id, int32_t& result, bool* failed) {
  const auto* entry = program(id);
  if(entry == nullptr || !entry->parameters.empty())
    return false;
  std::shared_ptr<RecordInstance> selfRecord;
  if(auto* slot = storyOwnedInstance("SELF"))
    selfRecord = *slot;
  if(!patchedTradeFns.empty() && patchedTradeFns.contains(toUpperAscii(entry->name))) {
    applyPatchedTradesForTrader(selfRecord, entry->name);
    if(failed != nullptr)
      *failed = false;
    result = 0;
    return true;
    }
  int32_t prevInvChapter = 0;
  if(hasModAddedTrades && selfRecord != nullptr) {
    if(const auto* npcRec = dynamic_cast<const NpcRecord*>(selfRecord.get()))
      prevInvChapter = npcRec->aivar[49]; // AIV_INVCHAPTER
    }
  Host execution(*this, true);
  const auto res = execution.run(entry->name, {});
  if(failed != nullptr)
    *failed = !res.ok;
  if(!res.ok)
    Tempest::Log::e("[story] program ", ident(entry->name), ": ", res.error);
  if(res.started && res.ok && hasModAddedTrades && selfRecord != nullptr) {
    if(const auto* npcRec = dynamic_cast<const NpcRecord*>(selfRecord.get());
       npcRec != nullptr && npcRec->aivar[49] > prevInvChapter) {
      const Npc* npcObj = resolveNpc(selfRecord);
      if(npcObj == nullptr || !npcObj->isDown())
        applyModAddedTrades(selfRecord);
      }
    }
  result = res.returned.type == NativeValue::Int ? res.returned.i : 0;
  return res.started;
  }

bool RpgStoryProgramRunner::runProgram(uint32_t id, Npc* self, Npc* other, int32_t& result, bool* failed) {
  ScopeObject selfScope(storyOwnedInstance("SELF"), actorRecord(self));
  ScopeObject otherScope(storyOwnedInstance("OTHER"), actorRecord(other));
  return runProgram(id, result, failed);
  }

bool RpgStoryProgramRunner::runProgramByName(std::string_view name, Npc* self, Npc* other,
                                             int32_t& result, bool* failed) {
  const auto* entry = program(name);
  if(entry == nullptr)
    return false;
  return runProgram(entry->id, self, other, result, failed);
  }

std::unique_ptr<NativeExecutionHost> RpgStoryProgramRunner::makeHost(Npc* self, Npc* other, bool effects) {
  auto host = std::make_unique<Host>(*this, effects);
  host->bindContext(self, other);
  return host;
  }

std::string RpgStoryProgramRunner::checkProgram(const Program& prog, size_t arguments, bool choices, bool effects) {
  Host host(*this, effects);
  NativeInterpreter interpreter(host);
  if(choices)
    interpreter.choices = [](const Step&) { return true; };
  return interpreter.check(prog, arguments);
  }

NativeInterpreter::Result RpgStoryProgramRunner::runStoryProgram(
    const Program& prog, Npc* self, Npc* other, bool effects,
    std::function<std::string(const std::string&, const std::string&)> ownLine,
    std::function<bool(const Step&)> choices,
    const std::vector<NativeValue>& args) {
  Host host(*this, effects);
  host.bindContext(self, other);
  NativeInterpreter interpreter(host);
  interpreter.ownLine = std::move(ownLine);
  interpreter.choices = std::move(choices);
  return interpreter.run(prog, args);
  }

NativeInterpreter::Result RpgStoryProgramRunner::callStoryFunction(
    std::string_view name, Npc* self, Npc* other,
    const std::vector<StoryArgument>& args) {
  const int32_t prevInvChapter = (hasModAddedTrades && self != nullptr) ? self->handle().aivar[49] : 0;
  Host host(*this, true);
  host.bindContext(self, other);
  std::vector<NativeValue> native;
  native.reserve(args.size());
  for(const auto& argument : args) {
    native.push_back(std::visit([&](const auto& value) -> NativeValue {
      using T = std::remove_cvref_t<decltype(value)>;
      if constexpr(std::is_same_v<T, Npc*>)
        return NativeValue::instance(host.bind(actorRecord(value)));
      else if constexpr(std::is_same_v<T, int32_t>)
        return NativeValue::integer(value);
      else if constexpr(std::is_same_v<T, float>)
        return NativeValue::real(value);
      else
        return NativeValue::str(value);
      }, argument));
    }
  auto res = host.run(name, native);
  if(res.started && res.ok && hasModAddedTrades && self != nullptr &&
     self->handle().aivar[49] > prevInvChapter &&
     !self->isDown()) {
    applyModAddedTrades(actorRecord(self));
    }
  return res;
  }

// ---------------------------------------------------------------------------
// Dialog instances, choices & execution
// ---------------------------------------------------------------------------

DialogInstance* RpgStoryProgramRunner::findInfo(uint32_t id) const {
  const auto it = dialogsById.find(id);
  return it != dialogsById.end() ? it->second : nullptr;
  }

std::string_view RpgStoryProgramRunner::dialogName(uint32_t id) const {
  if(const auto it = dialogIdentityById.find(id); it != dialogIdentityById.end())
    return it->second->name;
  return symbolName(id);
  }

std::optional<uint32_t> RpgStoryProgramRunner::dialogFunction(std::string_view name, bool condition) const {
  return withUpperOpName(name, [&](std::string_view key) -> std::optional<uint32_t> {
    const auto it = dialogIdentityByName.find(key);
    if(it != dialogIdentityByName.end()) {
      if(const auto* info = findInfo(it->second->id)) {
        const int32_t fn = condition ? info->condition : info->information;
        if(fn > 0)
          return uint32_t(fn);
        }
      }
    return std::nullopt;
    });
  }

bool RpgStoryProgramRunner::doesNpcKnowInfo(const NpcRecord& npc, size_t infoInstance) const {
  const uint32_t npcSym = static_cast<const NpcInstance&>(npc).symbol_index();
  return doesNpcKnowInfo(npcSym, uint32_t(infoInstance));
  }

bool RpgStoryProgramRunner::doesNpcKnowInfo(uint32_t npcSym, uint32_t infoId) const {
  return dlgKnownInfos.contains({npcSym, infoId});
  }

std::string RpgStoryProgramRunner::dialogId(uint32_t source) const {
  const auto it = links.dialogIds.find(source);
  return it == links.dialogIds.end() ? std::string(dialogName(source)) : it->second;
  }

void RpgStoryProgramRunner::setNpcInfoKnown(uint32_t npcSym, uint32_t infoId) {
  dlgKnownInfos.insert({npcSym, infoId});
  const std::string_view name = dialogName(infoId);
  if(!name.empty()) {
    rules.markKnownDialog(name);
    rules.markKnownDialog(dialogId(infoId));
    }
  }

void RpgStoryProgramRunner::skipImportantInfos(Npc& npc, Npc& player) {
  const uint32_t npcSym = rules.dialogOwner(uint32_t(npc.instanceSymbol()));
  const uint32_t plSym  = uint32_t(player.instanceSymbol());
  const auto it = dialogsByNpc.find(int32_t(npcSym));
  if(it == dialogsByNpc.end())
    return;
  for(DialogInstance* info : it->second) {
    if(info != nullptr && info->important != 0 && info->permanent == 0)
      setNpcInfoKnown(plSym, info->symbol_index());
    }
  }

int32_t RpgStoryProgramRunner::runDialogFunction(uint32_t id) {
  if(id == 0)
    return 0;
  auto& host = GameHost::inst();
  int32_t result = 0;
  if(host.dialogScriptFn && host.dialogScriptFn(id, result))
    return result;
  bool failed = false;
  const bool ran = runProgram(id, result, &failed);
  if(host.dialogStockResultFn)
    host.dialogStockResultFn(ran, failed);
  if(ran)
    return result;
  Tempest::Log::e("[story] no native dialog program for ", id);
  return 0;
  }

std::vector<DlgChoice> RpgStoryProgramRunner::collectStockDialogChoices(
    const std::shared_ptr<NpcRecord>& player,
    const std::shared_ptr<NpcRecord>& npc,
    const std::vector<uint32_t>& except,
    bool important) {
  std::vector<DlgChoice> choice;
  if(!player || !npc || dialogsInfo.empty())
    return choice;

  const auto playerInst = actorRecord(player);
  const auto npcInst    = actorRecord(npc);
  const uint32_t resident = npcInst ? npcInst->symbol_index() : uint32_t(npc->id);
  const uint32_t npcSym = rules.dialogOwner(resident);
  const uint32_t plSym  = playerInst ? playerInst->symbol_index() : uint32_t(player->id);

  ScopeObject selfScope(storyOwnedInstance("SELF"), npcInst);
  ScopeObject otherScope(storyOwnedInstance("OTHER"), playerInst);

  World* wrld    = activeWorld();
  Npc*   npcObj  = resolveNpc(npc.get());
  auto*  mh      = wrld != nullptr ? wrld->modHost() : nullptr;

  const auto npcDlgIt = dialogsByNpc.find(int32_t(npcSym));
  if(npcDlgIt == dialogsByNpc.end()) {
    if(GameHost::inst().dialogExtraFn)
      GameHost::inst().dialogExtraFn(npcSym, important, choice);
    sortChoices(choice);
    return choice;
    }

  const bool hasCanShowHook = (mh != nullptr && mh->hasDialogCanShowHook() && wrld != nullptr && npcObj != nullptr);

  for(DialogInstance* infoPtr : npcDlgIt->second) {
    if(infoPtr == nullptr)
      continue;
    DialogInstance& info = *infoPtr;
    if(disabledDialogInfoIds.contains(info.symbol_index()))
      continue;
    if((info.important != 0) != important)
      continue;

    const bool known = doesNpcKnowInfo(plSym, info.symbol_index());
    if(known && info.permanent == 0)
      continue;

    if(info.important != 0 && info.permanent != 0) {
      if(std::find(except.begin(), except.end(), uint32_t(info.information)) != except.end())
        continue;
      }

    bool valid = true;
    const CompiledDialogPatch* compiledPatch = nullptr;
    if(auto pIt = compiledDialogPatches.find(info.symbol_index()); pIt != compiledDialogPatches.end())
      compiledPatch = &pIt->second;
    const DialogDef* patchedDlg = compiledPatch != nullptr ? compiledPatch->def : nullptr;
    if(compiledPatch != nullptr && compiledPatch->condition.has_value()) {
      const auto& condProg = *compiledPatch->condition;
      if(condProg.error.empty() && !condProg.steps.empty()) {
        Npc* playerObj = resolveNpc(player.get());
        const auto cr = runStoryProgram(condProg, npcObj, playerObj, false);
        valid = cr.ok && cr.returned.type == NativeValue::Int && cr.returned.i != 0;
        } else {
        valid = false;
        }
      } else if(info.condition > 0) {
      valid = (runDialogFunction(uint32_t(info.condition)) != 0);
      }

    if(GameHost::inst().dialogFilterFn) {
      const DialogNodeRef ref{
        info.symbol_index(),
        info.condition > 0 ? uint32_t(info.condition) : 0u,
        info.information > 0 ? uint32_t(info.information) : 0u,
        info.npc > 0 ? uint32_t(info.npc) : 0u,
        };
      GameHost::inst().dialogFilterFn(ref, valid);
      }

    if(valid && (patchedDlg != nullptr || hasCanShowHook)) {
      const std::string_view npcSymName = (npcSym == resident && wrld != nullptr && npcObj != nullptr)
                                            ? wrld->npcSymbolName(npcObj)
                                            : symbolName(npcSym);
      if(patchedDlg != nullptr) {
        if(patchedDlg->disabled) {
          valid = false;
          } else if(auto* store = rules.modStateStore()) {
          const auto stockKnown = [this](std::string_view reqDlg) { return rules.hasKnownDialog(reqDlg); };
          if(!RpgStoryRuntime::checkDeclarativePrerequisites(
                *patchedDlg, *store, npcSymName, rules.storyChapterValue(), stockKnown))
            valid = false;
          }
        }
      if(valid && hasCanShowHook) {
        RealWorldAdapter adapter(*wrld);
        adapter.setSymbolBridge(rules.symbolBridge());
        DialogCanShowHookInput in;
        in.player    = adapter.heroId();
        in.npc       = npcObj->entityId();
        in.npcSymbol = std::string(npcSymName);
        in.important = important;
        in.dialogId  = compiledPatch != nullptr
                         ? compiledPatch->canonicalId
                         : dialogId(info.symbol_index());
        const auto hr = mh->evaluateDialogCanShow(adapter, in);
        if(hr.decided && !hr.visible)
          valid = false;
        }
      }

    if(!valid)
      continue;

    DlgChoice ch;
    ch.title      = info.description;
    ch.scriptFn   = uint32_t(info.information);
    ch.infoSymbol = info.symbol_index();
    ch.infoFn     = uint32_t(info.information);
    ch.handle     = &info;
    ch.isTrade    = (info.trade != 0);
    ch.sort       = info.nr;
    choice.emplace_back(std::move(ch));
    }

  if(GameHost::inst().dialogExtraFn)
    GameHost::inst().dialogExtraFn(npcSym, important, choice);

  sortChoices(choice);
  return choice;
  }

std::vector<DlgChoice> RpgStoryProgramRunner::updateDialog(const DlgChoice& dlg, Npc& player, Npc& npc) {
  std::vector<DlgChoice> ret;
  World* wrld = activeWorld();
  auto*  mh   = wrld != nullptr ? wrld->modHost() : nullptr;

  if(dlg.handle == nullptr) {
    if(dlg.external.rfind("modkit:", 0) == 0 && mh != nullptr && mh->hasMods() && wrld != nullptr) {
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      std::vector<ModDialogChoice> sub;
      mh->collectDialogSubChoices(adapter, std::string_view(dlg.external).substr(7),
                                  player.entityId(), npc.entityId(), dialogNpcSymbol(npc), sub);
      for(auto& mc : sub) {
        DlgChoice ch;
        ch.title    = std::move(mc.title);
        ch.sort     = mc.nr;
        ch.isTrade  = mc.isTrade;
        ch.external = "modkit:" + mc.dialogId + "#" + mc.choiceId;
        ret.emplace_back(std::move(ch));
        }
      }
    if(!dlg.external.empty() && GameHost::inst().dialogExtraChoicesFn)
      GameHost::inst().dialogExtraChoicesFn(dlg, ret);
    sortChoices(ret);
    return ret;
    }

  const DialogInstance& info = *dlg.handle;
  ScopeObject selfScope(storyOwnedInstance("SELF"), actorRecord(&npc));
  ScopeObject otherScope(storyOwnedInstance("OTHER"), actorRecord(&player));

  for(size_t i = 0; i < info.choices.size(); ++i) {
    const auto& sub = info.choices[i];
    if(GameHost::inst().dialogChoiceFilterFn) {
      const DialogNodeRef ref{
        info.symbol_index(),
        info.condition > 0 ? uint32_t(info.condition) : 0u,
        info.information > 0 ? uint32_t(info.information) : 0u,
        info.npc > 0 ? uint32_t(info.npc) : 0u,
        };
      if(!GameHost::inst().dialogChoiceFilterFn(ref, sub.function))
        continue;
      }
    DlgChoice ch;
    ch.title      = sub.text;
    ch.scriptFn   = uint32_t(sub.function);
    ch.infoSymbol = info.symbol_index();
    ch.infoFn     = uint32_t(info.information);
    ch.handle     = dlg.handle;
    ch.isTrade    = false;
    ch.sort       = int32_t(i);
    ret.push_back(std::move(ch));
    }

  if(mh != nullptr && mh->hasMods() && wrld != nullptr) {
    RealWorldAdapter adapter(*wrld);
    adapter.setSymbolBridge(rules.symbolBridge());
    const std::string canonicalId = dialogId(info.symbol_index());
    std::vector<ModDialogChoice> sub;
    mh->collectDialogSubChoices(adapter, canonicalId, player.entityId(), npc.entityId(),
                                dialogNpcSymbol(npc), sub);
    for(auto& mc : sub) {
      DlgChoice ch;
      ch.title    = std::move(mc.title);
      ch.sort     = mc.nr;
      ch.isTrade  = mc.isTrade;
      ch.external = "modkit:" + mc.dialogId + "#" + mc.choiceId;
      ret.emplace_back(std::move(ch));
      }
    }

  sortChoices(ret);
  return ret;
  }

DlgExecResult RpgStoryProgramRunner::execDialog(const DlgChoice& dlg, Npc& player, Npc& npc) {
  ScopeObject selfScope(storyOwnedInstance("SELF"), actorRecord(&npc));
  ScopeObject otherScope(storyOwnedInstance("OTHER"), actorRecord(&player));
  DlgExecResult execOut;

  World* wrld = activeWorld();
  auto*  mh   = wrld != nullptr ? wrld->modHost() : nullptr;

  if(dlg.handle == nullptr) {
    if(dlg.external.rfind("modkit:", 0) == 0 && mh != nullptr && mh->hasMods() && wrld != nullptr) {
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      const std::string_view tail = std::string_view(dlg.external).substr(7);
      const auto [dialogId, choiceId] = RpgStoryRuntime::splitDialogAndChoice(tail);
      const auto res = choiceId.empty()
                         ? mh->execDialogResult(adapter, dialogId, player.entityId(), npc.entityId(), dialogNpcSymbol(npc))
                         : mh->execDialogChoice(adapter, dialogId, choiceId, player.entityId(), npc.entityId(), dialogNpcSymbol(npc));
      execOut.openTrade = res.openTrade;
      execOut.endDialog = res.endDialog;
      return execOut;
      }
    if(!dlg.external.empty() && GameHost::inst().dialogExtraExecFn)
      GameHost::inst().dialogExtraExecFn(dlg, player, npc);
    return execOut;
    }

  DialogInstance& info = *dlg.handle;
  if(dlg.scriptFn == uint32_t(info.information)) {
    setNpcInfoKnown(uint32_t(player.instanceSymbol()), info.symbol_index());
    } else {
    info.choices.erase(
      std::remove_if(info.choices.begin(), info.choices.end(),
                     [fn = int32_t(dlg.scriptFn)](const DialogChoiceRecord& ch) { return ch.function == fn; }),
      info.choices.end());
    }

  // Allow Luau `dialog.exec` hook to override stock dialog execution.
  if(mh != nullptr && mh->hasDialogExecHook() && wrld != nullptr) {
    RealWorldAdapter adapter(*wrld);
    adapter.setSymbolBridge(rules.symbolBridge());
    DialogExecHookInput in;
    in.player    = player.entityId();
    in.npc       = npc.entityId();
    in.npcSymbol = std::string(dialogNpcSymbol(npc));
    in.dialogId  = dialogId(info.symbol_index());
    const auto hr = mh->evaluateDialogExec(adapter, in);
    if(hr.handled) {
      execOut.openTrade = hr.openTrade;
      execOut.endDialog = hr.endDialog;
      return execOut;
      }
    }

  resetAiOutOrderId();
  const CompiledDialogPatch* compiledPatch = nullptr;
  const DialogDef* patchedDlgDef = nullptr;
  if(dlg.scriptFn == uint32_t(info.information)) {
    if(auto pIt = compiledDialogPatches.find(info.symbol_index()); pIt != compiledDialogPatches.end()) {
      compiledPatch = &pIt->second;
      if(compiledPatch->def != nullptr && !compiledPatch->def->disabled)
        patchedDlgDef = compiledPatch->def;
      }
    }

  auto runCompiledIr = [&](const std::optional<storygraph::Program>& progOpt) {
    if(!progOpt.has_value())
      return;
    const auto& prog = *progOpt;
    if(!prog.error.empty() || prog.steps.empty())
      return;
    const auto irRes = runStoryProgram(prog, &npc, &player, true);
    if(!irRes.ok)
      Tempest::Log::e("[story] patched StoryIR on ", dialogName(info.symbol_index()), ": ", irRes.error);
    };

  if(compiledPatch != nullptr && patchedDlgDef != nullptr && compiledPatch->prepend.has_value())
    runCompiledIr(compiledPatch->prepend);

  if(compiledPatch != nullptr && patchedDlgDef != nullptr && compiledPatch->steps.has_value())
    runCompiledIr(compiledPatch->steps);
  else if(dlg.scriptFn > 0)
    (void)runDialogFunction(dlg.scriptFn);

  if(compiledPatch != nullptr && patchedDlgDef != nullptr && compiledPatch->append.has_value())
    runCompiledIr(compiledPatch->append);

  execOut.openTrade = dlg.isTrade;

  // Execute any declarative top-level `actions` patched onto this stock dialog (`#2212`).
  if(patchedDlgDef != nullptr && wrld != nullptr && !patchedDlgDef->actions.empty()) {
      const auto* dlgDef = patchedDlgDef;
      ModStateStore localState;
      ModStateStore* store = rules.modStateStore() != nullptr ? rules.modStateStore() : &localState;
      RealWorldAdapter adapter(*wrld);
      adapter.setSymbolBridge(rules.symbolBridge());
      const auto actRes = RpgStoryRuntime::executeActions(
        dlgDef->actions, rules.contentRegistry(), *store, adapter,
        player.entityId(), npc.entityId(), dlgDef->ownerMod,
        [this, &adapter](int32_t nextCh) {
          if(auto* w = activeWorld(); w != nullptr && w->modHost() != nullptr)
            w->modHost()->advanceStoryChapter(adapter, nextCh);
          else
            rules.story().advanceChapter(nextCh, 0, adapter);
          },
        [&adapter](std::string_view fn) { adapter.fireTrigger(fn); },
        [this, &adapter](const QuestRuntimeState& qs, std::string_view entry) {
          rules.syncModQuest(qs, entry);
          if(auto* w = activeWorld(); w != nullptr && w->modHost() != nullptr)
            w->modHost()->dispatchQuestChanged(adapter, qs, entry);
          },
        [this, &adapter](EntityId ent, int32_t) {
          if(auto* w = activeWorld(); w != nullptr && w->modHost() != nullptr)
            w->modHost()->checkLevelUp(adapter, ent);
          });
      if(actRes.openTrade)
        execOut.openTrade = true;
      if(actRes.endDialog)
        execOut.endDialog = true;
    }
  return execOut;
  }

// ---------------------------------------------------------------------------
// Ambient dialog routing
// ---------------------------------------------------------------------------

void RpgStoryProgramRunner::assignAmbientInfos(const std::shared_ptr<NpcRecord>& actor) {
  if(!actor || uint32_t(actor->type) >= 32u)
    return;
  const uint32_t typeBit = 1u << uint32_t(actor->type);
  const auto* inst       = static_cast<const NpcInstance*>(actor.get());
  const int32_t ownerId  = int32_t(rules.dialogOwner(inst->symbol_index()));
  auto assign=[&](uint32_t id) {
    auto* info=findInfo(id);
    if(!info || info->npc==ownerId) return;
    auto& previous=dialogsByNpc[info->npc];
    std::erase(previous,info);
    info->npc=ownerId;
    dialogsByNpc[ownerId].push_back(info);
    };
  for(const auto& sel : ambientSelectors) {
    if(actor->guild != sel.guild || (sel.types & typeBit) == 0)
      continue;
    if(sel.voice >= 0 && actor->voice != sel.voice)
      continue;
    if(!sel.suffix.empty()) {
      if(auto* slot = storyOwnedInstance("B_ASSIGNAMBIENTINFOS_" + sel.suffix + ".SLF"))
        *slot = actorRecord(actor);
      } else if(sel.guild == 11) {
      // Special Seeker (GIL_DMT) encounter dialog selector (`B_AssignDementorTalk`).
      if(auto* slot = storyOwnedInstance("B_ASSIGNDEMENTORTALK.SLF"))
        *slot = actorRecord(actor);
      if(actor->type == NpcType::G2_AMBIENT && sel.topics.empty()) {
        for(const auto name : {"DIA_AMBIENTDEMENTOR_EXIT", "DIA_AMBIENTDEMENTOR"}) {
          if(const auto id = symbolIndex(name); id && *id > 0) {
            assign(uint32_t(*id));
            }
          }
        continue;
        }
      }
    for(uint32_t topicId : sel.topics)
      assign(topicId);
    }
  }

// ---------------------------------------------------------------------------
// Story state
// ---------------------------------------------------------------------------

ScriptVars::Value RpgStoryProgramRunner::serializeSlotValue(const ScriptVars::Slot& slot) const {
  return std::visit([this](const auto& field) -> ScriptVars::Value {
    using T = std::decay_t<decltype(field)>;
    if constexpr(std::is_same_v<T, ScriptVars::Object>) {
      if(field == nullptr)
        return {};
      World* wrld = activeWorld();
      if(wrld == nullptr)
        return {};
      if(auto* npc = resolveNpc(field)) {
        const uint32_t id = wrld->npcId(npc);
        if(id != uint32_t(-1))
          return ScriptVars::Reference{ScriptVars::ReferenceKind::Npc, id, uint32_t(-1)};
        return {};
        }
      if(const auto* item = dynamic_cast<const ItemInstance*>(field.get())) {
        const uint32_t worldId = wrld->itmId(static_cast<const ItemRecord*>(item));
        if(worldId != uint32_t(-1))
          return ScriptVars::Reference{ScriptVars::ReferenceKind::WorldItem, worldId, uint32_t(-1)};
        for(uint32_t ownerId = 0; ownerId < wrld->npcCount(); ++ownerId) {
          if(const auto* npc = wrld->npcById(ownerId)) {
            const auto& inv   = npc->inventory();
            const auto  index = inv.indexOf(static_cast<const Item*>(item->user_ptr));
            const auto* owned = inv.itemByIndex(index);
            if(owned != nullptr && &owned->handle() == static_cast<const ItemRecord*>(item))
              return ScriptVars::Reference{ScriptVars::ReferenceKind::InventoryItem, ownerId, index};
            }
          }
        }
      return {};
      } else {
      using Elem = typename decltype(field.values)::value_type;
      return std::vector<Elem>(field.values.begin(), field.values.end());
      }
    }, slot);
  }

void RpgStoryProgramRunner::saveRuntimeState(Serialize& fout) const {
  World* wrld = activeWorld();
  std::optional<World::SaveItemRecordIndexScope> saveItemIndex;
  if(wrld != nullptr)
    saveItemIndex.emplace(*wrld);
  std::vector<ScriptVars::Row> rows;
  rows.reserve(state.slots().size());
  for(const auto& [id, slot] : state.slots()) {
    auto value = serializeSlotValue(slot);
    if(!std::holds_alternative<std::monostate>(value))
      rows.push_back({id, std::move(value)});
    }
  fout.write(uint32_t(rows.size()));
  for(const auto& row : rows)
    ScriptVars::writeRow(fout, row);
  }

void RpgStoryProgramRunner::loadRuntimeState(Serialize& fin) {
  finishChapterChange();
  uint32_t count = 0;
  fin.read(count);
  World* wrld = activeWorld();
  for(uint32_t i = 0; i < count; ++i) {
    const auto row = ScriptVars::readRow(fin);
    auto* slot = state.find(row.id);
    if(slot == nullptr)
      continue;
    std::visit([&](auto& value) {
      using T = std::decay_t<decltype(value)>;
      if constexpr(std::is_same_v<T, ScriptVars::Object>) {
        const auto* ref = std::get_if<ScriptVars::Reference>(&row.value);
        if(ref == nullptr || wrld == nullptr) {
          value.reset();
          return;
          }
        switch(ref->kind) {
          case ScriptVars::ReferenceKind::Npc: {
            auto* npc = wrld->npcById(ref->object);
            value = npc ? actorRecord(npc) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::WorldItem: {
            auto* item = wrld->itmById(ref->object);
            value = (item != nullptr && item->handlePtr()) ? std::static_pointer_cast<ItemInstance>(item->handlePtr()) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::InventoryItem: {
            const auto* npc = wrld->npcById(ref->object);
            auto* item = npc ? npc->inventory().itemByIndex(ref->item) : nullptr;
            value = (item != nullptr && item->handlePtr()) ? std::static_pointer_cast<ItemInstance>(item->handlePtr()) : nullptr;
            break;
            }
          case ScriptVars::ReferenceKind::None:
            value.reset();
            break;
          }
        } else {
        using Field = typename decltype(value.values)::value_type;
        const auto* saved = std::get_if<std::vector<Field>>(&row.value);
        if(saved != nullptr && saved->size() == value.values.size())
          std::copy(saved->begin(), saved->end(), value.values.begin());
        }
      }, *slot);
    }
  }

void RpgStoryProgramRunner::saveKnownDialogs(Serialize& fout) const {
  fout.write(uint32_t(dlgKnownInfos.size()));
  for(const auto& [npcSym, infoId] : dlgKnownInfos)
    fout.write(npcSym, infoId);
  }

void RpgStoryProgramRunner::loadKnownDialogs(Serialize& fin) {
  dlgKnownInfos.clear();
  uint32_t sz = 0;
  fin.read(sz);
  for(uint32_t i = 0; i < sz; ++i) {
    uint32_t f = 0, s = 0;
    fin.read(f, s);
    setNpcInfoKnown(f, s);
    }
  }

void RpgStoryProgramRunner::initNpcGlobals() {
  if(!loaded || !npcGlobals.has_value())
    return;
  if(auto chapter = globalInt(links.chapterGlobal); chapter && *chapter == npcGlobals->unsetChapter)
    setGlobalInt(links.chapterGlobal, npcGlobals->defaultChapter);
  for(const auto& [source, target] : npcGlobals->bindings) {
    if(auto* alias = ownedInstance(target)) {
      if(auto* npc = findNpcById(uint32_t(source)); npc != nullptr && npc->handlePtr())
        *alias = std::static_pointer_cast<NpcInstance>(npc->handlePtr());
      else
        alias->reset();
      }
    }
  }

void RpgStoryProgramRunner::saveDirectorSymbols(Serialize& fout) const {
  own.save(fout);
  }

bool RpgStoryProgramRunner::loadDirectorSymbols(Serialize& fin) {
  return own.load(fin);
  }

void RpgStoryProgramRunner::resetVarPointers() {
  for(auto& [id, slot] : state.slots()) {
    (void)id;
    auto* object = std::get_if<ScriptVars::Object>(&slot);
    if(object != nullptr && *object != nullptr &&
       ((*object)->instance_type() == &typeid(NpcInstance) ||
        (*object)->instance_type() == &typeid(ItemInstance)))
      object->reset();
    }
  }

void RpgStoryProgramRunner::syncRegistryPatches() {
  if(!loaded)
    return;
  const auto* reg = rules.contentRegistry();

  // Restore baseline stock dialogs before re-applying active patches.
  for(const auto& info : dialogsInfo) {
    if(!info)
      continue;
    if(auto it = baselineDialogs.find(info->symbol_index()); it != baselineDialogs.end())
      *info = it->second;
    }
  disabledDialogInfoIds.clear();
  compiledDialogPatches.clear();

  // Clear previously registered dynamic trade & progression overrides.
  for(const auto& [upperFn, tradeId] : patchedTradeFns) {
    (void)tradeId;
    nativeExternals.erase(storygraph::nativeOperationName(upperFn));
    }
  patchedTradeFns.clear();
  relocatedTradeIds.clear();
  hasModAddedTrades = false;
  lastAppliedPatchedTrade = {};
  for(const auto* op : {&links.attributeCost, &links.talentCost})
    if(!op->function.empty())
      nativeExternals.erase(storygraph::nativeOperationName(op->function));

  if(reg == nullptr) {
    rebuildDialogsByNpc();
    return;
    }

  auto toUpperSuffix = [](std::string_view canonicalId) {
    const size_t colon = canonicalId.find(':');
    const std::string_view suffix = (colon != std::string_view::npos) ? canonicalId.substr(colon + 1) : canonicalId;
    return toUpperAscii(suffix);
    };

  // Unpatched programs keep executing their imported bodies.
  using Actor = std::shared_ptr<NpcInstance>;
  if(reg->rulesProgressionPatched() && !links.attributeCost.function.empty()) {
    nativeExternals.insert_or_assign(storygraph::nativeOperationName(links.attributeCost.function),
      storygraph::makeNativeInternal(std::function<int32_t(Actor, int32_t)>{
        [this](Actor actor, int32_t id) {
          const auto& op = links.attributeCost;
          if(auto* slot = storyOwnedInstance(op.actor))
            *slot = actor;
          setGlobalInt(op.argument, id);
          int32_t cost = 0;
          if(const auto it = op.training.find(id); actor && it != op.training.end())
            cost = RpgProgression::attributeLearnCost(rules.contentRegistry()->rules(), it->second.attribute,
                                                      actor->aivar[it->second.index]);
          setGlobalInt(op.result, cost);
          return cost;
          }
        }));
    }
  if(reg->rulesProgressionPatched() && !links.talentCost.function.empty()) {
    nativeExternals.insert_or_assign(storygraph::nativeOperationName(links.talentCost.function),
      storygraph::makeNativeInternal(std::function<int32_t(Actor, int32_t, int32_t)>{
        [this](Actor actor, int32_t id, int32_t skill) {
          const auto& op = links.talentCost;
          if(auto* slot = storyOwnedInstance(op.actor))
            *slot = actor;
          setGlobalInt(op.argument, id);
          setGlobalInt(op.skill, skill);
          const auto it = op.training.find(id);
          const auto trained = actor && it != op.training.end() ? actor->aivar[it->second.index] : 0;
          const auto cost = RpgProgression::talentLearnCost(rules.contentRegistry()->rules(), id, skill, trained);
          setGlobalInt(op.result, cost);
          return cost;
          }
        }));
    }

  // 2. Patched / removed / relocated dialogs & trades from patchHistory().
  std::unordered_map<std::string, std::unordered_set<std::string>> patchedDialogFields;
  std::unordered_set<std::string> removedDialogIds;
  std::unordered_set<std::string> patchedTradeIds;
  std::unordered_set<std::string> removedTradeIds;

  for(const auto& rec : reg->patchHistory()) {
    if(rec.domain == "dialogs") {
      if(rec.op == "remove")
        removedDialogIds.insert(rec.targetId);
      else
        patchedDialogFields[rec.targetId].insert(rec.field);
      } else if(rec.domain == "trades") {
      if(rec.op == "remove") {
        removedTradeIds.insert(rec.targetId);
        } else {
        patchedTradeIds.insert(rec.targetId);
        if(rec.field.empty() || rec.field == "trader_id")
          relocatedTradeIds.insert(rec.targetId);
        }
      }
    }

  for(const auto& id : removedDialogIds) {
    if(const auto ident = links.dialogSources.find(reg->resolveCanonicalId(id)); ident != links.dialogSources.end())
      disabledDialogInfoIds.insert(ident->second);
    }
  for(const auto& [id, dlg] : reg->dialogs()) {
    if(!dlg.disabled)
      continue;
    if(const auto ident = links.dialogSources.find(reg->resolveCanonicalId(id)); ident != links.dialogSources.end())
      disabledDialogInfoIds.insert(ident->second);
    }
  for(const auto& [id, fields] : patchedDialogFields) {
    const auto* dlg = reg->findDialog(id);
    if(dlg == nullptr)
      continue;
    const auto ident = links.dialogSources.find(reg->resolveCanonicalId(id));
    if(ident == links.dialogSources.end())
      continue;
    if(dlg->disabled) {
      disabledDialogInfoIds.insert(ident->second);
      continue;
      }
    if(auto* info = findInfo(ident->second)) {
      const bool allFields = fields.contains("");
      if(allFields || fields.contains("title") || fields.contains("description"))
        info->description = dlg->title;
      if(allFields || fields.contains("nr"))
        info->nr = dlg->nr;
      if(allFields || fields.contains("important"))
        info->important = dlg->important ? 1 : 0;
      if(allFields || fields.contains("permanent"))
        info->permanent = dlg->permanent ? 1 : 0;
      if(allFields || fields.contains("trade"))
        info->trade = dlg->trade ? 1 : 0;
      if((allFields || fields.contains("npc")) && !dlg->npc.empty()) {
        if(const auto npcRtId = rules.findNpcInstance(dlg->npc))
          info->npc = int32_t(*npcRtId);
        }
      }
    }

  // Precompile StoryIR patches and cache registry DialogDef bindings once per registry sync,
  // avoiding RapidJSON parsing and canonical ID string allocations on every dialog open/choice.
  for(const auto& [id, dlg] : reg->dialogs()) {
    if(dlg.disabled)
      continue;
    const auto ident = links.dialogSources.find(reg->resolveCanonicalId(id));
    if(ident == links.dialogSources.end())
      continue;
    CompiledDialogPatch compiled;
    compiled.def         = &dlg;
    compiled.canonicalId = id;
    if(!dlg.conditionIrJson.empty())
      compiled.condition = parsePatchedStoryIr(dlg.conditionIrJson, true);
    if(!dlg.prependStepsIrJson.empty())
      compiled.prepend = parsePatchedStoryIr(dlg.prependStepsIrJson, false);
    if(!dlg.stepsIrJson.empty())
      compiled.steps = parsePatchedStoryIr(dlg.stepsIrJson, false);
    if(!dlg.appendStepsIrJson.empty())
      compiled.append = parsePatchedStoryIr(dlg.appendStepsIrJson, false);
    compiledDialogPatches.emplace(ident->second, std::move(compiled));
    }

  rebuildDialogsByNpc();

  // 3. Patched / removed / relocated / mod-added trades.
  for(const auto& [id, trade] : reg->trades()) {
    const bool modAdded = (trade.ownerMod != "base_gothic" && trade.ownerMod != "gothic");
    if(modAdded)
      hasModAddedTrades = true;
    if(!patchedTradeIds.contains(id) && !modAdded)
      continue;
    std::string upperFn = !trade.functionName.empty() ? toUpperAscii(trade.functionName) : toUpperSuffix(id);
    if(!upperFn.empty())
      patchedTradeFns[upperFn] = id;
    }
  for(const auto& id : removedTradeIds) {
    const std::string upperFn = toUpperSuffix(id);
    if(!upperFn.empty())
      patchedTradeFns[upperFn] = std::string{};
    }
  if(!relocatedTradeIds.empty())
    hasModAddedTrades = true;

  using ActorPtr = std::shared_ptr<NpcInstance>;
  for(const auto& [upperFn, tradeId] : patchedTradeFns) {
    (void)tradeId;
    nativeExternals.insert_or_assign(
      storygraph::nativeOperationName(upperFn),
      storygraph::makeNativeInternal(std::function<void(ActorPtr)>{
        [this, upperFn](const ActorPtr& actor) {
          applyPatchedTradesForTrader(actor, upperFn);
          }
        }));
    }
  }

bool RpgStoryProgramRunner::applyPatchedTrade(const std::shared_ptr<RecordInstance>& actor, const TradeDef& tradeDef) {
  auto* npc = resolveNpc(actor);
  const auto* reg = rules.contentRegistry();
  if(npc == nullptr || reg == nullptr || tradeDef.disabled)
    return true;

  RpgTradeInventory::apply(*npc, tradeDef, rules.storyChapterValue(), rules.modStateStore(), this);
  return true;
  }

bool RpgStoryProgramRunner::applyPatchedTradesForTrader(const std::shared_ptr<RecordInstance>& actor,
                                                        std::string_view functionName) {
  const std::string upper = toUpperAscii(functionName);
  const auto it = patchedTradeFns.find(upper);
  if(it == patchedTradeFns.end())
    return false;
  if(it->second.empty())
    return true; // removed stock trade
  const auto* reg = rules.contentRegistry();
  if(reg == nullptr)
    return true;
  if(const auto* def = reg->findTrade(it->second)) {
    if(relocatedTradeIds.contains(def->id) && !def->traderId.empty()) {
      const auto targetNpcId = rules.findNpcInstance(def->traderId);
      if(!targetNpcId || actor == nullptr || *targetNpcId != size_t(actor->symbol_index()))
        return true;
      }
    const bool ok = applyPatchedTrade(actor, *def);
    if(ok && actor != nullptr)
      lastAppliedPatchedTrade = {actor.get(), def->id};
    return ok;
    }
  return true;
  }

bool RpgStoryProgramRunner::applyModAddedTrades(const std::shared_ptr<RecordInstance>& actor) {
  const auto* reg = rules.contentRegistry();
  if(actor == nullptr || reg == nullptr || !hasModAddedTrades)
    return false;
  const uint32_t symId = actor->symbol_index();
  std::string lookupKey;
  if(const auto* npcArch = reg->findNpcByRuntimeId(symId)) {
    lookupKey = npcArch->id;
    } else {
    const std::string_view symName = symbolName(symId);
    if(symName.empty())
      return false;
    lookupKey = "base_gothic:" + toLowerAscii(symName);
    }
  bool applied = false;
  for(const auto* td : reg->tradesForTrader(lookupKey)) {
    if(td == nullptr)
      continue;
    const bool isStock = (td->ownerMod == "base_gothic" || td->ownerMod == "gothic");
    if(isStock && !relocatedTradeIds.contains(td->id))
      continue;
    if(lastAppliedPatchedTrade.first == actor.get() && lastAppliedPatchedTrade.second == td->id) {
      lastAppliedPatchedTrade = {};
      continue;
      }
    applied |= applyPatchedTrade(actor, *td);
    }
  return applied;
  }

void RpgStoryProgramRunner::giveDeathTrophies(Npc& npc) {
  const auto* reg = rules.contentRegistry();
  if(reg == nullptr) {
    rebuildDialogsByNpc();
    return;
    }
  const int32_t yes = intConstant("TRUE").value_or(1);
  RpgTrophyRuntime::MatchContext tctx;
  tctx.selfActor = &npc;
  tctx.aivarSpeciesIdx = intConstant("AIV_MM_REAL_ID").value_or(43);
  tctx.aivarGivenIdx   = intConstant("AIV_DEATHINVGIVEN").value_or(53);
  tctx.intConstant = [this](std::string_view s) -> std::optional<int32_t> {
    if(const auto c = intConstant(s))
      return c;
    if(const auto v = globalInt(s))
      return v;
    if(auto* br = rules.symbolBridge())
      return br->getInt(s);
    return std::nullopt;
    };
  tctx.symbolNpcId = [this](std::string_view s) -> std::optional<uint32_t> {
    const size_t idx = rules.findSymbolIndex(s);
    return idx != size_t(-1) ? std::optional<uint32_t>(uint32_t(idx)) : std::nullopt;
    };
  tctx.hasTalentIndex = [this, yes](size_t idx) -> bool {
    if(const auto* slot = state.find("PLAYER_TALENT_TAKEANIMALTROPHY")) {
      if(const auto* arr = std::get_if<ScriptVars::Array<int32_t>>(slot))
        return idx < arr->values.size() && arr->values[idx] == yes;
      }
    return false;
    };
  std::unordered_map<size_t, int32_t> cachedRolls;
  tctx.randomDrawRoll = [this, &npc, &cachedRolls](size_t drawIdx) -> std::optional<int32_t> {
    if(auto it = cachedRolls.find(drawIdx); it != cachedRolls.end())
      return it->second;
    const int32_t roll = int32_t(rules.rand(100, &npc));
    cachedRolls.emplace(drawIdx, roll);
    return roll;
    };
  const auto randFn = [this](uint32_t max, const Npc* who) { return rules.rand(max, who); };
  RpgTrophyRuntime::applyDeathTrophies(npc, *reg, randFn, tctx);
  }

void RpgStoryProgramRunner::settleNpcInventory(Npc& npc, Npc* other, bool death) {
  if(death && symbolName(uint32_t(npc.instanceSymbol())) == "GOLDMINECRAWLER") {
    const int32_t spawned      = globalInt("BLOODWYN_SPAWN").value_or(0);
    const int32_t minecrawlers = globalInt("MINECRAWLER_KILLED").value_or(0);
    if(spawned == 0 && minecrawlers >= 9) {
      Npc* bloodwyn = nullptr;
      if(const auto* slot = storyOwnedInstance("BLOODWYN"))
        bloodwyn = resolveNpc(*slot);
      if(bloodwyn == nullptr) {
        if(const auto id = symbolIndex("BLOODWYN"); id && *id > 0)
          bloodwyn = findNpcById(uint32_t(*id));
        }
      if(bloodwyn != nullptr) {
        if(auto* wrld = activeWorld()) {
          if(const auto* pt = wrld->findPoint("ADW_MINE_TO_MC_03"))
            bloodwyn->aiPush(AiQueue::aiTeleport(*pt));
          }
        rules.exchangeNpcRoutine(*bloodwyn, "MINE");
        }
      if(auto* wrld = activeWorld()) {
        if(auto* hero = wrld->player()) {
          const int32_t xp = intConstant("XP_ADDON_BLOODYWYN").value_or(500);
          if(xp > 0) {
            const RulesDef& rdef = rules.contentRegistry() != nullptr ? rules.contentRegistry()->rules() : RulesDef{};
            RpgProgression::applyLevelUpG2(rdef, *hero, xp, rules.levelUpCallback());
            }
          }
        }
      setGlobalInt("BLOODWYN_SPAWN", 1);
      } else {
      setGlobalInt("MINECRAWLER_KILLED", std::bit_cast<int32_t>(uint32_t(minecrawlers) + 1u));
      }
    }
  const int32_t prevInvChapter = npc.handle().aivar[49];
  callStoryFunction("B_GIVETRADEINV", &npc, other, {&npc});
  if(hasModAddedTrades && !death && !npc.isDown() &&
     npc.handle().aivar[49] > prevInvChapter) {
    applyModAddedTrades(actorRecord(&npc));
    }
  if(death)
    giveDeathTrophies(npc);
  callStoryFunction("B_CLEARRUNEINV", &npc, other, {&npc});
  }

} // namespace modkit
