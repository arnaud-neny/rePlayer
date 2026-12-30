#include "SointuYaml.h"

#include <algorithm>
#include <charconv>

namespace sointu
{
    class Yaml::Parser
    {
    public:
        Parser(const char* text, size_t size)
            : m_position(text)
            , m_end(text + size)
            , m_line(text)
        {
            if (size >= 3 && uint8_t(text[0]) == 0xef && uint8_t(text[1]) == 0xbb && uint8_t(text[2]) == 0xbf)
                m_line = m_position = text + 3;
        }

        bool Parse(Yaml& root)
        {
            SkipBlanks();
            while (IsMarker('-') || Peek() == '%') // directives and beginning of the document
            {
                SkipLine();
                SkipBlanks();
            }
            ParseBlock(root, 0, 0);
            SkipBlanks();
            return m_isValid && (IsEnd() || IsMarker('.') || IsMarker('-'));
        }

    private:
        static constexpr uint32_t kMaxDepth = 32;

    private:
        // Characters
        bool IsEnd() const { return m_position >= m_end; }
        char Peek(size_t offset = 0) const { return offset < size_t(m_end - m_position) ? m_position[offset] : '\0'; }
        int32_t GetColumn() const { return int32_t(m_position - m_line); }

        static bool IsNewLine(char c) { return c == '\n' || c == '\r'; }
        static bool IsSpace(char c) { return c == ' ' || c == '\t'; }
        static bool IsFlowIndicator(char c) { return c == ',' || c == '[' || c == ']' || c == '{' || c == '}'; }
        bool IsSeparator(size_t offset) const { return offset >= size_t(m_end - m_position) || IsSpace(m_position[offset]) || IsNewLine(m_position[offset]); }
        bool IsItem() const { return Peek() == '-' && IsSeparator(1); }
        bool IsMarker(char c) const { return GetColumn() == 0 && Peek() == c && Peek(1) == c && Peek(2) == c && IsSeparator(3); }

        void Next()
        {
            const auto c = *m_position++;
            if (c == '\n' || (c == '\r' && Peek() != '\n'))
                m_line = m_position;
        }

        void SkipSpaces()
        {
            while (IsSpace(Peek()))
                m_position++;
        }

        void SkipLine()
        {
            while (!IsEnd() && !IsNewLine(Peek()))
                m_position++;
            if (Peek() == '\r' && Peek(1) == '\n')
                m_position++;
            if (!IsEnd())
                Next();
        }

        // spaces, comments and new lines
        void SkipBlanks()
        {
            while (!IsEnd())
            {
                if (Peek() == '#')
                    SkipLine();
                else if (IsSpace(Peek()) || IsNewLine(Peek()))
                    Next();
                else
                    break;
            }
        }

        // spaces and comment, returns true when there is nothing else on the line
        bool SkipToEndOfLine()
        {
            SkipSpaces();
            return IsEnd() || IsNewLine(Peek()) || Peek() == '#';
        }

        void SetError()
        {
            m_isValid = false;
            m_position = m_end;
        }

        // Block collections
        void ParseBlock(Yaml& node, int32_t indent, uint32_t depth)
        {
            SkipBlanks();
            if (IsEnd() || GetColumn() < indent || IsMarker('.') || IsMarker('-'))
                return;
            if (depth > kMaxDepth)
                return SetError();

            if (IsItem())
                ParseSequence(node, depth);
            else if (IsKey())
                ParseMap(node, depth);
            else
                ParseValue(node, indent, depth);
        }

        void ParseSequence(Yaml& node, uint32_t depth)
        {
            node.m_type = Type::kSequence;
            const auto column = GetColumn();
            while (!IsEnd() && GetColumn() == column && IsItem())
            {
                m_position++;
                ParseBlock(node.m_children.emplace_back(), column + 1, depth + 1);
                SkipBlanks();
            }
            if (!IsEnd() && GetColumn() > column)
                SetError();
        }

