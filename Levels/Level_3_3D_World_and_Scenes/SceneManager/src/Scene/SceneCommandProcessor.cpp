#include "GPlatform/Scene/SceneCommandProcessor.hpp"
#include "GPlatform/Scene/CommandPermissionSystem.hpp"
#include "GPlatform/Scene/ConditionalCommandProcessor.hpp"
#include "GPlatform/Scene/CommandHistoryStore.hpp"
#include "GPlatform/Scene/CommandDependencyGraph.hpp"
#include "GPlatform/Scene/CommandParameterExtractor.hpp"
#include "GPlatform/Scene/SceneCommandValidation.hpp"
#include "GPlatform/Scene/SceneCommandExecutionTransaction.hpp"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <initializer_list>
#include <functional>
#include <memory>
#include <mutex>
#include <limits>
#include <string>
#include <string_view>
#include <stdexcept>
#include <utility>
#include <vector>

namespace GPlatform::Scene
{
    namespace
    {
        // Scene/World mutations are owner-thread operations. A fixed stripe
        // table serializes calls for the same Scene without a leaking pointer
        // registry; rare hash collisions only serialize unrelated scenes.
        std::recursive_mutex& CommandExecutionMutex(const Scene& scene)
        {
            static std::array<std::recursive_mutex, 67> mutexes;
            const auto index = std::hash<const Scene*>{}(&scene) % mutexes.size();
            return mutexes[index];
        }

        struct CommandCancelled final {};

        struct Token
        {
            std::wstring value;
            std::size_t column = 1;
            bool quoted = false;
        };

        std::wstring Lower(std::wstring value)
        {
            std::transform(value.begin(), value.end(), value.begin(),
                [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            return value;
        }

        std::string EncodeUtf8(const std::wstring& value, Engine::LinearArena& scratch)
        {
            if (value.empty()) return {};
            const int required = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (required <= 0) return {};
            auto* buffer = static_cast<char*>(scratch.allocate(
                static_cast<std::size_t>(required) + 1, alignof(char)));
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), buffer, required, nullptr, nullptr) != required)
                return {};
            buffer[required] = '\0';
            return std::string(buffer, static_cast<std::size_t>(required));
        }

