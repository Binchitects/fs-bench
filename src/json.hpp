// Minimal JSON reader (DOM) for loading fsbench's own result files.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsb::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool b = false;
    double num = 0;
    std::string str;  // string value, or the literal text of a number
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;

    // Missing keys and out-of-range indexes yield a null value.
    const Value& operator[](std::string_view key) const;
    const Value& operator[](size_t i) const;
    size_t size() const { return type == Type::Array ? arr.size() : type == Type::Object ? obj.size() : 0; }
    bool is_null() const { return type == Type::Null; }

    double number(double def = 0) const { return type == Type::Number ? num : def; }
    uint64_t u64(uint64_t def = 0) const;  // exact for integers beyond 2^53
    const std::string& string() const;     // empty unless a string
    bool boolean(bool def = false) const { return type == Type::Bool ? b : def; }
};

// Parses one complete JSON document; throws std::runtime_error naming the offset on bad input.
Value parse(std::string_view text);

}  // namespace fsb::json