        void ParseMap(Yaml& node, uint32_t depth)
        {
            node.m_type = Type::kMap;
            const auto column = GetColumn();
            while (!IsEnd() && GetColumn() == column && !IsItem() && !IsMarker('.') && !IsMarker('-'))
            {
                if (!IsKey())
                    return SetError();
                node.m_keys.push_back(ParseKey());
                SkipSpaces();
                m_position++; // ':'

                auto& child = node.m_children.emplace_back();
                if (SkipToEndOfLine())
                {
                    SkipBlanks();
                    // the items of a sequence can have the same indentation as the key
                    ParseBlock(child, IsItem() ? column : column + 1, depth + 1);
                }
                else
                    ParseValue(child, column + 1, depth + 1);
                SkipBlanks();
            }
            if (!IsEnd() && GetColumn() > column)
                SetError();
        }

        // look for a scalar followed by a colon on the current line
        bool IsKey()
        {
            const auto position = m_position;
            const auto line = m_line;
            const auto c = Peek();
            bool isKey = false;
            if (c == '"' || c == '\'')
            {
                ParseQuoted();
                SkipSpaces();
                isKey = m_isValid && m_line == line && Peek() == ':';
                m_isValid = true;
            }
            else if (!IsFlowIndicator(c) && c != '|' && c != '>')
            {
                for (; !IsEnd() && !IsNewLine(Peek()) && !isKey; m_position++)
                {
                    if (Peek() == '#' && m_position != position && IsSpace(m_position[-1]))
                        break;
                    isKey = Peek() == ':' && IsSeparator(1);
                }
            }
            m_position = position;
            m_line = line;
            return isKey;
        }

        std::string ParseKey()
        {
            std::string key;
            if (Peek() == '"' || Peek() == '\'')
                key = ParseQuoted();
            else
            {
                while (!(Peek() == ':' && IsSeparator(1)))
                    key += *m_position++;
                TrimEnd(key);
            }
            return ToLower(key);
        }

        // Values
        void ParseValue(Yaml& node, int32_t indent, uint32_t depth)
        {
            const auto c = Peek();
            if (c == '[' || c == '{')
                ParseFlow(node, depth);
            else if (c == '|' || c == '>')
                ParseText(node, indent);
            else if (c == '"' || c == '\'')
                SetScalar(node, ParseQuoted(), true);
            else
                ParsePlain(node, indent);
        }

        void ParseFlow(Yaml& node, uint32_t depth)
        {
            if (depth > kMaxDepth)
                return SetError();

            const bool isMap = Peek() == '{';
            const auto end = isMap ? '}' : ']';
            node.m_type = isMap ? Type::kMap : Type::kSequence;
            m_position++;
            for (;;)
            {
                SkipBlanks();
                if (IsEnd())
                    return SetError();
                if (Peek() == end)
                    break;

                if (isMap)
                {
                    const bool isQuoted = Peek() == '"' || Peek() == '\'';
                    node.m_keys.push_back(ToLower(isQuoted ? ParseQuoted() : ParseFlowPlain()));
                    node.m_children.emplace_back();
                    SkipBlanks();
                    if (Peek() == ':')
                    {
                        m_position++;
                        ParseFlowValue(node.m_children.back(), depth + 1);
                    }
                }
                else
                    ParseFlowValue(node.m_children.emplace_back(), depth + 1);

                SkipBlanks();
                if (Peek() == ',')
                    m_position++;
                else if (Peek() != end)
                    return SetError();
            }
            m_position++;
        }

        void ParseFlowValue(Yaml& node, uint32_t depth)
        {
            SkipBlanks();
            const auto c = Peek();
            if (c == '[' || c == '{')
                ParseFlow(node, depth);
            else if (c == '"' || c == '\'')
                SetScalar(node, ParseQuoted(), true);
            else
                SetScalar(node, ParseFlowPlain(), false);
        }

        std::string ParseFlowPlain()
        {
            std::string scalar;
            while (!IsEnd() && !IsNewLine(Peek()) && !IsFlowIndicator(Peek()))
            {
                if (Peek() == ':' && (IsSeparator(1) || IsFlowIndicator(Peek(1))))
                    break;
                if (Peek() == '#' && !scalar.empty() && IsSpace(scalar.back()))
                    break;
                scalar += *m_position++;
            }
            TrimEnd(scalar);
            return scalar;
        }

