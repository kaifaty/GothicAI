// Copyright © 2021-2024 GothicKit Contributors.
// SPDX-License-Identifier: MIT
// Copy of ZenKit 1.3.0 with project modifications.
// MIT license: converters/zengin/vendor/ZenKit/license.md (../../../converters/zengin/vendor/ZenKit/license.md).

#include "script.h"

#include "asset/program.h"

#include <algorithm>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>

namespace daedalus {
	namespace {
		std::optional<LogLevel> log_level;
	}

	Error::Error(std::string&& msg) : message(std::move(msg)) {}

	void set_log_level(LogLevel level) {
		log_level = level;
	}

	void log(LogLevel level, char const* component, char const* format, ...) {
		if (!log_level || level > *log_level) return;
		char message[4096] = {};
		va_list args;
		va_start(args, format);
		std::vsnprintf(message, sizeof message, format, args);
		va_end(args);
		const char* severity = "unknown";
		switch (level) {
		case LogLevel::ERROR: severity = "error"; break;
		case LogLevel::WARNING: severity = "warning"; break;
		case LogLevel::INFO: severity = "info"; break;
		case LogLevel::DEBUG: severity = "debug"; break;
		case LogLevel::TRACE: severity = "trace"; break;
		}
		std::fprintf(stderr, "[zenkit] %s %s: %s\n", component ? component : "Daedalus", severity, message);
	}

	DaedalusSymbolNotFound::DaedalusSymbolNotFound(std::string&& sym_name)
	    : DaedalusScriptError("symbol not found: " + sym_name), name(sym_name) {}

	DaedalusMemberRegistrationError::DaedalusMemberRegistrationError(DaedalusSymbol const* s, std::string&& msg)
	    : DaedalusScriptError("cannot register member " + s->name() + ": " + msg), sym(s) {}

	DaedalusInvalidRegistrationDataType::DaedalusInvalidRegistrationDataType(DaedalusSymbol const* s,
	                                                                         std::string&& provided)
	    : DaedalusMemberRegistrationError(s,
	                                      "wrong datatype: provided '" + provided + "' expected " +
	                                          DAEDALUS_DATA_TYPE_NAMES[static_cast<std::uint32_t>(s->type())]) {}

	DaedalusIllegalTypeAccess::DaedalusIllegalTypeAccess(DaedalusSymbol const* s, DaedalusDataType expected_dt)
	    : DaedalusIllegalAccess("illegal access of type " + std::to_string(static_cast<int32_t>(expected_dt)) +
	                            " on DaedalusSymbol " + s->name() + " which is another type (" +
	                            std::to_string(static_cast<int32_t>(s->type())) + ")"),
	      sym(s), expected(expected_dt) {}

	DaedalusIllegalIndexAccess::DaedalusIllegalIndexAccess(DaedalusSymbol const* s, std::size_t idx)
	    : DaedalusIllegalAccess("illegal access of out-of-bounds index " + std::to_string(idx) + " while reading " +
	                            s->name()),
	      sym(s), index(idx) {}

	DaedalusIllegalConstAccess::DaedalusIllegalConstAccess(DaedalusSymbol const* s)
	    : DaedalusIllegalAccess("illegal mutable access of const symbol " + s->name()), sym(s) {}

	DaedalusIllegalInstanceAccess::DaedalusIllegalInstanceAccess(DaedalusSymbol const* s, std::uint32_t parent)
	    : DaedalusIllegalAccess("illegal access of member " + s->name() +
	                            " which does not have the same parent "
	                            "class as the context instance (" +
	                            std::to_string(s->parent()) + " != " + std::to_string(parent) + ")"),
	      sym(s), expected_parent(parent) {}

	DaedalusUnboundMemberAccess::DaedalusUnboundMemberAccess(DaedalusSymbol const* s)
	    : DaedalusIllegalAccess("illegal access of unbound member " + s->name()), sym(s) {}

	DaedalusNoContextError::DaedalusNoContextError(DaedalusSymbol const* s)
	    : DaedalusIllegalAccess("illegal access of member " + s->name() + " without a context set."), sym(s) {}

