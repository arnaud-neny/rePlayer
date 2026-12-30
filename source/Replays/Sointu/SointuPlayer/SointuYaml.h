#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <vector>

namespace sointu
{
    // Subset of YAML used by the songs: block and flow collections, scalars (plain, quoted, literal and folded) and comments
    // - json is read the same way
    // - no anchor, alias, tag or complex key
    // - the keys are converted to lowercase as they have the case of the go structures in the json files
    class Yaml
    {
    public:
        enum class Type : uint8_t
        {
            kNull = 0,
            kScalar,
            kSequence,
            kMap
        };

    public:
        static bool Parse(const char* text, size_t size, Yaml& root); // false if the text is malformed

        Type GetType() const { return m_type; }
        const std::vector<Yaml>& GetChildren() const { return m_children; } // items of the sequence or values of the map
        const std::string& GetKey(size_t index) const { return m_keys[index]; }

        const Yaml& operator[](const char* key) const; // null if not found
        const std::string& GetString() const { return m_scalar; }
        int32_t GetInt(int32_t defaultValue = 0) const;
        bool GetBool() const;

    private:
        class Parser;

    private:
        Type m_type = Type::kNull;
        std::string m_scalar;
        std::vector<std::string> m_keys;
        std::vector<Yaml> m_children;
    };
}
// namespace sointu
