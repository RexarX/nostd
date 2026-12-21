#pragma once

#include <nostd/any.hpp>
#include <nostd/array.hpp>
#include <nostd/assert.hpp>
#include <nostd/detail/string_view_type.hpp>
#include <nostd/meta.hpp>
#include <nostd/parse.hpp>
#include <nostd/platform.hpp>
#include <nostd/slice.hpp>
#include <nostd/string.hpp>
#include <nostd/types.hpp>

namespace nostd {

enum class Args_Status : u8 {
    OK,
    HELP_REQUESTED,
    UNKNOWN_OPTION,
    MISSING_VALUE,
    UNEXPECTED_VALUE,
    INVALID_VALUE,
    VALUE_OUT_OF_RANGE,
    UNEXPECTED_POSITIONAL,
    OUTPUT_FULL,
    INVALID_BINDING,
};

enum class Args_Kind : u8 {
    FLAG,
    VALUE,
    LIST,
};

struct Args_Output {
    Any destination;
    usize *size                                                     = nullptr;
    usize capacity                                                  = 0;
    Args_Status (*write)(const Args_Output &, String_View) noexcept = nullptr;
    Args_Output (*resolve)(Any) noexcept                            = nullptr;
};

inline constexpr String_View DEFAULT_ARG_PREFIXES[] = {"-"};

struct Args_Option_Info {
    Slice<const String_View> aliases;
    String_View description;
    String_View value_name;
};

struct Args_Option {
    String_View name;
    Args_Option_Info info;
    Args_Output output;
    Args_Kind kind = Args_Kind::FLAG;
};

struct Args_Positionals {
    Args_Output output;
};

struct Args_Command {
    String_View name;
    Slice<const Args_Option> options;
    Slice<const Args_Command> commands;
    Args_Positionals positionals;
    Slice<const String_View> aliases;
    String_View description;
    String_View positional_usage;
};

struct Args_Syntax {
    // Prefixes diagnose unmatched tokens. Option and command names match literally.
    Slice<const String_View> option_prefixes;
    String_View end_of_options;
    Slice<const String_View> help_aliases;
    char value_separator                  = 0;
    char list_separator                   = 0;
    // Prefixed values such as "-2" must then use the attached form, e.g. "--jobs=-2".
    bool require_attached_prefixed_values = false;
};

inline constexpr Args_Syntax DEFAULT_ARG_SYNTAX = {
    .option_prefixes = {.data = DEFAULT_ARG_PREFIXES, .size = 1},
    .end_of_options  = "--",
    .value_separator = '=',
    .list_separator  = ',',
};

struct Args_Result {
    Args_Status status          = Args_Status::OK;
    const Args_Command *command = nullptr;
    const Args_Option *option   = nullptr;
    usize index                 = 0;
    String_View token;
    String_View value;
    // When option is set, these identify the spelling and index of the option itself.
    // token and index may refer to a separate value token, and value may be a list element.
    usize option_index          = 0;
    String_View option_token;
};

struct Args_Writer {
    void *context                               = nullptr;
    // Each text fragment is valid for the duration of this call.
    void (*write)(void *, String_View) noexcept = nullptr;
};

struct Args_Parse_Options {
    const Args_Syntax *syntax = nullptr; // Uses DEFAULT_ARG_SYNTAX when null.
    Any bindings;                       // Pointer to the settings object for member bindings.
    Args_Writer help;
};

namespace detail {

template <typename T>
[[nodiscard]] constexpr Args_Status store_parsed_arg(
        const Parse_Result<T, char> &parsed,
        T *value) noexcept {
    NOSTD_ASSERT(value != nullptr);
    if (parsed.error == Parse_Error::INVALID || !is_empty(parsed.remainder)) return Args_Status::INVALID_VALUE;
    if (parsed.error == Parse_Error::OUT_OF_RANGE)                           return Args_Status::VALUE_OUT_OF_RANGE;
    *value = parsed.value;
    return Args_Status::OK;
}

} // namespace detail

[[nodiscard]] constexpr Args_Status parse_arg(String_View text, String_View *value) noexcept {
    NOSTD_ASSERT(value != nullptr);
    *value = text;
    return Args_Status::OK;
}

[[nodiscard]] constexpr Args_Status parse_arg(String_View text, bool *value) noexcept {
    return detail::store_parsed_arg(parse_bool(text), value);
}

template <Is_Integer T>
[[nodiscard]] constexpr Args_Status parse_arg(String_View text, T *value) noexcept {
    return detail::store_parsed_arg(parse_integer<T>(text), value);
}

template <Is_Floating T>
[[nodiscard]] constexpr Args_Status parse_arg(String_View text, T *value) noexcept {
    return detail::store_parsed_arg(parse_float<T>(text), value);
}

// For custom types, define parse_arg(String_View, T *) noexcept in T's namespace.
// Consume the whole value and only write to the output on success.
template <typename T>
concept Is_Args_Value = Is_Same<T, Remove_CVRef_Type<T>> &&
        requires(String_View text, T *value) {
    { parse_arg(text, value) } noexcept -> Is_Same<Args_Status>;
};

namespace detail {

template <Is_Any_Value T>
[[nodiscard]] constexpr T *get_args_destination(const Args_Output &output) noexcept {
    NOSTD_ASSERT(output.destination.ptr != nullptr && is_type<T>(output.destination));
    return static_cast<T *>(output.destination.ptr);
}

constexpr Args_Status write_args_flag(const Args_Output &output, String_View /*text*/) noexcept {
    *get_args_destination<bool>(output) = true;
    return Args_Status::OK;
}

template <Is_Args_Value T>
constexpr Args_Status write_args_scalar(const Args_Output &output, String_View text) noexcept {
    return parse_arg(text, get_args_destination<T>(output));
}

template <Is_Args_Value T>
constexpr Args_Status write_args_array(const Args_Output &output, String_View text) noexcept {
    T value = {};
    const Args_Status status = parse_arg(text, &value);
    if (status != Args_Status::OK) return status;
    append(get_args_destination<::nostd::Array<T>>(output), value);
    return Args_Status::OK;
}

template <Is_Args_Value T>
constexpr Args_Status write_args_buffer(const Args_Output &output, String_View text) noexcept {
    T value = {};
    const Args_Status status = parse_arg(text, &value);
    if (status != Args_Status::OK) return status;
    NOSTD_ASSERT(*output.size <= output.capacity);
    if (*output.size >= output.capacity) return Args_Status::OUTPUT_FULL;
    get_args_destination<T>(output)[*output.size] = value;
    *output.size += 1;
    return Args_Status::OK;
}

template <Is_Args_Value T>
[[nodiscard]] constexpr Args_Output bind_args_array(::nostd::Array<T> *output) noexcept {
    NOSTD_ASSERT(output != nullptr);
    return {
        .destination = output,
        .size = &output->size,
        .write = write_args_array<T>
    };
}

template <Is_Args_Value T>
[[nodiscard]] constexpr Args_Output bind_args_buffer(
        T *data,
        usize capacity,
        usize *size) noexcept {
    NOSTD_ASSERT(data != nullptr || capacity == 0);
    NOSTD_ASSERT(size != nullptr);
    return {
        .destination = data == nullptr ? Any{} : create_any(data),
        .size = size,
        .capacity = capacity,
        .write = write_args_buffer<T>
    };
}

} // namespace detail

[[nodiscard]] constexpr Args_Option bind_flag(
        String_View name,
        bool *output,
        Args_Option_Info info = {}) noexcept {
    NOSTD_ASSERT(output != nullptr);
    return {
        .name = name,
        .info = info,
        .output = {.destination = output, .write = detail::write_args_flag},
        .kind = Args_Kind::FLAG
    };
}

template <Is_Args_Value T>
[[nodiscard]] constexpr Args_Option bind_arg(
        String_View name,
        T *output,
        Args_Option_Info info = {}) noexcept {
    NOSTD_ASSERT(output != nullptr);
    return {
        .name = name,
        .info = info,
        .output = {.destination = output, .write = detail::write_args_scalar<T>},
        .kind = Args_Kind::VALUE
    };
}

template <Is_Args_Value T>
    requires Is_Trivial_Value<T>
[[nodiscard]] constexpr Args_Option bind_arg(
        String_View name,
        Array<T> *output,
        Args_Option_Info info = {}) noexcept {
    return {
        .name = name,
        .info = info,
        .output = detail::bind_args_array(output),
        .kind = Args_Kind::LIST
    };
}

// The first *size elements are already in use. A failed list may write to unused slots.
template <Is_Args_Value T>
    requires Is_Trivial_Value<T>
[[nodiscard]] constexpr Args_Option bind_arg(
        String_View name,
        T *data,
        usize capacity,
        usize *size,
        Args_Option_Info info = {}) noexcept {
    return {
        .name = name,
        .info = info,
        .output = detail::bind_args_buffer(data, capacity, size),
        .kind = Args_Kind::LIST
    };
}

template <Is_Args_Value T>
    requires Is_Trivial_Value<T>
[[nodiscard]] constexpr Args_Positionals bind_positionals(Array<T> *output) noexcept {
    return {.output = detail::bind_args_array(output)};
}

template <Is_Args_Value T>
    requires Is_Trivial_Value<T>
[[nodiscard]] constexpr Args_Positionals bind_positionals(
        T *data,
        usize capacity,
        usize *size) noexcept {
    return {.output = detail::bind_args_buffer(data, capacity, size)};
}

[[nodiscard]] constexpr Args_Positionals bind_positionals(
        String_View *data,
        usize capacity,
        usize *size) noexcept {
    return bind_positionals<String_View>(data, capacity, size);
}

namespace detail {

template <typename Owner, typename T>
    requires requires(Owner *owner, T Owner::*member) { &(owner->*member); }
[[nodiscard]] constexpr T *get_args_member(Any bindings, T Owner::*member) noexcept {
    Owner *owner = try_cast<Owner>(bindings);
    return owner != nullptr ? &(owner->*member) : nullptr;
}

template <typename T>
[[nodiscard]] consteval Args_Kind get_args_kind(T *) noexcept {
    return Args_Kind::VALUE;
}

template <Is_Args_Value T>
    requires Is_Trivial_Value<T>
[[nodiscard]] consteval Args_Kind get_args_kind(::nostd::Array<T> *) noexcept {
    return Args_Kind::LIST;
}

template <auto Member>
concept Is_Args_Member = requires(Any bindings) { bind_arg({}, get_args_member(bindings, Member)); };

} // namespace detail

// Member bindings let a constexpr command tree write to a different settings object
// on each call. Initialize that object with your defaults before parsing.
template <auto Member>
    requires requires(Any bindings) { bind_flag({}, detail::get_args_member(bindings, Member)); }
[[nodiscard]] constexpr Args_Option bind_flag(String_View name, Args_Option_Info info = {}) noexcept {
    static_assert(Member != nullptr, "Argument bindings require a non-null member pointer.");
    return {
        .name = name,
        .info = info,
        .output = {.resolve = [](Any bindings) noexcept {
            bool *value = detail::get_args_member(bindings, Member);
            return value != nullptr ? bind_flag({}, value).output : Args_Output{};
        }},
        .kind = Args_Kind::FLAG
    };
}

template <auto Member>
    requires detail::Is_Args_Member<Member>
[[nodiscard]] constexpr Args_Option bind_arg(String_View name, Args_Option_Info info = {}) noexcept {
    static_assert(Member != nullptr, "Argument bindings require a non-null member pointer.");
    return {
        .name = name,
        .info = info,
        .output = {.resolve = [](Any bindings) noexcept {
            auto *value = detail::get_args_member(bindings, Member);
            return value != nullptr ? bind_arg({}, value).output : Args_Output{};
        }},
        .kind = detail::get_args_kind(detail::get_args_member({}, Member))
    };
}

template <auto Member>
    requires requires(Any bindings) { bind_positionals(detail::get_args_member(bindings, Member)); }
[[nodiscard]] constexpr Args_Positionals bind_positionals() noexcept {
    static_assert(Member != nullptr, "Argument bindings require a non-null member pointer.");
    return {
        .output = {
            .resolve = [](Any bindings) noexcept {
                auto *value = detail::get_args_member(bindings, Member);
                return value != nullptr ? bind_positionals(value).output : Args_Output{};
            }
        }
    };
}

// Direct bindings can also be constexpr when their destinations have static storage.
// Bound strings and result views borrow from the input. Lists split on the configured
// separator, trim each element, and append only complete lists to the logical output.
// Prior arguments keep their writes on error. Result indices refer to the original input.
// Help aliases are opt-in. The parser writes help only when the caller provides a writer
// or a String and the input requests help. Other statuses never write diagnostics.

[[nodiscard]] NOSTD_API Args_Result parse_args(
        int argc,
        const char *const *argv,
        const Args_Command &root,
        const Args_Syntax &syntax = DEFAULT_ARG_SYNTAX,
        String *help_output = nullptr) noexcept;
[[nodiscard]] NOSTD_API Args_Result parse_args(
        Slice<const String_View> tokens,
        const Args_Command &root,
        const Args_Syntax &syntax = DEFAULT_ARG_SYNTAX,
        String *help_output = nullptr) noexcept;
[[nodiscard]] NOSTD_API Args_Result parse_args(
        const Args_Parse_Options &options,
        int argc,
        const char *const *argv,
        const Args_Command &root) noexcept;
[[nodiscard]] NOSTD_API Args_Result parse_args(
        const Args_Parse_Options &options,
        Slice<const String_View> tokens,
        const Args_Command &root) noexcept;

NOSTD_API void append_args_help(
        String *output,
        const Args_Command &command,
        const Args_Syntax &syntax = DEFAULT_ARG_SYNTAX) noexcept;
NOSTD_API void write_args_help(
        Args_Writer output,
        const Args_Command &command,
        String_View program = "program",
        const Args_Syntax &syntax = DEFAULT_ARG_SYNTAX) noexcept;

// Pass a replacement message to keep the default contextual formatting.
// Successful parses and help requests produce no error text.
NOSTD_API void append_args_error(String *output, const Args_Result &result, String_View message = {}) noexcept;
NOSTD_API void write_args_error(Args_Writer output, const Args_Result &result, String_View message = {}) noexcept;

[[nodiscard]] constexpr String_View to_string(Args_Status status) noexcept {
    switch (status) {
        using enum Args_Status;
        case OK:                    return "success";
        case HELP_REQUESTED:        return "help requested";
        case UNKNOWN_OPTION:        return "unknown option";
        case MISSING_VALUE:         return "missing value";
        case UNEXPECTED_VALUE:      return "unexpected value";
        case INVALID_VALUE:         return "invalid value";
        case VALUE_OUT_OF_RANGE:    return "value out of range";
        case UNEXPECTED_POSITIONAL: return "unexpected positional argument";
        case OUTPUT_FULL:           return "output buffer is full";
        case INVALID_BINDING:       return "argument destination is missing or has the wrong type";
    }
    return "argument parsing failed";
}

} // namespace nostd