	DaedalusIllegalContextType::DaedalusIllegalContextType(DaedalusSymbol const* s, std::type_info const& ctx)
	    : DaedalusIllegalAccess("cannot access member " + s->name() + " on context instance of type " + ctx.name() +
	                            " because this symbol is registered to instances of type " + s->registered_to().name()),
	      sym(s), context_type(ctx) {}

	DaedalusInstruction DaedalusInstruction::decode(std::span<std::byte const> code) {
		// Like ZenKit's memory reader: a short operand is zero-filled, and EOF reads zero.
		auto read = [&]<typename T>() {
			T value {};
			auto count = std::min(code.size(), sizeof value);
			if (count != 0) std::memcpy(&value, code.data(), count);
			code = code.subspan(count);
			return value;
		};
		DaedalusInstruction s {};
		s.op = static_cast<DaedalusOpcode>(read.template operator()<std::uint8_t>());
		s.size = 1;

		switch (s.op) {
		case DaedalusOpcode::BL:
		case DaedalusOpcode::BZ:
		case DaedalusOpcode::B:
			s.address = read.template operator()<std::uint32_t>();
			s.size += sizeof(std::uint32_t);
			break;
		case DaedalusOpcode::PUSHI:
			s.immediate = read.template operator()<std::int32_t>();
			s.size += sizeof(std::uint32_t);
			break;
		case DaedalusOpcode::BE:
		case DaedalusOpcode::PUSHV:
		case DaedalusOpcode::PUSHVI:
		case DaedalusOpcode::GMOVI:
			s.symbol = read.template operator()<std::uint32_t>();
			s.size += sizeof(std::uint32_t);
			break;
		case DaedalusOpcode::PUSHVV:
			s.symbol = read.template operator()<std::uint32_t>();
			s.index = read.template operator()<std::uint8_t>();
			s.size += sizeof(std::uint32_t) + sizeof(std::uint8_t);
			break;
		default:
			break;
		}

		return s;
	}

	asset::ProgramRecord DaedalusScript::export_program() const {
		if (!_m_text) throw DaedalusScriptError {"cannot export an unloaded program"};

		asset::ProgramRecord program;
		program.version = _m_version;
		program.symbols.reserve(_m_symbols.size());
		for (auto const& sym : _m_symbols) {
			auto& record = program.symbols.emplace_back();
			record.name = sym._m_name;
			record.generated = sym._m_generated;
			record.type = static_cast<uint32_t>(sym._m_type);
			record.count = sym._m_count;
			record.flags = sym._m_flags;
			record.address = sym._m_address;
			record.parent = sym._m_parent;
			record.class_offset = sym._m_class_offset;
			record.member_offset = sym._m_member_offset;
			record.class_size = sym._m_class_size;
			record.return_type = static_cast<uint32_t>(sym._m_return_type);
			record.file_index = sym._m_file_index;
			record.line_start = sym._m_line_start;
			record.line_count = sym._m_line_count;
			record.char_start = sym._m_char_start;
			record.char_count = sym._m_char_count;

			if (sym.is_member()) continue;
			switch (sym.type()) {
			case DaedalusDataType::INT:
				record.int_values.resize(sym._m_count);
				std::copy_n(sym.int_data(), sym._m_count, record.int_values.begin());
				break;
			case DaedalusDataType::FLOAT:
				record.float_bits.resize(sym._m_count);
				if (sym._m_count != 0) {
					std::memcpy(record.float_bits.data(),
					            sym.float_data(),
					            sym._m_count * sizeof(std::uint32_t));
				}
				break;
			case DaedalusDataType::STRING:
				record.string_values.resize(sym._m_count);
				std::copy_n(sym.string_data(),
				            sym._m_count,
				            record.string_values.begin());
				break;
			default:
				// FUNCTION variables have an uninitialized runtime slot, not a source value.
				break;
			}
		}

		program.bytecode = _m_text->bytes;
		return program;
	}