        void ParsePlain(Yaml& node, int32_t indent)
        {
            std::string scalar;
            for (;;)
            {
                while (!IsEnd() && !IsNewLine(Peek()) && !(Peek() == '#' && !scalar.empty() && IsSpace(scalar.back())))
                    scalar += *m_position++;
                TrimEnd(scalar);
                if (Peek() == '#')
                    break;

                // the next lines are part of the scalar if they are indented
                const auto position = m_position;
                const auto line = m_line;
                const auto numLines = SkipNewLines();
                if (IsEnd() || GetColumn() < indent || Peek() == '#' || IsMarker('.') || IsMarker('-'))
                {
                    m_position = position;
                    m_line = line;
                    break;
                }
                if (IsKey())
                    return SetError();
                Fold(scalar, numLines);
            }
            SetScalar(node, std::move(scalar), false);
        }

        std::string ParseQuoted()
        {
            std::string scalar;
            const auto quote = *m_position++;
            size_t numProtectedChars = 0; // the escaped spaces aren't trimmed
            for (;;)
            {
                if (IsEnd())
                {
                    SetError();
                    break;
                }
                const auto c = Peek();
                if (c == quote)
                {
                    m_position++;
                    if (quote == '"' || Peek() != quote)
                        break;
                    scalar += quote;
                    m_position++;
                }
                else if (IsNewLine(c))
                {
                    while (scalar.size() > numProtectedChars && IsSpace(scalar.back()))
                        scalar.pop_back();
                    Fold(scalar, SkipNewLines());
                }
                else if (c == '\\' && quote == '"')
                {
                    m_position++;
                    ParseEscape(scalar);
                    numProtectedChars = scalar.size();
                }
                else
                {
                    scalar += c;
                    m_position++;
                }
            }
            return scalar;
        }

        void ParseEscape(std::string& scalar)
        {
            if (IsEnd())
                return;
            if (IsNewLine(Peek()))
            {
                SkipLine();
                SkipSpaces();
                return;
            }
            const auto c = *m_position++;
            switch (c)
            {
            case '0': scalar += '\0'; break;
            case 'a': scalar += '\a'; break;
            case 'b': scalar += '\b'; break;
            case 't': scalar += '\t'; break;
            case 'n': scalar += '\n'; break;
            case 'v': scalar += '\v'; break;
            case 'f': scalar += '\f'; break;
            case 'r': scalar += '\r'; break;
            case 'e': scalar += '\x1b'; break;
            case 'N': AddCodePoint(scalar, 0x85); break;
            case '_': AddCodePoint(scalar, 0xa0); break;
            case 'L': AddCodePoint(scalar, 0x2028); break;
            case 'P': AddCodePoint(scalar, 0x2029); break;
            case 'x': AddCodePoint(scalar, ParseHexadecimal(2)); break;
            case 'U': AddCodePoint(scalar, ParseHexadecimal(8)); break;
            case 'u':
            {
                auto codePoint = ParseHexadecimal(4);
                if (codePoint >= 0xd800 && codePoint < 0xdc00 && Peek() == '\\' && Peek(1) == 'u') // json has surrogate pairs
                {
                    m_position += 2;
                    codePoint = 0x10000 + ((codePoint - 0xd800) << 10) + ((ParseHexadecimal(4) - 0xdc00) & 0x3ff);
                }
                AddCodePoint(scalar, codePoint);
                break;
            }
            default: scalar += c; break;
            }
        }

        uint32_t ParseHexadecimal(uint32_t numDigits)
        {
            uint32_t value = 0;
            const auto end = m_position + std::min(size_t(numDigits), size_t(m_end - m_position));
            const auto result = std::from_chars(m_position, end, value, 16);
            if (result.ptr != m_position + numDigits)
                SetError();
            else
                m_position = result.ptr;
            return value;
        }

