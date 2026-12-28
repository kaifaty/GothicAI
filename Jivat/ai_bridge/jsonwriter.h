#pragma once

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <cstdint>
#include <string>
#include <string_view>

// Root-agnostic RapidJSON builder for arbitrary JSON values, arrays, and objects.
class JsonBuilder final {
  public:
    JsonBuilder():wr(buf) {}

    JsonBuilder& startObject()                  { wr.StartObject(); return *this; }
    JsonBuilder& endObject()                    { wr.EndObject();   return *this; }
    JsonBuilder& startArray()                   { wr.StartArray();  return *this; }
    JsonBuilder& endArray()                     { wr.EndArray();    return *this; }

    JsonBuilder& str(std::string_view key, std::string_view v) { name(key); string(v); return *this; }
    JsonBuilder& num(std::string_view key, double v)           { name(key); wr.Double(v); return *this; }
    JsonBuilder& integer(std::string_view key, int64_t v)      { name(key); wr.Int64(v); return *this; }
    JsonBuilder& boolean(std::string_view key, bool v)         { name(key); wr.Bool(v); return *this; }
    JsonBuilder& null(std::string_view key)                    { name(key); wr.Null(); return *this; }
    // a value that is JSON already
    JsonBuilder& raw(std::string_view key, std::string_view json) {
      name(key);
      wr.RawValue(json.data(),json.size(),rapidjson::kObjectType);
      return *this;
      }

    JsonBuilder& object(std::string_view key)   { name(key); wr.StartObject(); return *this; }
    JsonBuilder& array (std::string_view key)   { name(key); wr.StartArray();  return *this; }
    JsonBuilder& object()                       { wr.StartObject(); return *this; }
    JsonBuilder& array()                        { wr.StartArray();  return *this; }
    JsonBuilder& end()                          { wr.EndObject();   return *this; }

    JsonBuilder& item(std::string_view v)       { string(v); return *this; }
    JsonBuilder& item(double v)                 { wr.Double(v); return *this; }
    JsonBuilder& item(int64_t v)                { wr.Int64(v); return *this; }
    JsonBuilder& item(bool v)                   { wr.Bool(v); return *this; }
    JsonBuilder& rawItem(std::string_view json) {
      wr.RawValue(json.data(),json.size(),rapidjson::kObjectType);
      return *this;
      }

    std::string_view view() const               { return {buf.GetString(),buf.GetSize()}; }
    std::string      finish()                   { return std::string(buf.GetString(),buf.GetSize()); }

  private:
    void name(std::string_view key) { wr.Key(key.data(),rapidjson::SizeType(key.size())); }
    void string(std::string_view v) { wr.String(v.data(),rapidjson::SizeType(v.size())); }

    rapidjson::StringBuffer                    buf;
    rapidjson::Writer<rapidjson::StringBuffer> wr;
  };

// Builds one protocol message: {"type":<type>, ...}
class JsonWriter final {
  public:
    explicit JsonWriter(std::string_view type) {
      b.startObject();
      b.str("type",type);
      }

    JsonWriter& str(std::string_view key, std::string_view v) { b.str(key,v); return *this; }
    JsonWriter& num(std::string_view key, double v)           { b.num(key,v); return *this; }
    JsonWriter& integer(std::string_view key, int64_t v)      { b.integer(key,v); return *this; }
    JsonWriter& boolean(std::string_view key, bool v)         { b.boolean(key,v); return *this; }
    JsonWriter& null(std::string_view key)                    { b.null(key); return *this; }
    // a value that is JSON already
    JsonWriter& raw(std::string_view key, std::string_view json) { b.raw(key,json); return *this; }

    JsonWriter& object(std::string_view key) { b.object(key); return *this; }
    JsonWriter& array (std::string_view key) { b.array(key); return *this; }
    JsonWriter& object()                     { b.object(); return *this; }
    JsonWriter& end()                        { b.end(); return *this; }
    JsonWriter& endArray()                   { b.endArray(); return *this; }

    JsonWriter& item(std::string_view v)     { b.item(v); return *this; }
    JsonWriter& item(double v)               { b.item(v); return *this; }

    std::string finish() {
      b.endObject();
      return b.finish();
      }

  private:
    JsonBuilder b;
  };