	DaedalusScript DaedalusScript::from_program(asset::ProgramRecord program) {
		if (program.symbols.size() > std::numeric_limits<std::uint32_t>::max() - 1 - MAX_ADDED_SYMBOLS) {
			throw DaedalusScriptError {"program has too many symbols"};
		}
		if (program.bytecode.size() > std::numeric_limits<std::uint32_t>::max()) {
			throw DaedalusScriptError {"program bytecode is too large"};
		}

		DaedalusScript script;
		script._m_version = program.version;
		auto symbol_count = static_cast<std::uint32_t>(program.symbols.size());
		script._m_symbols.reserve(symbol_count + 1 + MAX_ADDED_SYMBOLS);
		script._m_symbols.resize(symbol_count);
		script._m_symbols_by_name.reserve(symbol_count + 1);
		script._m_symbols_by_address.reserve(symbol_count);
		for (std::uint32_t i = 0; i < symbol_count; ++i) {
			auto& record = program.symbols[i];
			bool member = (record.flags & DaedalusSymbolFlag::MEMBER) != 0;
			if (record.int_values.size() != (!member && static_cast<DaedalusDataType>(record.type) == DaedalusDataType::INT ? record.count : 0) ||
			    record.float_bits.size() != (!member && static_cast<DaedalusDataType>(record.type) == DaedalusDataType::FLOAT ? record.count : 0) ||
			    record.string_values.size() != (!member && static_cast<DaedalusDataType>(record.type) == DaedalusDataType::STRING ? record.count : 0)) {
				throw DaedalusScriptError {"invalid program values for symbol " + std::to_string(i)};
			}

			auto& sym = script._m_symbols[i];
			sym._m_name = std::move(record.name);
			sym._m_generated = record.generated;
			sym._m_type = static_cast<DaedalusDataType>(record.type);
			sym._m_count = record.count;
			sym._m_flags = record.flags;
			sym._m_address = record.address;
			sym._m_parent = record.parent;
			sym._m_class_offset = record.class_offset;
			sym._m_member_offset = record.member_offset;
			sym._m_class_size = record.class_size;
			sym._m_return_type = static_cast<DaedalusDataType>(record.return_type);
			sym._m_file_index = record.file_index;
			sym._m_line_start = record.line_start;
			sym._m_line_count = record.line_count;
			sym._m_char_start = record.char_start;
			sym._m_char_count = record.char_count;

			if (!sym.is_member()) {
				switch (sym.type()) {
				case DaedalusDataType::INT: {
					std::unique_ptr<std::int32_t[]> values {new std::int32_t[sym._m_count]};
					std::copy(record.int_values.begin(), record.int_values.end(), values.get());
					sym._m_value = std::move(values);
					break;
				}
				case DaedalusDataType::FLOAT: {
					std::unique_ptr<float[]> values {new float[sym._m_count]};
					if (sym._m_count != 0) {
						std::memcpy(values.get(), record.float_bits.data(), sym._m_count * sizeof(std::uint32_t));
					}
					sym._m_value = std::move(values);
					break;
				}
				case DaedalusDataType::STRING: {
					std::unique_ptr<std::string[]> values {new std::string[sym._m_count]};
					std::move(record.string_values.begin(), record.string_values.end(), values.get());
					sym._m_value = std::move(values);
					break;
				}
				case DaedalusDataType::INSTANCE:
					sym._m_value = std::shared_ptr<DaedalusInstance> {nullptr};
					break;
				case DaedalusDataType::FUNCTION:
					if (!sym.is_const()) {
						// Match source loading: this slot is initialized only by subsequent execution.
						sym._m_value = std::unique_ptr<std::int32_t[]>(new std::int32_t[1]);
					}
					break;
				default:
					break;
				}
			}

			script._m_symbols_by_name[sym.name()] = i;
			sym._m_index = i;
			if (sym.type() == DaedalusDataType::PROTOTYPE || sym.type() == DaedalusDataType::INSTANCE ||
			    (sym.type() == DaedalusDataType::FUNCTION && sym.is_const() && !sym.is_member())) {
				script._m_symbols_by_address[sym.address()] = i;
			}
		}
		script._m_text = std::make_unique<Bytecode>();
		script._m_text->bytes = std::move(program.bytecode);
		return script;
	}

