#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Kv3 {

    enum class Type {
        Null,
        Bool,
        Int,
        UInt,
        Double,
        String,
        Blob,
        Array,
        Object
    };

    struct Value {
        Type        type = Type::Null;
        bool        boolean = false;
        long long   integer = 0;
        double      real = 0.0;
        std::string text;
        std::vector<Value> items;
        std::vector<std::pair<std::string, Value>> members;

        const Value* Find(const char* key) const;
        const Value* Find(const char* first, const char* second) const;
        const Value* At(std::size_t index) const;
        std::size_t Count() const;

        bool ToInt(long long& out) const;
        bool ToFloat(double& out) const;
        const char* Text() const;
    };

    bool Parse(const std::uint8_t* data, std::size_t size, std::size_t offset, Value& out);
}