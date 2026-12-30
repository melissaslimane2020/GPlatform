#pragma once

#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/TransformComponent.hpp"

#include <cmath>
#include <cwchar>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <algorithm>

namespace GPlatform::Scene
{
    struct ConditionalCommandResult
    {
        bool succeeded = true;
        std::wstring instructions;
        // Contains every branch body for syntax preflight; never execute this stream.
        std::wstring validationInstructions;
        std::vector<SceneCommandDiagnostic> diagnostics;
        std::size_t skippedLines = 0;
    };

    // Resolves IF / ELSEIF / ELSE / ENDIF blocks before the normal command
    // parser runs. Conditions are evaluated against a read-only scene snapshot.
    class ConditionalCommandProcessor final
    {
        struct Value
        {
            enum class Kind { Boolean, Number, String } kind = Kind::Boolean;
            bool boolean = false;
            double number = 0.0;
            std::wstring string;
        };

        class Expression final
        {
        public:
            Expression(std::wstring_view input, const Scene& scene, EntityId selected)
                : m_scene(scene), m_selected(selected)
            {
                if (input.size() > 4096) { m_valid = false; return; }
                for (std::size_t i = 0; i < input.size();)
                {
                    if (std::iswspace(input[i])) { ++i; continue; }
                    if (input[i] == L'(' || input[i] == L')') { m_tokens.emplace_back(1, input[i++]); continue; }
                    if (input[i] == L'\'' || input[i] == L'"')
                    {
                        const wchar_t quote = input[i++];
                        std::wstring value;
                        while (i < input.size() && input[i] != quote)
                        {
                            if (input[i] == L'\\' && i + 1 < input.size()) ++i;
                            value.push_back(input[i++]);
                        }
                        if (i == input.size()) { m_valid = false; return; }
                        ++i; m_tokens.push_back(L"@" + value); continue;
                    }
                    if (i + 1 < input.size())
                    {
                        const auto pair = input.substr(i, 2);
                        if (pair == L"&&" || pair == L"||" || pair == L"==" ||
                            pair == L"!=" || pair == L">=" || pair == L"<=")
                        { m_tokens.emplace_back(pair); i += 2; continue; }
                    }
                    if (input[i] == L'!' || input[i] == L'>' || input[i] == L'<')
                    { m_tokens.emplace_back(1, input[i++]); continue; }
                    const auto start = i;
                    while (i < input.size() && !std::iswspace(input[i]) &&
                        input[i] != L'(' && input[i] != L')' && input[i] != L'!' &&
                        input[i] != L'>' && input[i] != L'<' && input[i] != L'=' &&
                        input[i] != L'&' && input[i] != L'|') ++i;
                    if (start == i) { m_valid = false; return; }
                    std::wstring token(input.substr(start, i - start));
                    std::transform(token.begin(), token.end(), token.begin(),
                        [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                    m_tokens.push_back(std::move(token));
                }
            }

            bool Evaluate(bool& result)
            {
                if (!m_valid || m_tokens.empty()) return false;
                Value value;
                if (!ParseOr(value) || m_position != m_tokens.size()) return false;
                return AsBoolean(value, result);
            }

            // Static validation checks grammar, types and the allowlisted reference schema
            // without requiring runtime values to exist in the current scene.
            bool Validate()
            {
                const bool previousMode = m_validateOnly;
                const std::size_t previousPosition = m_position;
                m_validateOnly = true;
                m_position = 0;
                Value value;
                const bool valid = m_valid && !m_tokens.empty() &&
                    ParseOr(value) && m_position == m_tokens.size() &&
                    value.kind == Value::Kind::Boolean;
                m_validateOnly = previousMode;
                m_position = previousPosition;
                return valid;
            }

        private:
            static bool AsBoolean(const Value& v, bool& out)
            {
                if (v.kind == Value::Kind::Boolean) { out = v.boolean; return true; }
                // Numeric truthiness is deliberately forbidden: conditions must be Boolean.
                return false;
            }
            bool ParseOr(Value& out)
            {
                if (!ParseAnd(out)) return false;
                while (Match(L"||") || MatchWord(L"or"))
                {
                    Value rhs; if (!ParseAnd(rhs)) return false;
                    bool a=false,b=false; if (!AsBoolean(out,a) || !AsBoolean(rhs,b)) return false;
                    out = {}; out.boolean = a || b;
                }
                return true;
            }
            bool ParseAnd(Value& out)
            {
                if (!ParseUnary(out)) return false;
                while (Match(L"&&") || MatchWord(L"and"))
                {
                    Value rhs; if (!ParseUnary(rhs)) return false;
                    bool a=false,b=false; if (!AsBoolean(out,a) || !AsBoolean(rhs,b)) return false;
                    out = {}; out.boolean = a && b;
                }
                return true;
            }
            bool ParseUnary(Value& out)
            {
                if (Match(L"!") || MatchWord(L"not"))
                {
                    if (!ParseUnary(out)) return false;
                    bool b=false; if (!AsBoolean(out,b)) return false;
                    out = {}; out.boolean = !b; return true;
                }
                return ParseComparison(out);
            }
            bool ParseComparison(Value& out)
            {
                if (!ParseAtom(out)) return false;
                if (m_position >= m_tokens.size()) return true;
                const auto op = m_tokens[m_position];
                if (op != L"==" && op != L"!=" && op != L">" && op != L">=" && op != L"<" && op != L"<=") return true;
                ++m_position;
                Value rhs; if (!ParseAtom(rhs)) return false;
                int cmp = 0;
                if (out.kind == Value::Kind::Number && rhs.kind == Value::Kind::Number)
                    cmp = out.number < rhs.number ? -1 : out.number > rhs.number ? 1 : 0;
                else if (out.kind == Value::Kind::String && rhs.kind == Value::Kind::String)
                    cmp = out.string < rhs.string ? -1 : out.string > rhs.string ? 1 : 0;
                else if (out.kind == Value::Kind::Boolean && rhs.kind == Value::Kind::Boolean)
                    cmp = out.boolean == rhs.boolean ? 0 : out.boolean ? 1 : -1;
                else return false;
                out = {};
                out.boolean = op == L"==" ? cmp == 0 : op == L"!=" ? cmp != 0 :
                    op == L">" ? cmp > 0 : op == L">=" ? cmp >= 0 :
                    op == L"<" ? cmp < 0 : cmp <= 0;
                return true;
            }
            bool ParseAtom(Value& out)
            {
                if (Match(L"("))
                {
                    if (!ParseOr(out) || !Match(L")")) return false;
                    return true;
                }
                if (m_position >= m_tokens.size()) return false;
                const auto token = m_tokens[m_position++];
                if (!token.empty() && token[0] == L'@')
                { out.kind=Value::Kind::String; out.string=token.substr(1); return true; }
                if (token == L"true") { out={}; out.boolean=true; return true; }
                if (token == L"false") { out={}; out.boolean=false; return true; }
                wchar_t* end=nullptr; const double n=std::wcstod(token.c_str(), &end);
                if (end == token.c_str()+token.size() && std::isfinite(n))
                { out.kind=Value::Kind::Number; out.number=n; return true; }
                return Resolve(token, out);
            }
            bool Resolve(const std::wstring& key, Value& out) const
            {
                const auto* entity = m_validateOnly ? nullptr :
                    (m_selected ? m_scene.world.FindEntity(m_selected) : nullptr);
                if (key == L"entity.exists" || key == L"selected.exists")
                { out={}; out.boolean=m_validateOnly || entity != nullptr; return true; }
                if (key == L"scene.entity_count")
                { out.kind=Value::Kind::Number; out.number=m_validateOnly ? 0.0 : static_cast<double>(m_scene.world.EntityCount()); return true; }
                if (key == L"entity.name")
                {
                    if (!m_validateOnly && !entity) return false;
                    out.kind=Value::Kind::String;
                    if (!m_validateOnly) out.string.assign(entity->name.begin(), entity->name.end());
                    return true;
                }
                if (key.rfind(L"transform.",0)==0)
                {
                    const auto dot=key.rfind(L'.');
                    if (dot==std::wstring::npos || dot<=10 || dot+2!=key.size()) return false;
                    const wchar_t axis=key.back();
                    const int index=axis==L'x'?0:axis==L'y'?1:axis==L'z'?2:-1;
                    if (index<0) return false;
                    const auto component=key.substr(10,dot-10);
                    if (component!=L"position" && component!=L"rotation" && component!=L"scale") return false;
                    if (m_validateOnly)
                    { out.kind=Value::Kind::Number; out.number=0.0; return true; }
                    if (!entity) return false;
                    const auto* t=m_scene.world.GetComponent<TransformComponent>(m_selected);
                    if (!t) return false;
                    const float* values=component==L"position"?t->position:
                        component==L"rotation"?t->rotation:t->scale;
                    if (!std::isfinite(values[index])) return false;
                    out.kind=Value::Kind::Number; out.number=values[index]; return true;
                }
                return false;
            }
            bool Match(std::wstring_view token)
            { if (m_position<m_tokens.size() && m_tokens[m_position]==token) { ++m_position; return true; } return false; }
            bool MatchWord(std::wstring_view token)
            {
                if (m_position>=m_tokens.size()) return false;
                auto value=m_tokens[m_position];
                std::transform(value.begin(),value.end(),value.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
                if (value==token) { ++m_position; return true; } return false;
            }
            const Scene& m_scene;
            EntityId m_selected;
            std::vector<std::wstring> m_tokens;
            std::size_t m_position=0;
            bool m_valid=true;
            bool m_validateOnly=false;
        };

        struct Frame { bool parentActive=true; bool active=true; bool branchTaken=false; bool sawElse=false; std::size_t line=1; };

    public:
        [[nodiscard]] static ConditionalCommandResult Resolve(
            const std::wstring& source, const Scene& scene, EntityId selected)
        {
            ConditionalCommandResult result;
            // Bound untrusted source before allocating per-line strings or expression tokens.
            constexpr std::size_t MaxSourceCharacters = 1024 * 1024;
            constexpr std::size_t MaxConditionalDepth = 32;
            if (source.size() > MaxSourceCharacters)
            {
                result.succeeded = false;
                result.diagnostics.push_back({1, 1, L"Conditional source exceeds the 1 MiB limit."});
                return result;
            }
            std::vector<Frame> stack;
            std::size_t start=0, line=1;
            while (start <= source.size())
            {
                const auto end=source.find(L'\n',start);
                const auto length=(end==std::wstring::npos?source.size():end)-start;
                const std::wstring raw=source.substr(start,length);
                const auto first=raw.find_first_not_of(L" \t\r");
                const auto last=raw.find_last_not_of(L" \t\r");
                const std::wstring trimmed=first==std::wstring::npos?L"":raw.substr(first,last-first+1);
                auto lower=trimmed;
                std::transform(lower.begin(),lower.end(),lower.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towlower(c));});
                const bool active=stack.empty() || stack.back().active;
                auto fail=[&](const std::wstring& message){ result.succeeded=false; result.diagnostics.push_back({line,first==std::wstring::npos?1:first+1,message}); };
                const auto isKeyword = [&](std::wstring_view keyword)
                {
                    return lower == keyword || (lower.size() > keyword.size() &&
                        lower.compare(0, keyword.size(), keyword) == 0 &&
                        std::iswspace(lower[keyword.size()]));
                };
                const auto conditionText = [&](std::size_t keywordLength)
                {
                    std::size_t begin = (std::min)(keywordLength, trimmed.size());
                    while (begin < trimmed.size() && std::iswspace(trimmed[begin])) ++begin;
                    return trimmed.substr(begin);
                };
                if (isKeyword(L"if"))
                {
                    if (stack.size()>=MaxConditionalDepth) fail(L"Conditional nesting exceeds the maximum depth of 32.");
                    else
                    {
                        const auto expressionText = conditionText(2);
                        const bool parent=active;
                        bool condition=false;
                        if (expressionText.empty()) fail(L"IF requires a non-empty condition expression.");
                        else
                        {
                            Expression expression(expressionText,scene,selected);
                            if (!expression.Validate()) fail(L"Invalid IF expression, type, or context reference.");
                            else if (parent && !expression.Evaluate(condition))
                                fail(L"IF condition could not be evaluated from the current scene context.");
                        }
                        stack.push_back({parent,parent && condition,parent && condition,false,line});
                    }
                    result.instructions.push_back(L'\n');
                    result.validationInstructions.push_back(L'\n');
                }
                else if (isKeyword(L"elseif"))
                {
                    if (stack.empty() || stack.back().sawElse) fail(L"ELSEIF without a matching IF or after ELSE.");
                    else
                    {
                        auto& f=stack.back(); bool condition=false;
                        const auto expressionText = conditionText(6);
                        if (expressionText.empty()) fail(L"ELSEIF requires a non-empty condition expression.");
                        else
                        {
                            Expression expression(expressionText,scene,selected);
                            if (!expression.Validate()) fail(L"Invalid ELSEIF expression, type, or context reference.");
                            else if (f.parentActive && !f.branchTaken && !expression.Evaluate(condition))
                                fail(L"ELSEIF condition could not be evaluated from the current scene context.");
                        }
                        f.active=f.parentActive && !f.branchTaken && condition;
                        f.branchTaken=f.branchTaken || f.active;
                    }
                    result.instructions.push_back(L'\n');
                    result.validationInstructions.push_back(L'\n');
                }
                else if (isKeyword(L"else"))
                {
                    if (trimmed.size() != 4) fail(L"ELSE does not accept a condition or trailing tokens.");
                    else if (stack.empty() || stack.back().sawElse) fail(L"ELSE without a matching IF or duplicate ELSE.");
                    else { auto& f=stack.back(); f.sawElse=true; f.active=f.parentActive && !f.branchTaken; f.branchTaken=true; }
                    result.instructions.push_back(L'\n');
                    result.validationInstructions.push_back(L'\n');
                }
                else if (isKeyword(L"endif"))
                {
                    if (trimmed.size() != 5) fail(L"ENDIF does not accept trailing tokens.");
                    else if (stack.empty()) fail(L"ENDIF without a matching IF.");
                    else stack.pop_back();
                    result.instructions.push_back(L'\n');
                    result.validationInstructions.push_back(L'\n');
                }
                else
                {
                    result.validationInstructions += raw;
                    if (active) result.instructions+=raw;
                    else ++result.skippedLines;
                    result.instructions.push_back(L'\n');
                    result.validationInstructions.push_back(L'\n');
                }
                if (end==std::wstring::npos) break;
                start=end+1; ++line;
            }
            if (!stack.empty())
            {
                result.succeeded = false;
                result.diagnostics.push_back({line, 1, L"IF block is missing ENDIF."});
            }
            if (!result.succeeded) result.instructions.clear();
            return result;
        }
    };
}