	DaedalusInstruction DaedalusScript::instruction_at(std::uint32_t address) const {
		if (metadata_audit_active()) abort_metadata_access(address, nullptr);
		// Out-of-range seeks leave the cursor unchanged, as in ZenKit's memory reader.
		if (address <= _m_text->bytes.size()) _m_text->position = address;
		auto code = std::span<std::byte const>(_m_text->bytes).subspan(_m_text->position);
		auto instruction = DaedalusInstruction::decode(code);
		_m_text->position += std::min(code.size(), std::size_t(instruction.size));
		return instruction;
	}

	void DaedalusScript::abort_metadata_access(std::uint32_t address, const char* symbol) const {
		if (symbol != nullptr) {
			std::fprintf(stderr, "native-script-audit: bytecode execution attempted program=%s symbol=%s pc=%" PRIu32 " (metadata only)\n",
			             _m_metadata_audit_program.c_str(), symbol, address);
		} else {
			std::fprintf(stderr, "native-script-audit: bytecode read attempted program=%s pc=%" PRIu32 " (metadata only)\n",
			             _m_metadata_audit_program.c_str(), address);
		}
		std::fflush(stderr);
		// A compatibility handler may ignore a script error. The diagnostic must stop at the first access.
		std::_Exit(EXIT_FAILURE);
	}

	DaedalusSymbol const* DaedalusScript::find_symbol_by_index(std::uint32_t index) const {
		if (index >= _m_symbols.size()) {
			return nullptr;
		}
		return &_m_symbols[index];
	}

	DaedalusSymbol const* DaedalusScript::find_symbol_by_name(std::string_view name) const {
		std::string up {name};
		std::transform(up.begin(), up.end(), up.begin(), toupper);

		if (auto it = _m_symbols_by_name.find(up); it != _m_symbols_by_name.end()) {
			return find_symbol_by_index(it->second);
		}

		return nullptr;
	}

	DaedalusSymbol const* DaedalusScript::find_symbol_by_address(std::uint32_t address) const {
		if (auto it = _m_symbols_by_address.find(address); it != _m_symbols_by_address.end()) {
			return find_symbol_by_index(it->second);
		}

		return nullptr;
	}

	DaedalusSymbol* DaedalusScript::find_symbol_by_index(std::uint32_t index) {
		if (index >= _m_symbols.size()) {
			return nullptr;
		}
		return &_m_symbols[index];
	}

	DaedalusSymbol* DaedalusScript::find_symbol_by_name(std::string_view name) {
		std::string up {name};
		std::transform(up.begin(), up.end(), up.begin(), toupper);

		if (auto it = _m_symbols_by_name.find(up); it != _m_symbols_by_name.end()) {
			return find_symbol_by_index(it->second);
		}

		return nullptr;
	}

	DaedalusSymbol* DaedalusScript::find_symbol_by_address(std::uint32_t address) {
		if (auto it = _m_symbols_by_address.find(address); it != _m_symbols_by_address.end()) {
			return find_symbol_by_index(it->second);
		}

		return nullptr;
	}

	void DaedalusScript::enumerate_instances_by_class_name(std::string_view name,
	                                                       std::function<void(DaedalusSymbol&)> const& callback) {
		auto* cls = find_symbol_by_name(name);
		if (cls == nullptr) return;

		std::vector<uint32_t> prototypes {};
		for (auto& sym : _m_symbols) {
			if (sym.type() == DaedalusDataType::PROTOTYPE && sym.parent() == cls->index()) {
				prototypes.push_back(sym.index());
			} else if (sym.type() == DaedalusDataType::INSTANCE && sym.is_const() &&
			           (std::find(prototypes.begin(), prototypes.end(), sym.parent()) != prototypes.end() ||
			            sym.parent() == cls->index())) {
				callback(sym);
			}
		}
	}

	std::span<DaedalusSymbol> DaedalusScript::find_parameters_for_function(DaedalusSymbol const* parent) {
		return std::span<DaedalusSymbol>(_m_symbols.begin() + parent->index() + 1,
		                                 _m_symbols.begin() + parent->index() + parent->count() + 1);
	}

