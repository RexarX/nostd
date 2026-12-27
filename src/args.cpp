#include <nostd/args.hpp>

#include <nostd/any.hpp>
#include <nostd/assert.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>
#include <nostd/detail/slice_type.hpp>

namespace nostd {

namespace {

struct Args_Input {
    const char *const *argv  = nullptr;
    const String_View *views = nullptr;
    usize size               = 0;
};

struct Args_Scope {
    const Args_Command *command = nullptr;
    const Args_Scope *parent    = nullptr;
};

struct Matched_Option {
    const Args_Option *option = nullptr;
    String_View spelling;
    String_View value;
    bool attached             = false;
};

[[nodiscard]] constexpr String_View read_token(Args_Input input, usize index) noexcept {
    if (input.views != nullptr) return input.views[index];
    NOSTD_ASSERT(input.argv[index] != nullptr);
    return input.argv[index];
}

[[nodiscard]] constexpr bool has_alias(Slice<const String_View> aliases, String_View token) noexcept {
    for (String_View alias : aliases) {
        NOSTD_ASSERT(!is_empty(alias));
        if (alias == token) return true;
    }
    return false;
}

[[nodiscard]] constexpr const Args_Option *find_option(const Args_Scope &scope, String_View token) noexcept {
    for (const Args_Scope *current = &scope; current != nullptr; current = current->parent) {
        for (const Args_Option &option : current->command->options) {
            NOSTD_ASSERT(!is_empty(option.name));
            if (option.name == token || has_alias(option.info.aliases, token)) return &option;
        }
    }
    return nullptr;
}

[[nodiscard]] constexpr const Args_Command *find_command(
        const Args_Command &command,
        String_View token) noexcept {
    for (const Args_Command &child : command.commands) {
        NOSTD_ASSERT(!is_empty(child.name));
        if (child.name == token || has_alias(child.aliases, token)) return &child;
    }
    return nullptr;
}

[[nodiscard]] constexpr usize find_separator(String_View text, char separator) noexcept {
    if (separator != 0) {
        for (usize index = 0; index < text.size; ++index) {
            if (text.data[index] == separator) return index;
        }
    }
    return text.size;
}

[[nodiscard]] constexpr Matched_Option find_attached_option(
        const Args_Scope &scope,
        String_View token,
        char separator) noexcept {
    const usize split = find_separator(token, separator);
    if (split == token.size) return {};
    const String_View spelling = slice(token, 0, split);
    return {
        .option = find_option(scope, spelling),
        .spelling = spelling,
        .value = slice(token, split + 1),
        .attached = true
    };
}

[[nodiscard]] constexpr bool ends_options(const Args_Syntax &syntax, String_View token) noexcept {
    return !is_empty(syntax.end_of_options) && token == syntax.end_of_options;
}

[[nodiscard]] constexpr bool has_option_prefix(const Args_Syntax &syntax, String_View token) noexcept {
    for (String_View prefix : syntax.option_prefixes) {
        NOSTD_ASSERT(!is_empty(prefix));
        if (!is_empty(prefix) && token.size > prefix.size && slice(token, 0, prefix.size) == prefix) return true;
    }
    return false;
}

[[nodiscard]] constexpr bool starts_option(
        const Args_Scope &scope,
        const Args_Syntax &syntax,
        String_View token) noexcept {
    return ends_options(syntax, token) || has_alias(syntax.help_aliases, token) ||
            find_option(scope, token) != nullptr ||
            find_attached_option(scope, token, syntax.value_separator).option != nullptr ||
            (syntax.require_attached_prefixed_values && has_option_prefix(syntax, token));
}

[[nodiscard]] const Args_Output &resolve_output(
        const Args_Output &output,
        Any bindings,
        Args_Output *resolved) noexcept {
    if (output.resolve == nullptr) return output;
    *resolved = output.resolve(bindings);
    return *resolved;
}

[[nodiscard]] Args_Status write_list(
        const Args_Output &output,
        char separator,
        String_View *value) noexcept {
    NOSTD_ASSERT(output.size != nullptr);

    const usize initial_size = *output.size;
    String_View remaining    = *value;
    while (true) {
        const usize split         = find_separator(remaining, separator);
        const String_View element = trim(slice(remaining, 0, split));
        const Args_Status status   = is_empty(element) ? Args_Status::INVALID_VALUE : output.write(output, element);
        if (status != Args_Status::OK) {
            *output.size = initial_size;
            *value       = element;
            return status;
        }
        if (split == remaining.size) return Args_Status::OK;
        remaining = slice(remaining, split + 1);
    }
}

void write_text(Args_Writer output, String_View text) noexcept {
    output.write(output.context, text);
}

void write_text(Args_Writer output, char character) noexcept {
    write_text(output, create_string_view(&character, 1));
}

[[nodiscard]] Args_Writer create_string_writer(String *output) noexcept {
    if (output == nullptr) return {};
    return {
        .context = output,
        .write = [](void *context, String_View text) noexcept { append(static_cast<String *>(context), text); }
    };
}

void write_command_path(Args_Writer output, const Args_Scope &scope, String_View program) noexcept {
    if (scope.parent != nullptr) {
        write_command_path(output, *scope.parent, program);
        write_text(output, ' ');
        write_text(output, scope.command->name);
    } else {
        write_text(output, is_empty(scope.command->name) ? program : scope.command->name);
    }
}

void write_description(Args_Writer output, String_View description) noexcept {
    if (!is_empty(description)) {
        write_text(output, "  ");
        write_text(output, description);
    }
    write_text(output, '\n');
}

void write_help_option(
        Args_Writer output,
        const Args_Scope &scope,
        const Args_Syntax &syntax,
        const Args_Option &option) noexcept {
    bool visible = false;
    const auto write_name = [output, &scope, &syntax, &option, &visible](String_View name) noexcept {
        if (ends_options(syntax, name) || has_alias(syntax.help_aliases, name) || find_option(scope, name) != &option) return;
        write_text(output, visible ? ", " : "  ");
        write_text(output, name);
        visible = true;
    };
    write_name(option.name);
    for (String_View alias : option.info.aliases) {
        write_name(alias);
    }
    if (!visible) return;

    if (option.kind != Args_Kind::FLAG) {
        const String_View value_name = is_empty(option.info.value_name) ? String_View{"VALUE"} : option.info.value_name;
        write_text(output, ' ');
        write_text(output, value_name);
        if (option.kind == Args_Kind::LIST && syntax.list_separator != 0) {
            write_text(output, '[');
            write_text(output, syntax.list_separator);
            write_text(output, value_name);
            write_text(output, "...]");
        }
    }
    write_description(output, option.info.description);
}

void write_help(
        Args_Writer output,
        const Args_Scope &scope,
        const Args_Syntax &syntax,
        String_View program) noexcept {
    const Args_Command &command = *scope.command;
    bool has_options           = syntax.help_aliases.size != 0;
    for (const Args_Scope *current = &scope; current != nullptr; current = current->parent) {
        has_options = has_options || current->command->options.size != 0;
    }

    write_text(output, "Usage: ");
    write_command_path(output, scope, program);
    if (has_options) write_text(output, " [options]");
    if (command.commands.size != 0) write_text(output, " [command]");
    if (command.positionals.output.write != nullptr || command.positionals.output.resolve != nullptr) {
        write_text(output, ' ');
        write_text(output, is_empty(command.positional_usage) ? String_View{"[ARGS...]"} : command.positional_usage);
    }
    write_text(output, '\n');
    if (!is_empty(command.description)) {
        write_text(output, command.description);
        write_text(output, '\n');
    }

    if (has_options) {
        write_text(output, "\nOptions:\n");
        for (const Args_Scope *current = &scope; current != nullptr; current = current->parent) {
            for (const Args_Option &option : current->command->options) {
                write_help_option(output, scope, syntax, option);
            }
        }
        bool first = true;
        for (String_View alias : syntax.help_aliases) {
            if (ends_options(syntax, alias)) continue;
            write_text(output, first ? "  " : ", ");
            write_text(output, alias);
            first = false;
        }
        if (!first) write_description(output, "Show help");
    }

    if (command.commands.size != 0) {
        write_text(output, "\nCommands:\n");
        for (const Args_Command &child : command.commands) {
            write_text(output, "  ");
            write_text(output, child.name);
            for (String_View alias : child.aliases) {
                write_text(output, ", ");
                write_text(output, alias);
            }
            write_description(output, child.description);
        }
    }
}

void write_quoted(Args_Writer output, String_View text) noexcept {
    constexpr char HEX[] = "0123456789abcdef";
    write_text(output, '\'');
    usize start = 0;
    for (usize index = 0; index < text.size; ++index) {
        const char character = text.data[index];
        const u8 byte        = static_cast<u8>(character);
        if (byte >= 32 && byte != 127 && character != '\'' && character != '\\') continue;

        if (index != start) write_text(output, slice(text, start, index));
        if (byte < 32 || byte == 127) {
            const char escaped[] = {'\\', 'x', HEX[byte >> 4], HEX[byte & 15]};
            write_text(output, create_string_view(escaped, sizeof(escaped)));
        } else {
            const char escaped[] = {'\\', character};
            write_text(output, create_string_view(escaped, sizeof(escaped)));
        }
        start = index + 1;
    }
    if (start != text.size) write_text(output, slice(text, start));
    write_text(output, '\'');
}

[[nodiscard]] Args_Result apply_option(
        Args_Input input,
        usize *index,
        const Args_Scope &scope,
        const Args_Syntax &syntax,
        Any bindings,
        String_View token,
        Matched_Option match) noexcept {
    const Args_Option &option = *match.option;
    Args_Result result = {
        .command = scope.command,
        .option = &option,
        .index = *index,
        .token = token,
        .value = match.value,
        .option_index = *index,
        .option_token = match.spelling
    };
    if (option.kind == Args_Kind::FLAG && match.attached) {
        result.status = Args_Status::UNEXPECTED_VALUE;
        return result;
    }

    if (option.kind != Args_Kind::FLAG && !match.attached) {
        if (*index + 1 == input.size) {
            result.status = Args_Status::MISSING_VALUE;
            return result;
        }
        const String_View value = read_token(input, *index + 1);
        if (starts_option(scope, syntax, value)) {
            result.status = Args_Status::MISSING_VALUE;
            return result;
        }
        *index += 1;
        result.index = *index;
        result.token = value;
        result.value = value;
    }

    Args_Output resolved;
    const Args_Output &output = resolve_output(option.output, bindings, &resolved);
    if (output.write == nullptr) [[unlikely]] {
        result.status = Args_Status::INVALID_BINDING;
        return result;
    }
    result.status = option.kind == Args_Kind::LIST
            ? write_list(output, syntax.list_separator, &result.value)
            : output.write(output, result.value);
    return result;
}

[[nodiscard]] Args_Result parse_scope(
        Args_Input input,
        usize index,
        const Args_Scope &scope,
        const Args_Syntax &syntax,
        const Args_Parse_Options &options,
        String_View program) noexcept {
    bool options_ended    = false;
    bool positionals_seen = false;
    for (; index < input.size; ++index) {
        const String_View token = read_token(input, index);
        if (!options_ended) {
            if (ends_options(syntax, token)) {
                options_ended = true;
                continue;
            }

            if (has_alias(syntax.help_aliases, token)) {
                if (options.help.write != nullptr) write_help(options.help, scope, syntax, program);
                return {
                    .status = Args_Status::HELP_REQUESTED,
                    .command = scope.command,
                    .index = index,
                    .token = token
                };
            }
            Matched_Option match = {.option = find_option(scope, token), .spelling = token};
            if (match.option == nullptr && !positionals_seen) {
                const Args_Command *child = find_command(*scope.command, token);
                if (child != nullptr) {
                    return parse_scope(input, index + 1, {.command = child, .parent = &scope}, syntax, options, program);
                }
            }
            if (match.option == nullptr) match = find_attached_option(scope, token, syntax.value_separator);
            if (match.option != nullptr) {
                const Args_Result result = apply_option(input, &index, scope, syntax, options.bindings, token, match);
                if (result.status != Args_Status::OK) return result;
                continue;
            }

            if (has_option_prefix(syntax, token)) {
                return {
                    .status = Args_Status::UNKNOWN_OPTION,
                    .command = scope.command,
                    .index = index,
                    .token = token
                };
            }
        }

        const Args_Output &binding = scope.command->positionals.output;
        Args_Output resolved;
        const Args_Output &output  = resolve_output(binding, options.bindings, &resolved);
        Args_Status status         = Args_Status::UNEXPECTED_POSITIONAL;
        if (output.write != nullptr) {
            status = output.write(output, token);
        } else if (binding.resolve != nullptr) {
            status = Args_Status::INVALID_BINDING;
        }
        if (status != Args_Status::OK) {
            return {
                .status = status,
                .command = scope.command,
                .index = index,
                .token = token,
                .value = token
            };
        }
        positionals_seen = true;
    }
    return {.command = scope.command};
}

} // namespace

Args_Result parse_args(
        int argc,
        const char *const *argv,
        const Args_Command &root,
        const Args_Syntax &syntax,
        String *help_output) noexcept {
    return parse_args({.syntax = &syntax, .help = create_string_writer(help_output)}, argc, argv, root);
}

Args_Result parse_args(
        Slice<const String_View> tokens,
        const Args_Command &root,
        const Args_Syntax &syntax,
        String *help_output) noexcept {
    return parse_args({.syntax = &syntax, .help = create_string_writer(help_output)}, tokens, root);
}

Args_Result parse_args(
        const Args_Parse_Options &options,
        int argc,
        const char *const *argv,
        const Args_Command &root) noexcept {
    NOSTD_ASSERT(argc >= 0);
    NOSTD_ASSERT(argv != nullptr || argc == 0);
    if (argc <= 0) return {.command = &root};

    const Args_Input input    = {
        .argv = argv,
        .size = static_cast<usize>(argc)
    };
    const Args_Syntax &syntax = options.syntax != nullptr ? *options.syntax : DEFAULT_ARG_SYNTAX;
    return parse_scope(input, 1, {.command = &root}, syntax, options, read_token(input, 0));
}

Args_Result parse_args(
        const Args_Parse_Options &options,
        Slice<const String_View> tokens,
        const Args_Command &root) noexcept {
    NOSTD_ASSERT(tokens.data != nullptr || tokens.size == 0);
    const Args_Input input    = {
        .views = tokens.data,
        .size = tokens.size
    };
    const Args_Syntax &syntax = options.syntax != nullptr ? *options.syntax : DEFAULT_ARG_SYNTAX;
    return parse_scope(input, 0, {.command = &root}, syntax, options, "program");
}

void append_args_help(String *output, const Args_Command &command, const Args_Syntax &syntax) noexcept {
    NOSTD_ASSERT(output != nullptr);
    write_args_help(create_string_writer(output), command, "program", syntax);
}

void write_args_help(Args_Writer output, const Args_Command &command, String_View program, const Args_Syntax &syntax) noexcept {
    NOSTD_ASSERT(output.write != nullptr);
    write_help(output, {.command = &command}, syntax, program);
}

void append_args_error(String *output, const Args_Result &result, String_View message) noexcept {
    NOSTD_ASSERT(output != nullptr);
    write_args_error(create_string_writer(output), result, message);
}

void write_args_error(Args_Writer output, const Args_Result &result, String_View message) noexcept {
    NOSTD_ASSERT(output.write != nullptr);
    if (result.status == Args_Status::OK || result.status == Args_Status::HELP_REQUESTED) return;

    const bool shows_value = result.status == Args_Status::UNEXPECTED_VALUE ||
            result.status == Args_Status::INVALID_VALUE ||
            result.status == Args_Status::VALUE_OUT_OF_RANGE ||
            result.status == Args_Status::OUTPUT_FULL;
    if (result.option != nullptr) {
        write_quoted(output, result.option_token);
        write_text(output, ": ");
    } else if (!shows_value) {
        write_quoted(output, result.token);
        write_text(output, ": ");
    }
    write_text(output, is_empty(message) ? to_string(result.status) : message);
    if (shows_value) {
        write_text(output, " (");
        write_quoted(output, result.value);
        write_text(output, ')');
    }
    if (result.option != nullptr && !is_empty(result.option->info.value_name) &&
            (result.status == Args_Status::MISSING_VALUE || result.status == Args_Status::INVALID_VALUE ||
             result.status == Args_Status::VALUE_OUT_OF_RANGE)) {
        write_text(output, ", expected ");
        write_text(output, result.option->info.value_name);
    }
}

} // namespace nostd
