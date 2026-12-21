#include <nostd/args.hpp>

#include <nostd/any.hpp>
#include <nostd/array.hpp>
#include <nostd/detail/string_view_type.hpp>
#include <nostd/slice.hpp>
#include <nostd/string.hpp>
#include <nostd/string_view.hpp>
#include <nostd/types.hpp>

#include "check.hpp"

using namespace nostd;

namespace test_args_types {

enum class Mode : u8 {
    AUTOMATIC,
    MANUAL,
};

struct Unsupported {};
struct Wrong_Result {};
struct Throwing_Parser {};

[[nodiscard]] constexpr Args_Status parse_arg(String_View text, Mode *mode) noexcept {
    if (text == "auto")        *mode = Mode::AUTOMATIC;
    else if (text == "manual") *mode = Mode::MANUAL;
    else                       return Args_Status::INVALID_VALUE;
    return Args_Status::OK;
}

bool parse_arg(String_View, Wrong_Result *) noexcept;
Args_Status parse_arg(String_View, Throwing_Parser *);

} // namespace test_args_types

namespace {

bool prepared_flag                  = false;
s32 prepared_number                 = 0;
Array<u16> prepared_list;
u16 prepared_buffer[2]              = {};
usize prepared_buffer_size          = 0;
String_View prepared_positionals[1] = {};
usize prepared_positionals_size     = 0;
usize prepared_empty_size           = 0;

constexpr Args_Option PREPARED_OPTIONS[] = {
    bind_flag("-v", &prepared_flag),
    bind_arg("number", &prepared_number),
    bind_arg("list", &prepared_list),
    bind_arg("buffer", prepared_buffer, 2, &prepared_buffer_size),
    bind_arg<u16>("empty", nullptr, 0, &prepared_empty_size),
};

constexpr Args_Command PREPARED_COMMAND = {
    .name        = "tool",
    .options     = {.data = PREPARED_OPTIONS, .size = 5},
    .positionals = bind_positionals(prepared_positionals, 1, &prepared_positionals_size),
};

struct Settings {
    bool verbose = false;
    s32 jobs     = 0;
    Array<u16> ports;
    Array<s32> numbers;
};

constexpr Settings DEFAULT_SETTINGS  = {.jobs = 4};
constexpr String_View JOBS_ALIASES[] = {"-j"};
constexpr String_View HELP_ALIASES[] = {"-h", "--"};
constexpr Args_Syntax SETTINGS_SYNTAX = [] {
    Args_Syntax syntax                       = DEFAULT_ARG_SYNTAX;
    syntax.help_aliases                     = create_slice(HELP_ALIASES, 2);
    syntax.require_attached_prefixed_values = true;
    return syntax;
}();

constexpr Args_Option SETTINGS_OPTIONS[] = {
    bind_flag<&Settings::verbose>("-v", {.description = "Enable verbose output"}),
    bind_arg<&Settings::jobs>("--jobs", {.aliases = create_slice(JOBS_ALIASES, 1), .value_name = "N"}),
    bind_arg<&Settings::ports>("--ports", {.value_name = "PORT"}),
    bind_flag<&Settings::verbose>("-h", {.description = "Shadowed by help"}),
};

constexpr Args_Command SETTINGS_COMMANDS[] = {
    {
        .name = "run",
        .options = create_slice(SETTINGS_OPTIONS, 4),
        .positionals = bind_positionals<&Settings::numbers>(),
        .positional_usage = "[NUMBER...]"
    },
};

constexpr Args_Command SETTINGS_ROOT = {.commands = create_slice(SETTINGS_COMMANDS, 1)};

static_assert(is_type<bool>(PREPARED_OPTIONS[0].output.destination));
static_assert(is_type<s32>(PREPARED_OPTIONS[1].output.destination));
static_assert(is_type<Array<u16>>(PREPARED_OPTIONS[2].output.destination));
static_assert(is_type<u16>(PREPARED_OPTIONS[3].output.destination));
static_assert(is_empty(PREPARED_OPTIONS[4].output.destination));

void check_prepared_bindings() {
    const String_View input[] = {"-v", "number=8", "list=1,2", "buffer=3,4", "file", "empty=5"};
    const Args_Result result = parse_args({.data = input, .size = 6}, PREPARED_COMMAND);
    CHECK(result.status == Args_Status::OUTPUT_FULL && prepared_empty_size == 0);
    CHECK(prepared_flag && prepared_number == 8);
    CHECK(prepared_list.size == 2 && prepared_list.data[0] == 1 && prepared_list.data[1] == 2);
    CHECK(prepared_buffer_size == 2 && prepared_buffer[0] == 3 && prepared_buffer[1] == 4);
    CHECK(prepared_positionals_size == 1 && prepared_positionals[0] == "file");
    destroy(&prepared_list);
}

void check_member_bindings() {
    Settings first  = DEFAULT_SETTINGS;
    Settings second = DEFAULT_SETTINGS;
    const char *argv[] = {"tool", "run", "-v", "--jobs=-2", "--ports=80,443", "7"};
    const Args_Result parsed = parse_args({.syntax = &SETTINGS_SYNTAX, .bindings = &first}, 6, argv, SETTINGS_ROOT);
    CHECK(parsed.status == Args_Status::OK && parsed.command == &SETTINGS_COMMANDS[0]);
    CHECK(first.verbose && first.jobs == -2);
    CHECK(first.ports.size == 2 && first.ports.data[0] == 80 && first.ports.data[1] == 443);
    CHECK(first.numbers.size == 1 && first.numbers.data[0] == 7);
    CHECK(!second.verbose && second.jobs == 4 && second.ports.size == 0 && second.numbers.size == 0);

    const String_View input[] = {"run", "--", "-5"};
    const auto tokens         = create_slice(input, 3);
    CHECK(parse_args({.syntax = &SETTINGS_SYNTAX, .bindings = &second}, tokens, SETTINGS_ROOT).status == Args_Status::OK);
    CHECK(second.jobs == 4 && second.numbers.size == 1 && second.numbers.data[0] == -5);
    CHECK(first.jobs == -2 && first.numbers.size == 1);

    const Args_Result wrong = parse_args({.bindings = &first.jobs}, 6, argv, SETTINGS_ROOT);
    CHECK(wrong.status == Args_Status::INVALID_BINDING && wrong.option == &SETTINGS_OPTIONS[0]);
    const Args_Result unbound = parse_args(tokens, SETTINGS_ROOT);
    CHECK(unbound.status == Args_Status::INVALID_BINDING && unbound.token == "-5" && unbound.option == nullptr);

    const String_View invalid[] = {"run", "text"};
    const Args_Result invalid_positional = parse_args({.bindings = &first}, create_slice(invalid, 2), SETTINGS_ROOT);
    CHECK(invalid_positional.status == Args_Status::INVALID_VALUE && invalid_positional.value == "text");
    CHECK(invalid_positional.index == 1 && invalid_positional.option == nullptr && first.numbers.size == 1);

    destroy(&first.ports);
    destroy(&first.numbers);
    destroy(&second.numbers);
}

void check_diagnostics() {
    String output;
    const Args_Writer writer = {
        .context = &output,
        .write = [](void *context, String_View text) noexcept { append(static_cast<String *>(context), text); }
    };
    const Args_Parse_Options options = {
        .syntax = &SETTINGS_SYNTAX,
        .help = writer
    };
    const char *argv[]         = {"actual-tool", "run", "-h"};
    const Args_Result requested = parse_args(options, 3, argv, SETTINGS_ROOT);
    CHECK(requested.status == Args_Status::HELP_REQUESTED && requested.index == 2);
    CHECK(contains(to_string_view(output), "Usage: actual-tool run [options] [NUMBER...]"));
    CHECK(contains(to_string_view(output), "--ports PORT[,PORT...]"));
    CHECK(contains(to_string_view(output), "  -h  Show help"));
    CHECK(!contains(to_string_view(output), "Shadowed by help"));
    CHECK(!contains(to_string_view(output), "-h, --"));
    clear(&output);
    write_args_error(writer, requested);
    append_args_error(&output, {});
    CHECK(output.size == 0);

    Settings settings = DEFAULT_SETTINGS;
    const Args_Parse_Options bound = {
        .syntax = &SETTINGS_SYNTAX,
        .bindings = &settings,
        .help = writer
    };
    const char *invalid[]   = {"actual-tool", "run", "-j", "bad\n'\\"};
    const Args_Result result = parse_args(bound, 4, invalid, SETTINGS_ROOT);
    CHECK(result.status == Args_Status::INVALID_VALUE && result.command == &SETTINGS_COMMANDS[0]);
    CHECK(result.option == &SETTINGS_OPTIONS[1] && result.option_token == "-j" && result.option_index == 2);
    CHECK(result.token == invalid[3] && result.value == invalid[3] && result.index == 3);
    CHECK(output.size == 0 && settings.jobs == 4);
    write_args_error(writer, result);
    CHECK(to_string_view(output) == "'-j': invalid value ('bad\\x0a\\'\\\\'), expected N");

    clear(&output);
    const String_View unknown[] = {"run", "--wrong"};
    append_args_error(&output, parse_args(bound, create_slice(unknown, 2), SETTINGS_ROOT), "unrecognized switch");
    CHECK(to_string_view(output) == "'--wrong': unrecognized switch");

    clear(&output);
    const String_View missing[] = {"run", "-j", "--wrong"};
    const Args_Result strict = parse_args(bound, create_slice(missing, 3), SETTINGS_ROOT);
    CHECK(strict.status == Args_Status::MISSING_VALUE && strict.index == 1 && strict.option_index == 1);
    append_args_error(&output, strict);
    CHECK(to_string_view(output) == "'-j': missing value, expected N");

    clear(&output);
    write_args_help(writer, SETTINGS_ROOT, "custom-name", SETTINGS_SYNTAX);
    CHECK(contains(to_string_view(output), "Usage: custom-name [options] [command]"));
    destroy(&output);
}

void check_default_syntax() {
    bool verbose     = false;
    bool enabled     = true;
    s32 jobs         = 4;
    f32 scale        = 1.0f;
    f64 ratio        = 0.0;
    String_View name = "default";
    Array<String_View> files;
    Array<u16> ports;
    append(&ports, u16{22});

    const String_View verbose_aliases[] = {"-v", "verbose"};
    const Args_Option options[] = {
        bind_flag("--verbose", &verbose, {.aliases = {.data = verbose_aliases, .size = 2}}),
        bind_arg("--enabled", &enabled),
        bind_arg("--jobs", &jobs),
        bind_arg("--scale", &scale),
        bind_arg("--ratio", &ratio),
        bind_arg("name", &name),
        bind_arg("--port", &ports),
    };
    const Args_Command command = {
        .options = {.data = options, .size = 7},
        .positionals = bind_positionals(&files)
    };
    const char *argv[] = {"tool", "-v", "verbose", "--jobs", "-2", "--scale=-.5", "--ratio", "1.25e2",
                          "--enabled=false", "name=", "--port", "80, 443", "--port=8080", "-", "--", "--jobs"};
    const Args_Result result = parse_args(16, argv, command);
    CHECK(result.status == Args_Status::OK && result.command == &command);
    CHECK(verbose && !enabled && jobs == -2 && scale == -0.5f && ratio == 125.0);
    CHECK(name.size == 0 && name.data == argv[9] + 5);
    CHECK(ports.size == 4 && ports.data[0] == 22 && ports.data[1] == 80 &&
          ports.data[2] == 443 && ports.data[3] == 8080);
    CHECK(files.size == 2 && files.data[0] == "-" && files.data[1] == "--jobs");
    destroy(&ports);
    destroy(&files);
}

void check_custom_syntax() {
    bool batch = false;
    s32 count  = 2;
    String_View value;
    String_View positionals[3] = {};
    usize size                 = 0;
    const Args_Option options[] = {
        bind_flag("+batch", &batch),
        bind_arg("/count", &count),
        bind_arg("text", &value),
    };
    const Args_Command command = {
        .options = {.data = options, .size = 3},
        .positionals = bind_positionals(positionals, 3, &size),
    };
    const String_View prefixes[] = {"/", "+"};
    Args_Syntax syntax = {
        .option_prefixes = {.data = prefixes, .size = 2},
        .end_of_options = "stop",
        .value_separator = ':'
    };
    const String_View input[] = {"+batch", "/count:-7", "text", "/path", "--", "stop", "+batch", "text"};
    CHECK(parse_args({.data = input, .size = 8}, command, syntax).status == Args_Status::OK);
    CHECK(batch && count == -7 && value == "/path");
    CHECK(size == 3 && positionals[0] == "--" && positionals[1] == "+batch" && positionals[2] == "text");

    const String_View typo[] = {"/typo"};
    CHECK(parse_args({.data = typo, .size = 1}, command, syntax).status == Args_Status::UNKNOWN_OPTION);
    CHECK(parse_args({.data = typo, .size = 1}, command, {}).status == Args_Status::OUTPUT_FULL);
    size = 0;
    CHECK(parse_args({.data = typo, .size = 1}, command, {}).status == Args_Status::OK);
    CHECK(size == 1 && positionals[0] == "/typo");

    count = 2;
    const String_View no_separator[] = {"/count:-7"};
    CHECK(parse_args({.data = no_separator, .size = 1}, command, {}).status == Args_Status::OK);
    CHECK(count == 2 && size == 2 && positionals[1] == "/count:-7");
}

void check_commands_and_help() {
    bool global = false;
    bool local  = false;
    u32 count   = 0;
    const String_View global_aliases[] = {"-l"};
    const Args_Option global_options[]  = {bind_flag("--long", &global, {.aliases = {.data = global_aliases, .size = 1}})};
    const Args_Option local_options[]   = {bind_flag("--long", &local), bind_arg("count", &count)};
    const String_View child_aliases[]  = {"ls"};
    const Args_Command children[]       = {
        {
            .name = "list",
            .options = {.data = local_options, .size = 2},
            .aliases = {.data = child_aliases, .size = 1},
            .description = "List entries"
        },
    };
    const Args_Command groups[] = {
        {
            .name = "files",
            .commands = {.data = children, .size = 1}
        },
    };
    const Args_Command root = {
        .name = "tool",
        .options = {.data = global_options, .size = 1},
        .commands = {.data = groups, .size = 1}
    };
    const String_View input[] = {"files", "ls", "--long", "-l", "count", "3"};
    const Args_Result result = parse_args({.data = input, .size = 6}, root);
    CHECK(result.status == Args_Status::OK && result.command == &children[0]);
    CHECK(global && local && count == 3);

    String help;
    const String_View help_names[] = {"help", "/?"};
    Args_Syntax syntax   = DEFAULT_ARG_SYNTAX;
    syntax.help_aliases = {.data = help_names, .size = 2};
    const String_View wants_help[] = {"files", "list", "/?", "count", "7"};
    const Args_Result requested = parse_args({.data = wants_help, .size = 5}, root, syntax, &help);
    CHECK(requested.status == Args_Status::HELP_REQUESTED && requested.index == 2);
    CHECK(requested.command == &children[0] && count == 3);
    CHECK(contains(to_string_view(help), "Usage: tool files list [options]"));
    CHECK(contains(to_string_view(help), "  --long\n"));
    CHECK(contains(to_string_view(help), "  -l\n"));
    CHECK(contains(to_string_view(help), "help, /?"));
    CHECK(contains(to_string_view(help), "List entries"));
    CHECK(parse_args({.data = wants_help, .size = 5}, root).status == Args_Status::UNEXPECTED_POSITIONAL);
    clear(&help);
    append_args_help(&help, root, syntax);
    CHECK(contains(to_string_view(help), "Commands:\n  files"));
    destroy(&help);
}

void check_errors() {
    bool verbose = false;
    s8 level     = 3;
    u8 levels[3] = {7};
    usize count  = 1;
    Array<u8> dynamic;
    append(&dynamic, u8{9});
    const Args_Option options[] = {
        bind_flag("-v", &verbose),
        bind_arg("level", &level),
        bind_arg("levels", levels, 3, &count),
        bind_arg("dynamic", &dynamic),
    };
    const Args_Command command = {.options = {.data = options, .size = 4}};
    const char *argv[] = {"tool", "-v", "level", "-128", "levels", "1, 2, 3", "level", "8"};
    const Args_Result full = parse_args(8, argv, command);
    CHECK(full.status == Args_Status::OUTPUT_FULL && full.index == 5 && full.value == "3");
    CHECK(full.token == "1, 2, 3" && full.option_token == "levels" && full.option_index == 4);
    CHECK(full.option == &options[2] && verbose && level == -128 && count == 1 && levels[0] == 7);

    const String_View bad_list[] = {"dynamic=1, ,2"};
    const Args_Result bad = parse_args({.data = bad_list, .size = 1}, command);
    CHECK(bad.status == Args_Status::INVALID_VALUE && bad.index == 0 && bad.value.size == 0);
    CHECK(bad.option_index == 0 && bad.token == bad_list[0] && bad.option_token == "dynamic");
    CHECK(dynamic.size == 1 && dynamic.data[0] == 9);
    destroy(&dynamic);

    const String_View good_list[] = {"levels=1,2"};
    CHECK(parse_args({.data = good_list, .size = 1}, command).status == Args_Status::OK);
    CHECK(count == 3 && levels[1] == 1 && levels[2] == 2);

    const String_View range[]      = {"level=128"};
    const String_View junk[]       = {"level=128a"};
    const String_View missing[]    = {"level", "-v"};
    const String_View marker[]     = {"level", "--"};
    const String_View unexpected[] = {"-v="};
    CHECK(parse_args({.data = range, .size = 1}, command).status == Args_Status::VALUE_OUT_OF_RANGE);
    CHECK(parse_args({.data = junk, .size = 1}, command).status == Args_Status::INVALID_VALUE);
    CHECK(parse_args({.data = missing, .size = 2}, command).status == Args_Status::MISSING_VALUE);
    CHECK(parse_args({.data = marker, .size = 2}, command).status == Args_Status::MISSING_VALUE);
    CHECK(parse_args({.data = unexpected, .size = 1}, command).status == Args_Status::UNEXPECTED_VALUE);
    CHECK(level == -128);
    CHECK(parse_args(0, nullptr, command).status == Args_Status::OK);
}

void check_custom_values() {
    using test_args_types::Mode;

    Mode mode = Mode::AUTOMATIC;
    Array<Mode> modes;
    Mode buffer[2] = {};
    usize size     = 0;
    const Args_Option options[] = {
        bind_arg("mode", &mode),
        bind_arg("modes", &modes),
        bind_arg("buffer", buffer, 2, &size),
    };
    const Args_Command command = {.options = {.data = options, .size = 3}};
    const String_View input[] = {"mode=manual", "modes=auto,manual", "buffer=manual,auto"};
    CHECK(parse_args({.data = input, .size = 3}, command).status == Args_Status::OK);
    CHECK(mode == Mode::MANUAL);
    CHECK(modes.size == 2 && modes.data[0] == Mode::AUTOMATIC && modes.data[1] == Mode::MANUAL);
    CHECK(size == 2 && buffer[0] == Mode::MANUAL && buffer[1] == Mode::AUTOMATIC);

    const String_View invalid_scalar[] = {"mode=other"};
    const String_View invalid_list[]   = {"modes=manual,other"};
    CHECK(parse_args({.data = invalid_scalar, .size = 1}, command).status == Args_Status::INVALID_VALUE);
    CHECK(mode == Mode::MANUAL);
    CHECK(parse_args({.data = invalid_list, .size = 1}, command).status == Args_Status::INVALID_VALUE);
    CHECK(modes.size == 2);
    destroy(&modes);
}

} // namespace

static_assert(Is_Args_Value<String_View> && Is_Args_Value<unsigned long> && Is_Args_Value<f64>);
static_assert(!Is_Args_Value<const int> && !Is_Args_Value<int *> && !Is_Args_Value<char>);
static_assert(Is_Args_Value<test_args_types::Mode>);
static_assert(!Is_Args_Value<test_args_types::Unsupported> && !Is_Args_Value<test_args_types::Wrong_Result> &&
              !Is_Args_Value<test_args_types::Throwing_Parser>);

void test_args() {
    check_prepared_bindings();
    check_member_bindings();
    check_diagnostics();
    check_default_syntax();
    check_custom_syntax();
    check_commands_and_help();
    check_errors();
    check_custom_values();
}