	std::span<DaedalusSymbol> DaedalusScript::find_locals_for_function(DaedalusSymbol const* parent) {
		std::uint32_t const first = parent->index() + 1 + parent->count();
		for (size_t i = first; i < _m_symbols.size(); ++i) {
			auto& name = _m_symbols[i].name();
			if (name.find(parent->name()) == 0 && name.size() >= parent->name().size() &&
			    name[parent->name().size()] == '.') {
				continue;
			}
			return std::span<DaedalusSymbol>(_m_symbols.begin() + first, _m_symbols.begin() + i);
		}
		return {};
	}

	std::span<DaedalusSymbol const> DaedalusScript::find_parameters_for_function(DaedalusSymbol const* parent) const {
		return std::span<DaedalusSymbol const>(_m_symbols.begin() + parent->index() + 1,
		                                       _m_symbols.begin() + parent->index() + parent->count() + 1);
	}

	std::vector<DaedalusSymbol*> DaedalusScript::find_class_members(DaedalusSymbol const& cls) {
		std::vector<DaedalusSymbol*> members {};

		for (auto& sym : _m_symbols) {
			if (!sym.is_member() || sym.parent() != cls.index()) continue;
			members.push_back(&sym);
		}

		return members;
	}

	void DaedalusScript::register_as_opaque(DaedalusSymbol* sym) {
		auto members = find_class_members(*sym);

		auto registered_to = &typeid(DaedalusOpaqueInstance);
		uint32_t class_size = 0;

		for (auto* member : members) {
			member->_m_registered_to = registered_to;

			switch (member->type()) {
			case DaedalusDataType::VOID:
			case DaedalusDataType::FLOAT:
			case DaedalusDataType::INT:
			case DaedalusDataType::CLASS:
			case DaedalusDataType::FUNCTION:
			case DaedalusDataType::PROTOTYPE:
			case DaedalusDataType::INSTANCE:
				member->_m_member_offset = class_size;
				class_size += 4 * member->count();
				break;
			case DaedalusDataType::STRING: {
				auto align = alignof(std::string);
				auto offset = class_size;

				auto remain = offset % align;
				auto offset_remain = remain == 0 ? 0 : align - remain;

				class_size += offset_remain;
				member->_m_member_offset = class_size;

				class_size += sizeof(std::string) * member->count();
				break;
			}
			}
		}

		sym->_m_registered_to = registered_to;
		sym->_m_class_size = class_size;
	}

	DaedalusSymbol* DaedalusScript::add_temporary_strings_symbol() {
		DaedalusSymbol sym {};
		sym._m_name = "$PHOENIX_FAKE_STRINGS";
		sym._m_generated = true;
		sym._m_type = DaedalusDataType::STRING;
		sym._m_count = 1;
		sym._m_value = std::unique_ptr<std::string[]> {new std::string[sym._m_count]};
		sym._m_index = static_cast<std::uint32_t>(_m_symbols.size());

		return &_m_symbols.emplace_back(std::move(sym));
	}

	DaedalusSymbol* DaedalusScript::add_int_symbol(std::string_view name) {
		std::string up {name};
		std::transform(up.begin(), up.end(), up.begin(), toupper);
		if (up.empty() || _m_symbols_by_name.find(up) != _m_symbols_by_name.end()) return nullptr;
		if (_m_symbols.size() >= _m_symbols.capacity()) return nullptr; // growing would move every symbol

		DaedalusSymbol sym {};
		sym._m_name = up;
		sym._m_generated = true;
		sym._m_type = DaedalusDataType::INT;
		sym._m_count = 1;
		sym._m_value = std::unique_ptr<std::int32_t[]> {new std::int32_t[1] {0}};
		sym._m_index = static_cast<std::uint32_t>(_m_symbols.size());
		_m_symbols_by_name[up] = sym._m_index;

		return &_m_symbols.emplace_back(std::move(sym));
	}