        bool Tokenize(const std::wstring& text, const std::size_t lineNumber,
            const std::size_t baseColumn, std::vector<Token>& tokens,
            std::vector<SceneCommandDiagnostic>& diagnostics)
        {
            std::size_t i = 0;
            while (i < text.size())
            {
                while (i < text.size() && std::iswspace(text[i])) ++i;
                if (i == text.size() || text[i] == L'#') break;

                Token token;
                token.column = baseColumn + i;
                while (i < text.size() && !std::iswspace(text[i]))
                {
                    if (text[i] == L'#' && token.value.empty()) break;
                    if (text[i] != L'"' && text[i] != L'\\'')
                    {
                        token.value.push_back(text[i++]);
                        continue;
                    }

                    token.quoted = true;
                    const wchar_t quote = text[i++];
                    bool closed = false;
                    while (i < text.size())
                    {
                        const wchar_t c = text[i++];
                        if (c == quote) { closed = true; break; }
                        if (c == L'\\' && i < text.size() &&
                            (text[i] == quote || text[i] == L'\\'))
                            token.value.push_back(text[i++]);
                        else token.value.push_back(c);
                    }
                    if (!closed)
                    {
                        diagnostics.push_back({lineNumber, token.column, L"Unterminated quoted string."});
                        return false;
                    }
                }
                if (!token.value.empty()) tokens.push_back(std::move(token));
                if (i < text.size() && text[i] == L'#') break;
            }
            return true;
        }

        bool ParseFloat(const std::wstring& text, float& value)
        {
            if (text.empty()) return false;
            wchar_t* end = nullptr;
            errno = 0;
            const float parsed = std::wcstof(text.c_str(), &end);
            if (end == text.c_str() || *end != L'\0' || errno == ERANGE || !std::isfinite(parsed))
                return false;
            value = parsed;
            return true;
        }

        void AddDiagnostic(SceneCommandParseResult& result, const Token& token,
            const std::size_t line, const std::wstring& message)
        {
            result.diagnostics.push_back({line, token.column, message});
        }

        bool IsOneOf(const std::wstring& value, std::initializer_list<std::wstring_view> options)
        {
            for (const auto option : options) if (value == option) return true;
            return false;
        }

        void ParseStatement(const std::wstring& statement, const std::size_t line,
            const std::size_t baseColumn, SceneCommandParseResult& result)
        {
            std::vector<Token> tokens;
            if (!Tokenize(statement, line, baseColumn, tokens, result.diagnostics) || tokens.empty())
                return;

            std::size_t args = 1;
            const std::wstring verb = Lower(tokens[0].value);
            SceneCommand command{};
            command.line = line;
            command.column = tokens[0].column;

            if (IsOneOf(verb, {L"create", L"add", L"أنشئ", L"انشئ", L"أضف", L"اضف", L"إنشاء", L"انشاء", L"اصنع"}))
            {
                if (tokens.size() < 2)
                {
                    AddDiagnostic(result, tokens[0], line, L"Expected an entity or cube after create/add.");
                    return;
                }
                const auto kind = Lower(tokens[1].value);
                if (!IsOneOf(kind, {L"entity", L"object", L"cube", L"a", L"كائن", L"مجسم", L"مكعب"}))
                {
                    AddDiagnostic(result, tokens[1], line, L"Unsupported object type; expected entity, object, or cube.");
                    return;
                }
                if (kind == L"a" && tokens.size() > 2 &&
                    IsOneOf(Lower(tokens[2].value), {L"cube", L"مكعب"})) args = 3;
                else args = 2;
                command.kind = SceneCommandKind::CreateEntity;
            }
            else if (IsOneOf(verb, {L"rename", L"سم", L"أعد", L"اعد"}))
            {
                command.kind = SceneCommandKind::RenameEntity;
                if (tokens.size() > 1 && IsOneOf(Lower(tokens[1].value), {L"entity", L"object", L"الكائن"}))
                    args = 2;
            }
            else if (verb == L"set" && tokens.size() > 1)
            {
                const auto property = Lower(tokens[1].value);
                args = 2;
                if (IsOneOf(property, {L"position", L"موضع", L"موقع"}))
                    command.kind = SceneCommandKind::SetPosition;
                else if (IsOneOf(property, {L"rotation", L"دوران"}))
                    command.kind = SceneCommandKind::SetRotation;
                else if (IsOneOf(property, {L"scale", L"حجم"}))
                    command.kind = SceneCommandKind::SetScale;
                else
                {
                    AddDiagnostic(result, tokens[1], line, L"set expects position, rotation, or scale.");
                    return;
                }
            }
            else if (IsOneOf(verb, {L"move", L"position", L"set-position", L"حرك", L"حرّك", L"تحريك", L"موضع"}))
                command.kind = SceneCommandKind::SetPosition;
            else if (IsOneOf(verb, {L"translate", L"تحريك-نسبي", L"ازح", L"أزح"}))
                command.kind = SceneCommandKind::Translate;
            else if (IsOneOf(verb, {L"rotate", L"rotation", L"set-rotation", L"دوران", L"تدوير"}))
                command.kind = SceneCommandKind::SetRotation;
            else if (IsOneOf(verb, {L"scale", L"set-scale", L"حجم", L"تحجيم"}))
                command.kind = SceneCommandKind::SetScale;
            else if ((verb == L"reset" && tokens.size() > 1 && Lower(tokens[1].value) == L"transform") ||
                IsOneOf(verb, {L"reset-transform", L"إعادة-التحويل", L"اعادة-التحويل"}))
            {
                command.kind = SceneCommandKind::ResetTransform;
                args = verb == L"reset" ? 2 : 1;
            }
            else
            {
                AddDiagnostic(result, tokens[0], line, L"Unknown command verb.");
                return;
            }

            if (command.kind == SceneCommandKind::CreateEntity ||
                command.kind == SceneCommandKind::RenameEntity)
            {
                std::wstring name;
                for (std::size_t i = args; i < tokens.size(); ++i)
                {
                    const auto equal = tokens[i].value.find(L'=');
                    if (equal != std::wstring::npos)
                    {
                        if (Lower(tokens[i].value.substr(0, equal)) != L"name" || equal + 1 == tokens[i].value.size())
                        {
                            AddDiagnostic(result, tokens[i], line, L"Expected name=<non-empty value>.");
                            return;
                        }
                        name = tokens[i].value.substr(equal + 1);
                        if (i + 1 < tokens.size())
                        {
                            AddDiagnostic(result, tokens[i + 1], line, L"Unexpected tokens after name= value.");
                            return;
                        }
                        break;
                    }
                    if (!name.empty()) name.push_back(L' ');
                    name += tokens[i].value;
                }
                if (name.empty())
                {
                    AddDiagnostic(result, tokens[0], line, L"Entity name is required.");
                    return;
                }
                command.text = std::move(name);
                result.commands.push_back(std::move(command));
                return;
            }

            if (command.kind == SceneCommandKind::ResetTransform)
            {
                if (tokens.size() != args)
                {
                    AddDiagnostic(result, tokens[args], line, L"reset transform does not accept parameters.");
                    return;
                }
                result.commands.push_back(std::move(command));
                return;
            }

            std::vector<float> positional;
            std::wstring namedParameterText;
            std::vector<std::size_t> namedParameterColumns;
            for (std::size_t i = args; i < tokens.size(); ++i)
            {
                if (tokens[i].value.find(L'=') != std::wstring::npos)
                {
                    if (!namedParameterText.empty()) namedParameterText.push_back(L' ');
                    namedParameterColumns.push_back(tokens[i].column);
                    namedParameterText += tokens[i].value;
                }
                else
                {
                    float number = 0.0f;
                    if (!ParseFloat(tokens[i].value, number))
                    {
                        AddDiagnostic(result, tokens[i], line, L"Expected x=, y=, z=, or a finite numeric value.");
                        return;
                    }
                    positional.push_back(number);
                }
            }

            if (!namedParameterText.empty())
            {
                const auto extracted = CommandParameterExtractor::Extract(namedParameterText);
                if (!extracted.Succeeded())
                {
                    const std::size_t column = namedParameterColumns.empty() ? tokens[args].column : namedParameterColumns.front();
                    result.diagnostics.push_back({line, column, extracted.diagnostics.front().message});
                    return;
                }
                for (const auto& parameter : extracted.parameters)
                {
                    const int axis = parameter.name == L"x" ? 0 :
                        parameter.name == L"y" ? 1 : parameter.name == L"z" ? 2 : -1;
                    if (axis < 0 || command.specified[axis])
                    {
                        result.diagnostics.push_back({line, command.column,
                            L"Unknown or duplicate axis; use x=, y=, or z=."});
                        return;
                    }

                    const bool compatible =
                        parameter.type == CommandParameterType::Number ||
                        (parameter.type == CommandParameterType::Length &&
                            (command.kind == SceneCommandKind::SetPosition ||
                             command.kind == SceneCommandKind::Translate)) ||
                        (parameter.type == CommandParameterType::Angle &&
                            command.kind == SceneCommandKind::SetRotation);
                    if (!compatible)
                    {
                        result.diagnostics.push_back({line, command.column,
                            command.kind == SceneCommandKind::SetRotation
                                ? L"Rotation axes accept plain numbers (radians) or deg/rad angles."
                                : command.kind == SceneCommandKind::SetPosition || command.kind == SceneCommandKind::Translate
                                    ? L"Position axes accept plain numbers or m/cm/mm lengths."
                                    : L"Scale axes accept finite numeric factors only."});
                        return;
                    }
                    if (!std::isfinite(parameter.numericValue) ||
                        parameter.numericValue > static_cast<double>((std::numeric_limits<float>::max)()) ||
                        parameter.numericValue < -static_cast<double>((std::numeric_limits<float>::max)()))
                    {
                        result.diagnostics.push_back({line, command.column, L"Parameter is outside the supported float range."});
                        return;
                    }
                    command.values[axis] = static_cast<float>(parameter.numericValue);
                    command.specified[axis] = true;
                }
            }

            if (!positional.empty())
            {
                if (positional.size() != 3)
                {
                    AddDiagnostic(result, tokens.back(), line, L"Positional vector syntax requires exactly three numbers.");
                    return;
                }
                for (int axis = 0; axis < 3; ++axis)
                {
                    if (command.specified[axis])
                    {
                        AddDiagnostic(result, tokens.back(), line, L"Do not mix positional vector values with named axes.");
                        return;
                    }
                    command.values[axis] = positional[static_cast<std::size_t>(axis)];
                    command.specified[axis] = true;
                }
            }
            if (!command.specified[0] && !command.specified[1] && !command.specified[2])
            {
                AddDiagnostic(result, tokens[0], line, L"At least one axis value is required.");
                return;
            }
            result.commands.push_back(std::move(command));
        }
        std::string HistoryUtf8(const std::wstring& value)
        {
            if (value.empty()) return {};
            const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
            if (size <= 0) return {};
            std::string result(static_cast<std::size_t>(size), '\0');
            if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), result.data(), size, nullptr, nullptr) != size)
                return {};
            return result;
        }

        void PersistCommandHistory(const std::wstring& instructions, SceneCommandReport& report)
        {
            CommandHistoryRecord record;
            record.command = HistoryUtf8(instructions);
            record.targetId = std::to_string(report.selectedEntity);
            record.summary = HistoryUtf8(report.summary);
            record.parsedCommands = report.parsedCommands;
            record.appliedCommands = report.appliedCommands;
            record.rejectedCommands = report.rejectedCommands;
            record.outcome = report.appliedCommands > 0 ? CommandHistoryOutcome::Succeeded :
                (report.summary.find(L"rolled back") != std::wstring::npos
                    ? CommandHistoryOutcome::RolledBack : CommandHistoryOutcome::Rejected);
            for (const auto& diagnostic : report.diagnostics)
                record.diagnostics.push_back(HistoryUtf8(
                    std::to_wstring(diagnostic.line) + L":" +
                    std::to_wstring(diagnostic.column) + L" " + diagnostic.message));

            CommandHistoryStore store(CommandHistoryStore::DefaultPath());
            std::string error;
            if (!store.Append(std::move(record), &error))
            {
                report.diagnostics.push_back({1, 1,
                    L"Command history persistence failed: " +
                    std::wstring(error.begin(), error.end())});
                report.summary += L" History could not be saved.";
            }
        }
    }

    SceneCommandParseResult SceneCommandParser::Parse(const std::wstring& instructions)
    {
        SceneCommandParseResult result;
        std::size_t lineNumber = 1;
        std::size_t start = 0;
        while (start <= instructions.size())
        {
            const auto newline = instructions.find(L'\n', start);
            const auto end = newline == std::wstring::npos ? instructions.size() : newline;
            const std::wstring lineText = instructions.substr(start, end - start);
            std::size_t statementStart = 0;
            bool quoted = false;
            wchar_t quote = 0;
            for (std::size_t i = 0; i <= lineText.size(); ++i)
            {
                const wchar_t c = i < lineText.size() ? lineText[i] : L';';
                if (quoted)
                {
                    if (c == L'\\' && i + 1 < lineText.size()) { ++i; continue; }
                    if (c == quote) quoted = false;
                }
                else if (c == L'"' || c == L'\'') { quoted = true; quote = c; }
                else if (c == L';')
                {
                    ParseStatement(lineText.substr(statementStart, i - statementStart),
                        lineNumber, statementStart + 1, result);
                    statementStart = i + 1;
                }
            }
            if (quoted)
                ParseStatement(lineText.substr(statementStart), lineNumber, statementStart + 1, result);
            if (newline == std::wstring::npos) break;
            start = newline + 1;
            ++lineNumber;
        }
        return result;
    }

    SceneCommandReport SceneCommandProcessor::ApplyAuthorized(
        const std::wstring& instructions, Scene& scene, const EntityId selectedEntity,
        const CommandPermissionContext& permission, Engine::LinearArena* scratchMemory,
        const std::atomic_bool* cancellation)
    {
        std::lock_guard<std::recursive_mutex> executionLock(CommandExecutionMutex(scene));
        SceneCommandReport report{};
        report.selectedEntity = selectedEntity;

        const auto conditional = ConditionalCommandProcessor::Resolve(
            instructions, scene, selectedEntity);
        if (!conditional.succeeded)
        {
            report.rejectedCommands = (std::max)(std::size_t{1}, conditional.diagnostics.size());
            report.diagnostics = conditional.diagnostics;
            report.summary = L"Command batch rejected: authorization preflight could not resolve conditional statements.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        // Validate command syntax in every branch before selecting executable commands.
        const auto branchPreflight = SceneCommandParser::Parse(conditional.validationInstructions);
        if (!branchPreflight.Succeeded())
        {
            report.rejectedCommands = (std::max)(std::size_t{1}, branchPreflight.diagnostics.size());
            report.diagnostics = branchPreflight.diagnostics;
            report.summary = L"Command batch rejected: at least one conditional branch contains an invalid command; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        // Only the selected branch reaches permission checks, dependency planning, validation and execution.
        const auto parsed = SceneCommandParser::Parse(conditional.instructions);
        report.parsedCommands = parsed.commands.size();
        if (!parsed.Succeeded())
        {
            report.rejectedCommands = (std::max)(std::size_t{1}, parsed.diagnostics.size());
            report.diagnostics = parsed.diagnostics;
            report.summary = L"Command batch rejected: parsing failed before permission evaluation.";
            PersistCommandHistory(instructions, report);
            return report;
        }
        if (parsed.commands.empty())
        {
            report.summary = L"Conditional command batch completed without executable operations.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        const auto decision = CommandPermissionEvaluator::Authorize(
            parsed.commands, permission, selectedEntity);
        if (!decision.allowed)
        {
            const auto index = (std::min)(decision.commandIndex, parsed.commands.size() - 1);
            const auto& command = parsed.commands[index];
            report.rejectedCommands = parsed.commands.size();
            report.diagnostics.push_back({command.line, command.column, decision.reason});
            report.summary = L"Command batch rejected by the command permission system; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        // Authorization is complete before entering the existing validation,
        // dependency, transaction, and mutation pipeline.
        return Apply(instructions, scene, selectedEntity, scratchMemory, cancellation);
    }

    SceneCommandReport SceneCommandProcessor::Apply(
        const std::wstring& instructions, Scene& scene, const EntityId selectedEntity,
        Engine::LinearArena* scratchMemory, const std::atomic_bool* cancellation)
    {
        std::lock_guard<std::recursive_mutex> executionLock(CommandExecutionMutex(scene));
        std::unique_ptr<Engine::LinearArena> ownedScratch;
        if (!scratchMemory) ownedScratch = std::make_unique<Engine::LinearArena>(64 * 1024);
        Engine::LinearArena& scratch = scratchMemory ? *scratchMemory : *ownedScratch;

        SceneCommandReport report{};
        report.selectedEntity = selectedEntity;
        const auto conditional = ConditionalCommandProcessor::Resolve(instructions, scene, selectedEntity);
        if (!conditional.succeeded)
        {
            report.rejectedCommands = conditional.diagnostics.size();
            report.diagnostics = conditional.diagnostics;
            report.summary = L"Command batch rejected: conditional structure or expression is invalid; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }
        // Validate command syntax in every branch before selecting executable commands.
        const auto branchPreflight = SceneCommandParser::Parse(conditional.validationInstructions);
        if (!branchPreflight.Succeeded())
        {
            report.rejectedCommands = (std::max)(std::size_t{1}, branchPreflight.diagnostics.size());
            report.diagnostics = branchPreflight.diagnostics;
            report.summary = L"Command batch rejected: at least one conditional branch contains an invalid command; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        // Only the selected branch reaches permission checks, dependency planning, validation and execution.
        const auto parsed = SceneCommandParser::Parse(conditional.instructions);
        report.parsedCommands = parsed.commands.size();
        report.diagnostics = parsed.diagnostics;
        report.rejectedCommands = parsed.diagnostics.size();

        if (parsed.Succeeded() && parsed.commands.empty() && conditional.skippedLines > 0)
        {
            report.summary = L"No conditional branch was selected; no commands were executed.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        // Parsing and semantic validation are a mandatory all-or-nothing
        // preflight. Never partially mutate a scene when any statement is bad.
        if (!parsed.Succeeded())
        {
            report.rejectedCommands += parsed.commands.size();
            report.summary = L"Command batch rejected: parsing failed; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        const auto dependencyGraph = CommandDependencyGraph::FromCommands(parsed.commands);
        std::vector<std::size_t> executionOrder;
        std::string dependencyError;
        if (!dependencyGraph.BuildExecutionOrder(executionOrder, &dependencyError))
        {
            report.rejectedCommands = parsed.commands.size();
            const std::wstring dependencyDiagnostic(dependencyError.begin(), dependencyError.end());
            report.diagnostics.push_back({parsed.commands.empty() ? 1 : parsed.commands.front().line,
                parsed.commands.empty() ? 1 : parsed.commands.front().column,
                L"Command dependency planning failed: " + dependencyDiagnostic});
            report.summary = L"Command batch rejected: dependency planning failed; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        std::vector<SceneCommand> orderedCommands;
        orderedCommands.reserve(parsed.commands.size());
        for (const auto commandIndex : executionOrder)
            orderedCommands.push_back(parsed.commands[commandIndex]);

        const auto validation = SceneCommandValidator::Validate(
            orderedCommands, scene, selectedEntity);
        if (!validation.Succeeded())
        {
            report.diagnostics = validation.diagnostics;
            report.rejectedCommands = (std::max)(std::size_t{1}, parsed.commands.size());
            report.summary = L"Command batch rejected: validation failed; no scene changes were applied.";
            PersistCommandHistory(instructions, report);
            return report;
        }

        bool changed = false;
        SceneCommandExecutionTransaction transaction(scene, report.selectedEntity);
        try
        {
        for (const auto& command : orderedCommands)
        {
            if (cancellation && cancellation->load(std::memory_order_acquire))
                throw CommandCancelled{};

            if (command.kind == SceneCommandKind::CreateEntity)
            {
                const auto name = EncodeUtf8(command.text, scratch);
                if (name.empty()) throw std::runtime_error("Could not encode the entity name as UTF-8.");
                report.selectedEntity = scene.world.CreateEntity(name);
                transaction.TrackCreated(report.selectedEntity);
                // Scene command semantics and validator model newly created entities with a default transform.
                scene.world.AddComponent<TransformComponent>(report.selectedEntity);
                ++report.appliedCommands;
                changed = true;
                continue;
            }

            const auto resolvedTarget = EntityTargetResolver::ResolveId(scene.world, report.selectedEntity);
            auto* entity = resolvedTarget.Succeeded()
                ? scene.world.FindEntity(resolvedTarget.entity) : nullptr;
            if (!entity)
            {
                throw std::runtime_error("The selected entity became unavailable during command execution.");
            }

            if (command.kind == SceneCommandKind::RenameEntity)
            {
                const auto name = EncodeUtf8(command.text, scratch);
                if (name.empty()) { ++report.rejectedCommands; continue; }
                entity->name = name;
                scene.world.NotifyEntityChanged(report.selectedEntity);
                ++report.appliedCommands;
                changed = true;
                continue;
            }

            auto* transform = scene.world.GetComponent<TransformComponent>(report.selectedEntity);
            if (!transform)
            {
                throw std::runtime_error("The selected entity lost its Transform component during command execution.");
            }

            if (command.kind == SceneCommandKind::ResetTransform)
            {
                *transform = TransformComponent{};
            }
            else
            {
                float* target = command.kind == SceneCommandKind::SetPosition ||
                    command.kind == SceneCommandKind::Translate ? transform->position :
                    command.kind == SceneCommandKind::SetRotation ? transform->rotation : transform->scale;
                for (int axis = 0; axis < 3; ++axis)
                {
                    if (!command.specified[axis]) continue;
                    if (command.kind == SceneCommandKind::Translate) target[axis] += command.values[axis];
                    else target[axis] = command.values[axis];
                }
            }
            scene.world.NotifyEntityChanged(report.selectedEntity);
            scene.world.NotifyComponentChanged<TransformComponent>(report.selectedEntity);
            ++report.appliedCommands;
            changed = true;
        }

        if (cancellation && cancellation->load(std::memory_order_acquire))
            throw CommandCancelled{};
        if (changed) scene.dirty = true;
        transaction.Commit();
        }
        catch (const CommandCancelled&)
        {
            transaction.Rollback();
            report.selectedEntity = selectedEntity;
            report.appliedCommands = 0;
            report.rejectedCommands = (std::max)(std::size_t{1}, report.parsedCommands);
            report.diagnostics.push_back({1, 1, L"Command batch cancellation requested; all changes were rolled back."});
            report.summary = L"Command batch cancelled and rolled back; no command changes were retained.";
            PersistCommandHistory(instructions, report);
            return report;
        }
        catch (const std::exception& exception)
        {
            transaction.Rollback();
            report.selectedEntity = selectedEntity;
            report.appliedCommands = 0;
            report.rejectedCommands = (std::max)(std::size_t{1}, report.parsedCommands);
            report.diagnostics.push_back({1, 1,
                L"Command transaction rolled back after an execution failure: " +
                std::wstring(exception.what(), exception.what() + std::char_traits<char>::length(exception.what()))});
            report.summary = L"Command batch rolled back; no command changes were retained.";
            PersistCommandHistory(instructions, report);
            return report;
        }
        catch (...)
        {
            transaction.Rollback();
            report.selectedEntity = selectedEntity;
            report.appliedCommands = 0;
            report.rejectedCommands = (std::max)(std::size_t{1}, report.parsedCommands);
            report.diagnostics.push_back({1, 1, L"Command transaction rolled back after an unknown execution failure."});
            report.summary = L"Command batch rolled back; no command changes were retained.";
            PersistCommandHistory(instructions, report);
            return report;
        }
        report.summary = std::to_wstring(report.appliedCommands) + L" applied, " +
            std::to_wstring(report.rejectedCommands) + L" rejected, " +
            std::to_wstring(report.diagnostics.size()) + L" diagnostic(s).";
        PersistCommandHistory(instructions, report);
        return report;
    }

    SceneCommandReport SceneCommandProcessor::Apply(
        const std::wstring& instructions, Scene& scene,
        const EntityTargetQuery& target, Engine::LinearArena* scratchMemory,
        const std::atomic_bool* cancellation)
    {
        std::lock_guard<std::recursive_mutex> executionLock(CommandExecutionMutex(scene));
        const EntityTargetResult resolved = EntityTargetResolver::Resolve(scene.world, target);
        if (!resolved.Succeeded())
        {
            SceneCommandReport report{};
            report.rejectedCommands = 1;
            std::wstring reason = L"Target resolution failed.";
            switch (resolved.status)
            {
            case EntityTargetStatus::NotSpecified:
                reason = L"No target was specified and no valid selection was supplied.";
                break;
            case EntityTargetStatus::NotFound:
                reason = L"No live entity matches the requested target.";
                break;
            case EntityTargetStatus::Ambiguous:
                reason = L"Target name is ambiguous; use a unique name or entity ID.";
                break;
            case EntityTargetStatus::StaleHandle:
                reason = L"The target handle is stale or belongs to another World.";
                break;
            case EntityTargetStatus::InvalidRequest:
                reason = L"Specify exactly one valid target selector.";
                break;
            case EntityTargetStatus::InvalidScope:
                reason = L"The target scope is invalid or does not match this World.";
                break;
            case EntityTargetStatus::ResourceLimitExceeded:
                reason = L"Target resolution exceeded the configured candidate limit.";
                break;
            case EntityTargetStatus::Resolved:
                break;
            }
            report.diagnostics.push_back({1, 1, reason});
            report.summary = reason;
            PersistCommandHistory(instructions, report);
            return report;
        }
        return Apply(instructions, scene, resolved.entity, scratchMemory, cancellation);
    }

}