        // literal and folded scalars
        void ParseText(Yaml& node, int32_t indent)
        {
            const bool isFolded = *m_position++ == '>';
            char chomping = 0;
            int32_t textIndent = 0;
            for (; !IsSeparator(0); m_position++)
            {
                const auto c = Peek();
                if (c == '+' || c == '-')
                    chomping = c;
                else if (c >= '1' && c <= '9')
                    textIndent = std::max(indent - 1, 0) + c - '0';
                else
                    return SetError();
            }
            SkipLine();

            std::string text;
            uint32_t numNewLines = 0;
            bool wasIndented = false;
            while (!IsEnd())
            {
                const auto position = m_position;
                while (Peek() == ' ' && (textIndent == 0 || GetColumn() < textIndent))
                    m_position++;
                if (IsNewLine(Peek()))
                {
                    numNewLines++;
                    SkipLine();
                    continue;
                }
                if (IsEnd())
                    break;
                if (GetColumn() < std::max(indent, textIndent))
                {
                    m_position = position;
                    break;
                }
                textIndent = GetColumn();

                const bool isIndented = IsSpace(Peek());
                if (isFolded && !text.empty() && !isIndented && !wasIndented)
                    Fold(text, numNewLines);
                else
                    text.append(numNewLines, '\n');
                wasIndented = isIndented;
                while (!IsEnd() && !IsNewLine(Peek()))
                    text += *m_position++;
                numNewLines = IsEnd() ? 0 : 1;
                SkipLine();
            }
            if (chomping == '+')
                text.append(numNewLines, '\n');
            else if (chomping == 0 && numNewLines && !text.empty())
                text += '\n';
            SetScalar(node, std::move(text), true);
        }

        // Helpers
        uint32_t SkipNewLines()
        {
            uint32_t numLines = 0;
            for (; !IsEnd() && IsNewLine(Peek()); SkipSpaces())
            {
                SkipLine();
                numLines++;
            }
            return numLines;
        }

        static void Fold(std::string& scalar, uint32_t numNewLines)
        {
            if (numNewLines > 1)
                scalar.append(numNewLines - 1, '\n');
            else
                scalar += ' ';
        }

        static void TrimEnd(std::string& scalar)
        {
            while (!scalar.empty() && IsSpace(scalar.back()))
                scalar.pop_back();
        }

        static std::string ToLower(std::string str)
        {
            for (auto& c : str)
            {
                if (c >= 'A' && c <= 'Z')
                    c += 'a' - 'A';
            }
            return str;
        }

        static void AddCodePoint(std::string& scalar, uint32_t codePoint)
        {
            if (codePoint < 0x80)
                scalar += char(codePoint);
            else if (codePoint < 0x800)
            {
                scalar += char(0xc0 | (codePoint >> 6));
                scalar += char(0x80 | (codePoint & 0x3f));
            }
            else if (codePoint < 0x10000)
            {
                scalar += char(0xe0 | (codePoint >> 12));
                scalar += char(0x80 | ((codePoint >> 6) & 0x3f));
                scalar += char(0x80 | (codePoint & 0x3f));
            }
            else
            {
                scalar += char(0xf0 | ((codePoint >> 18) & 7));
                scalar += char(0x80 | ((codePoint >> 12) & 0x3f));
                scalar += char(0x80 | ((codePoint >> 6) & 0x3f));
                scalar += char(0x80 | (codePoint & 0x3f));
            }
        }

        static void SetScalar(Yaml& node, std::string&& scalar, bool isString)
        {
            if (!isString && (scalar.empty() || scalar == "~" || scalar == "null"))
                return;
            node.m_type = Type::kScalar;
            node.m_scalar = std::move(scalar);
        }

    private:
        const char* m_position;
        const char* const m_end;
        const char* m_line; // beginning of the current line
        bool m_isValid = true;
    };

    bool Yaml::Parse(const char* text, size_t size, Yaml& root)
    {
        root = {};
        return Parser(text, size).Parse(root);
    }

    const Yaml& Yaml::operator[](const char* key) const
    {
        static const Yaml null;
        for (size_t i = 0; i < m_keys.size(); i++)
        {
            if (m_keys[i] == key)
                return m_children[i];
        }
        return null;
    }

    int32_t Yaml::GetInt(int32_t defaultValue) const
    {
        const auto* begin = m_scalar.data();
        const auto* end = begin + m_scalar.size();
        const bool isNegative = begin != end && *begin == '-';
        if (begin != end && (*begin == '-' || *begin == '+'))
            begin++;
        const bool isHexadecimal = end - begin > 2 && begin[0] == '0' && (begin[1] == 'x' || begin[1] == 'X');
        uint32_t value;
        const auto result = std::from_chars(isHexadecimal ? begin + 2 : begin, end, value, isHexadecimal ? 16 : 10);
        if (result.ec != std::errc() || result.ptr != end || value > INT32_MAX)
            return defaultValue;
        return isNegative ? -int32_t(value) : int32_t(value);
    }

    bool Yaml::GetBool() const
    {
        return m_scalar == "true" || m_scalar == "True" || m_scalar == "TRUE";
    }
}
// namespace sointu