	DaedalusSymbol* DaedalusScript::add_instance_symbol(std::string_view name, DaedalusSymbol const& like) {
		std::string up {name};
		std::transform(up.begin(), up.end(), up.begin(), toupper);
		if (up.empty() || _m_symbols_by_name.find(up) != _m_symbols_by_name.end()) return nullptr;
		if (like.type() != DaedalusDataType::INSTANCE || like._m_address < 0) return nullptr;
		if (_m_symbols.size() >= _m_symbols.capacity()) return nullptr; // growing would move every symbol

		DaedalusSymbol sym {};
		sym._m_name = up;
		sym._m_generated = true;
		sym._m_type = DaedalusDataType::INSTANCE;
		sym._m_flags = like._m_flags;
		sym._m_count = like._m_count;
		sym._m_address = like._m_address;
		sym._m_parent = like._m_parent;
		sym._m_file_index = like._m_file_index;
		sym._m_line_start = like._m_line_start;
		sym._m_line_count = like._m_line_count;
		sym._m_char_start = like._m_char_start;
		sym._m_char_count = like._m_char_count;
		sym._m_value = std::shared_ptr<DaedalusInstance> {};
		sym._m_index = static_cast<std::uint32_t>(_m_symbols.size());
		// not by address: that stays the instance it was made like
		_m_symbols_by_name[up] = sym._m_index;

		return &_m_symbols.emplace_back(std::move(sym));
	}

	std::uint32_t DaedalusScript::size() const noexcept {
		return static_cast<std::uint32_t>(_m_text->bytes.size());
	}

	std::string const& DaedalusSymbol::get_string(std::uint16_t index, DaedalusInstance const* context) const {
		if (type() != DaedalusDataType::STRING) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::STRING);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				return reinterpret_cast<DaedalusTransientInstance const&>(*context).get_string(*this, index);
			}

			return *get_member_ptr<std::string>(index, context);
		}

		return string_data()[index];
	}

	float DaedalusSymbol::get_float(std::uint16_t index, DaedalusInstance const* context) const {
		if (type() != DaedalusDataType::FLOAT) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::FLOAT);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				return reinterpret_cast<DaedalusTransientInstance const&>(*context).get_float(*this, index);
			}

			return *get_member_ptr<float>(static_cast<uint8_t>(index), context);
		}

		return float_data()[index];
	}

	std::int32_t DaedalusSymbol::get_int(std::uint16_t index, DaedalusInstance const* context) const {
		if (type() != DaedalusDataType::INT && type() != DaedalusDataType::FUNCTION) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::INT);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				return reinterpret_cast<DaedalusTransientInstance const&>(*context).get_int(*this, index);
			}

			return *get_member_ptr<std::int32_t>(index, context);
		}

		return int_data()[index];
	}

	void DaedalusSymbol::set_string(std::string_view value, std::uint16_t index, DaedalusInstance* context) {
		if (type() != DaedalusDataType::STRING) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::STRING);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				reinterpret_cast<DaedalusTransientInstance&>(*context).set_string(*this, index, value);
				return;
			}

			*get_member_ptr<std::string>(index, context) = value;
		} else {
			string_data()[index] = value;
		}
	}

	void DaedalusSymbol::set_float(float value, std::uint16_t index, DaedalusInstance* context) {
		if (type() != DaedalusDataType::FLOAT) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::FLOAT);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				reinterpret_cast<DaedalusTransientInstance&>(*context).set_float(*this, index, value);
				return;
			}

			*get_member_ptr<float>(index, context) = value;
		} else {
			float_data()[index] = value;
		}
	}

	void DaedalusSymbol::set_int(std::int32_t value, std::uint16_t index, DaedalusInstance* context) {
		if (type() != DaedalusDataType::INT && type() != DaedalusDataType::FUNCTION) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::INT);
		}
		if (count() <= index) {
			throw DaedalusIllegalIndexAccess(this, index);
		}

		if (is_member()) {
			if (context == nullptr) {
				throw DaedalusNoContextError(this);
			}

			if (context->symbol_index() == static_cast<uint32_t>(-1) &&
			    context->_m_type == &typeid(DaedalusTransientInstance)) {
				reinterpret_cast<DaedalusTransientInstance&>(*context).set_int(*this, index, value);
				return;
			}

			*get_member_ptr<std::int32_t>(index, context) = value;
		} else {
			int_data()[index] = value;
		}
	}

	void DaedalusSymbol::bind_global_int(std::int32_t& value) {
		if (type() != DaedalusDataType::INT || is_member() || is_const() || count() != 1 ||
		    !std::holds_alternative<std::unique_ptr<std::int32_t[]>>(_m_value)) {
			throw DaedalusScriptError {"cannot bind mutable global integer " + name()};
		}

		value = get_int();
		_m_value = &value;
	}

	std::span<std::int32_t> DaedalusSymbol::bound_global_int() {
		if (const auto* bound = std::get_if<std::int32_t*>(&_m_value))
			return {*bound, count()};
		return {};
	}

	std::int32_t* DaedalusSymbol::int_data() const {
		if (const auto* bound = std::get_if<std::int32_t*>(&_m_value))
			return *bound;
		return std::get<std::unique_ptr<std::int32_t[]>>(_m_value).get();
	}

	float* DaedalusSymbol::float_data() const {
		if (const auto* bound = std::get_if<float*>(&_m_value))
			return *bound;
		return std::get<std::unique_ptr<float[]>>(_m_value).get();
	}

	void DaedalusSymbol::bind_global_string(std::string& value) {
		if (type() != DaedalusDataType::STRING || is_member() || is_const() || count() != 1 ||
		    !std::holds_alternative<std::unique_ptr<std::string[]>>(_m_value)) {
			throw DaedalusScriptError {"cannot bind mutable global string " + name()};
		}

		value = get_string();
		_m_value = &value;
	}

	std::span<std::string> DaedalusSymbol::bound_global_string() {
		if (const auto* bound = std::get_if<std::string*>(&_m_value))
			return {*bound, count()};
		return {};
	}

	std::string* DaedalusSymbol::string_data() const {
		if (const auto* bound = std::get_if<std::string*>(&_m_value))
			return *bound;
		return std::get<std::unique_ptr<std::string[]>>(_m_value).get();
	}

	template<class T>
	std::unique_ptr<T[]> DaedalusSymbol::take_global_values(DaedalusDataType expected) {
		auto* values = std::get_if<std::unique_ptr<T[]>>(&_m_value);
		if (type() != expected || is_member() || is_const() || values == nullptr) {
			throw DaedalusScriptError {"cannot transfer global storage for " + name()};
		}

		auto owned = std::move(*values);
		_m_value = owned.get();
		return owned;
	}

	std::unique_ptr<std::int32_t[]> DaedalusSymbol::take_global_int() {
		return take_global_values<std::int32_t>(DaedalusDataType::INT);
	}

	std::unique_ptr<float[]> DaedalusSymbol::take_global_float() {
		return take_global_values<float>(DaedalusDataType::FLOAT);
	}

	std::unique_ptr<std::string[]> DaedalusSymbol::take_global_string() {
		return take_global_values<std::string>(DaedalusDataType::STRING);
	}

	void DaedalusSymbol::bind_global_instance(std::shared_ptr<DaedalusInstance>& value) {
		auto* instance = std::get_if<std::shared_ptr<DaedalusInstance>>(&_m_value);
		if (type() != DaedalusDataType::INSTANCE || instance == nullptr) {
			throw DaedalusScriptError {"cannot bind global instance " + name()};
		}

		value = std::move(*instance);
		_m_value = &value;
	}

	std::shared_ptr<DaedalusInstance>& DaedalusSymbol::instance_data() {
		if (const auto* bound = std::get_if<std::shared_ptr<DaedalusInstance>*>(&_m_value))
			return **bound;
		return std::get<std::shared_ptr<DaedalusInstance>>(_m_value);
	}

	std::shared_ptr<DaedalusInstance> const& DaedalusSymbol::get_instance() {
		if (type() != DaedalusDataType::INSTANCE) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::INSTANCE);
		}

		return instance_data();
	}

	void DaedalusSymbol::set_instance(std::shared_ptr<DaedalusInstance> const& inst) {
		if (type() != DaedalusDataType::INSTANCE) {
			throw DaedalusIllegalTypeAccess(this, DaedalusDataType::INSTANCE);
		}

		instance_data() = inst;
	}

	void DaedalusSymbol::grow(uint32_t n) {
		auto& value = this->_m_value;

		if (std::holds_alternative<std::unique_ptr<std::string[]>>(value)) {
			auto new_value = std::make_unique<std::string[]>(this->_m_count + n);
			auto& old_value = std::get<std::unique_ptr<std::string[]>>(value);

			// Move strings from the current value into the new, larger array.
			for (uint32_t i = 0; i < this->_m_count; ++i) {
				new_value[i] = std::move(old_value[i]);
			}

			this->_m_value = std::move(new_value);
		} else if (std::holds_alternative<std::unique_ptr<std::int32_t[]>>(value)) {
			auto new_value = std::make_unique<std::int32_t[]>(this->_m_count + n);
			auto& old_value = std::get<std::unique_ptr<std::int32_t[]>>(value);

			std::copy_n(&old_value[0], this->_m_count, &new_value[0]);
			this->_m_value = std::move(new_value);
		} else if (std::holds_alternative<std::unique_ptr<float[]>>(value)) {
			auto new_value = std::make_unique<float[]>(this->_m_count + n);
			auto& old_value = std::get<std::unique_ptr<float[]>>(value);

			std::copy_n(&old_value[0], this->_m_count, &new_value[0]);
			this->_m_value = std::move(new_value);
		} else {
			// Cannot grow other symbol types.
			throw DaedalusIllegalTypeAccess(this, this->type());
		}

		this->_m_count = this->_m_count + n;
	}

	void DaedalusSymbol::set_access_trap_enable(bool enable) noexcept {
		if (enable)
			_m_flags |= DaedalusSymbolFlag::TRAP_ACCESS;
		else
			_m_flags &= ~DaedalusSymbolFlag::TRAP_ACCESS;
	}

	void daedalus::DaedalusSymbol::set_local_variables_enable(bool enable) noexcept {
		if (enable)
			_m_flags |= DaedalusSymbolFlag::FUNC_LOCALS;
		else
			_m_flags &= ~DaedalusSymbolFlag::FUNC_LOCALS;
	}

	DaedalusOpaqueInstance::DaedalusOpaqueInstance(DaedalusSymbol const& sym,
	                                               std::vector<DaedalusSymbol*> const& members) {
		size_t str_count = 0;
		for (auto* member : members) {
			if (member->type() != DaedalusDataType::STRING) continue;
			str_count += member->count();
		}

		_m_storage.reset(new uint8_t[sym.class_size()]);
		_m_strings.resize(str_count, nullptr);

		str_count = 0;
		for (auto* member : members) {
			unsigned offset = member->offset_as_member();

			for (auto i = 0U; i < member->count(); ++i) {
				switch (member->type()) {
				case DaedalusDataType::FLOAT:
					this->construct_at<float>(offset, 0.f);
					offset += 4;
					break;
				case DaedalusDataType::INT:
					this->construct_at<int>(offset, 0);
					offset += 4;
					break;
				case DaedalusDataType::STRING:
					_m_strings[str_count] = this->construct_at<std::string>(offset, "");
					str_count++;
					offset += sizeof(std::string);
					break;
				case DaedalusDataType::FUNCTION:
					this->construct_at<int>(offset, 0);
					offset += 4;
					break;
				case DaedalusDataType::CLASS:
				case DaedalusDataType::PROTOTYPE:
				case DaedalusDataType::INSTANCE:
				case DaedalusDataType::VOID:
					this->construct_at<int>(offset);
					offset += 4;
					break;
				}
			}
		}
	}

	DaedalusOpaqueInstance::~DaedalusOpaqueInstance() {
		for (auto& i : _m_strings)
			i->std::string::~string();
	}

	template <typename T, typename... Args>
	T* DaedalusOpaqueInstance::construct_at(size_t offset, Args&&... args) {
		auto align = alignof(T);
		auto remain = offset % align;
		auto real_offset = remain == 0 ? offset : offset + (align - remain);
		return new (static_cast<void*>(&_m_storage[real_offset])) T(std::forward<Args>(args)...);
	}

	DaedalusTransientInstance::DaedalusTransientInstance() {
		_m_type = &typeid(DaedalusTransientInstance);
	}
} // namespace daedalus
