#include "configurations.h"

#include "containers/array.h"
#include "settings/config_text.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

// The six CMake presets (CMakePresets.json), as data.
constexpr vse::Array<Configuration, 6> kConfigurations = {{
    {"linux", "Linux x64 with Clang (else GCC; --compiler picks)", Platform::Linux, Arch::X64, false,
     CompilerFamily::Clang, true},
    {"linux-nojit", "Linux x64 with LuaJIT's JIT compiler left out (interpreter only)", Platform::Linux, Arch::X64,
     false, CompilerFamily::Clang, false},
    {"windows-msvc", "Windows x64 with MSVC, found without a Developer Command Prompt", Platform::Windows, Arch::X64,
     true, CompilerFamily::Msvc, true},
    {"windows-clang-cl", "Windows x64 with clang-cl and lld-link against MSVC's headers and libraries",
     Platform::Windows, Arch::X64, true, CompilerFamily::ClangCl, true},
    {"macos-clang-x86_64", "macOS x86-64 with Apple clang (under Rosetta 2 on Apple silicon), deployment target 13.3",
     Platform::Macos, Arch::X64, true, CompilerFamily::AppleClang, true},
    {"macos-clang-arm64", "macOS arm64 with Apple clang: native on Apple silicon, compile-only on an Intel Mac",
     Platform::Macos, Arch::Arm64, true, CompilerFamily::AppleClang, false},
}};

constexpr vse::Array<ConfigureOption, 26> kOptions = {{
    {"build-type", true},
    {"compiler", true},
    {"unity", true},
    {"shared", false},
    {"no-shared", false},
    {"compile-only", false},
    {"no-compile-only", false},
    {"split-debug-info", false},
    {"no-split-debug-info", false},
    {"dsym", false},
    {"no-dsym", false},
    {"force-debug-checks", false},
    {"no-force-debug-checks", false},
    {"force-slow-checks", false},
    {"no-force-slow-checks", false},
    {"jit", true},
    {"windows-vulkan", true},
    {"vs-install-dir", true},
    {"windows-sdk-dir", true},
    {"windows-sdk-version", true},
    {"llvm-dir", true},
    {"vulkan-sdk", true},
    {"root", true},
    {"build-dir", true},
    {"fresh", false},
    {"link-root", false},
}};

bool Problem(Text* error, StringView a, StringView b = StringView(), StringView c = StringView(),
             StringView d = StringView())
{
    error->Clear();
    error->Append(a);
    error->Append(b);
    error->Append(c);
    error->Append(d);
    return false;
}

bool ParseOnOff(StringView value, bool* out)
{
    if (value == StringView("on"))
    {
        *out = true;
        return true;
    }
    if (value == StringView("off"))
    {
        *out = false;
        return true;
    }
    return false;
}

bool ParseAutoSwitch(StringView value, AutoSwitch* out)
{
    if (value == StringView("auto"))
    {
        *out = AutoSwitch::Auto;
        return true;
    }
    bool on = false;
    if (!ParseOnOff(value, &on))
    {
        return false;
    }
    *out = on ? AutoSwitch::On : AutoSwitch::Off;
    return true;
}

const char* AutoSwitchName(AutoSwitch value)
{
    return value == AutoSwitch::Auto ? "auto" : (value == AutoSwitch::On ? "on" : "off");
}

// The key of the choices file and the option for each boolean choice.
struct BoolChoice
{
    const char* key;
    bool Choices::* field;
};

constexpr vse::Array<BoolChoice, 8> kBoolChoices = {{
    {"unity", &Choices::unity},
    {"shared", &Choices::shared},
    {"compile_only", &Choices::compile_only},
    {"split_debug_info", &Choices::split_debug_info},
    {"dsym", &Choices::dsym},
    {"force_debug_checks", &Choices::force_debug_checks},
    {"force_slow_checks", &Choices::force_slow_checks},
    {"jit", &Choices::jit},
}};

struct TextChoice
{
    const char* key;
    Text Choices::* field;
};

constexpr vse::Array<TextChoice, 5> kPathChoices = {{
    {"vs_install_dir", &Choices::vs_install_dir},
    {"windows_sdk_dir", &Choices::windows_sdk_dir},
    {"windows_sdk_version", &Choices::windows_sdk_version},
    {"llvm_dir", &Choices::llvm_dir},
    {"vulkan_sdk", &Choices::vulkan_sdk},
}};

// `split-debug-info` -> `split_debug_info`.
Text KeyOfOption(StringView option)
{
    Text key = MakeText("");
    for (usize i = 0; i < option.Length(); ++i)
    {
        key.Append(option[i] == '-' ? '_' : option[i]);
    }
    return key;
}

bool SetValue(StringView key, StringView value, Choices* c, Text* error)
{
    if (key == StringView("configuration"))
    {
        if (FindConfiguration(value) == nullptr)
        {
            return Problem(error, "unknown configuration '", value, "'");
        }
        c->configuration = MakeText(value);
        return true;
    }
    if (key == StringView("build_type"))
    {
        return ParseBuildType(value, &c->build_type) ||
               Problem(error, "build_type is debug, release, relwithdebinfo or minsizerel, not '", value, "'");
    }
    if (key == StringView("compiler"))
    {
        if (value != StringView("clang") && value != StringView("gcc") && value != StringView("auto"))
        {
            return Problem(error, "compiler is clang, gcc or auto (Linux only), not '", value, "'");
        }
        c->compiler = MakeText(value == StringView("auto") ? StringView("") : value);
        return true;
    }
    if (key == StringView("windows_vulkan"))
    {
        return ParseAutoSwitch(value, &c->windows_vulkan) ||
               Problem(error, "windows_vulkan is auto, on or off, not '", value, "'");
    }
    for (const BoolChoice& choice : kBoolChoices)
    {
        if (key == StringView(choice.key))
        {
            return ParseOnOff(value, &(c->*choice.field)) ||
                   Problem(error, choice.key, " is on or off, not '", value, "'");
        }
    }
    for (const TextChoice& choice : kPathChoices)
    {
        if (key == StringView(choice.key))
        {
            if (value.Length() > 0 && !vse::settings::ConfigDocument::IsValidValue(value))
            {
                return Problem(error, choice.key, " cannot be kept in vsebuild.conf (blanks at an end, or ' #'): '",
                               value, "'");
            }
            c->*choice.field = NormalizePath(value);
            return true;
        }
    }
    return Problem(error, "unknown choice '", key, "'");
}

void AppendLine(Text* out, StringView key, StringView value)
{
    out->Append(key);
    out->Append(" = ");
    out->Append(value);
    out->Append('\n');
}

// A one-line C++ program, compiled and linked in a flavor: whether the compiler can build that flavor here.
bool ProbeFlavor(const Toolchain& t, Flavor flavor, DiscoveryHost* host, StringView probe_dir, Text* reason)
{
    const Text source = JoinPath(probe_dir, "probe.cpp");
    if (!host->WriteTextFile(source, "int main()\n{\n    return 0;\n}\n"))
    {
        *reason = MakeText("cannot write the probe program in ");
        reason->Append(probe_dir);
        return false;
    }
    List<Text> compile;
    List<Text> link;
    SanitizerOptions(t.family, flavor, &compile, &link);
    List<Text> args;
    const bool msvc = IsMsvcLike(t.family);
    Text output = JoinPath(probe_dir, "probe-");
    output.Append(FlavorName(flavor));
    if (msvc)
    {
        args.Push(MakeText("/nologo"));
    }
    for (const Text& flag : t.compile_flags)
    {
        args.Push(MakeText(flag));
    }
    for (const Text& flag : compile)
    {
        args.Push(MakeText(flag));
    }
    args.Push(MakeText(source));
    if (msvc)
    {
        Text object = MakeText("/Fo");
        object.Append(output);
        object.Append(".obj");
        Text exe = MakeText("/Fe");
        exe.Append(output);
        exe.Append(".exe");
        args.Push(vse::Move(object));
        args.Push(vse::Move(exe));
        args.Push(MakeText("/link"));
    }
    else
    {
        args.Push(MakeText("-o"));
        args.Push(MakeText(output));
    }
    for (const Text& flag : t.link_flags)
    {
        args.Push(MakeText(flag));
    }
    for (const Text& flag : link)
    {
        args.Push(MakeText(flag));
    }
    List<StringView> views;
    for (const Text& arg : args)
    {
        views.Push(arg.View());
    }
    RunResult result;
    if (!host->Run(t.cxx, vse::Span<const StringView>(views.Data(), views.Size()), 0, &result) || !result.started)
    {
        *reason = MakeText("the compiler could not be started for the probe");
        return false;
    }
    if (result.exit_code != 0)
    {
        *reason = MakeText("a one-line program does not compile and link with it");
        // The compiler's first line says why (a missing runtime library, an unknown option).
        usize end = 0;
        const StringView text = result.output.View();
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        if (end > 0)
        {
            reason->Append(": ");
            reason->Append(text.Substring(0, end));
        }
        return false;
    }
    return true;
}

}  // namespace

void CopyChoices(const Choices& from, Choices* to)
{
    to->configuration = MakeText(from.configuration);
    to->build_type = from.build_type;
    to->compiler = MakeText(from.compiler);
    for (const BoolChoice& choice : kBoolChoices)
    {
        to->*choice.field = from.*choice.field;
    }
    to->windows_vulkan = from.windows_vulkan;
    for (const TextChoice& choice : kPathChoices)
    {
        to->*choice.field = MakeText(from.*choice.field);
    }
}

const char* BuildTypeName(BuildType type)
{
    switch (type)
    {
    case BuildType::Debug: return "debug";
    case BuildType::Release: return "release";
    case BuildType::RelWithDebInfo: return "relwithdebinfo";
    case BuildType::MinSizeRel: return "minsizerel";
    }
    return "debug";
}

bool ParseBuildType(StringView name, BuildType* out)
{
    Text lower = MakeText("");
    for (usize i = 0; i < name.Length(); ++i)
    {
        const char c = name[i];
        lower.Append(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    for (const BuildType type :
         {BuildType::Debug, BuildType::Release, BuildType::RelWithDebInfo, BuildType::MinSizeRel})
    {
        if (lower == StringView(BuildTypeName(type)))
        {
            *out = type;
            return true;
        }
    }
    return false;
}

const char* FlavorName(Flavor flavor)
{
    switch (flavor)
    {
    case Flavor::Plain: return "plain";
    case Flavor::Asan: return "asan";
    case Flavor::Tsan: return "tsan";
    }
    return "plain";
}

vse::Span<const Configuration> Configurations()
{
    return vse::Span<const Configuration>(kConfigurations.Data(), kConfigurations.Size());
}

const Configuration* FindConfiguration(StringView name)
{
    for (const Configuration& c : kConfigurations)
    {
        if (name == StringView(c.name))
        {
            return &c;
        }
    }
    return nullptr;
}

void DefaultChoices(const Configuration& configuration, Choices* out)
{
    *out = Choices();
    out->configuration = MakeText(configuration.name);
    out->jit = configuration.jit;
}

vse::Span<const ConfigureOption> ConfigureOptions()
{
    return vse::Span<const ConfigureOption>(kOptions.Data(), kOptions.Size());
}

bool ApplyOption(StringView name, StringView value, Choices* choices, Text* error)
{
    if (name == StringView("root") || name == StringView("build-dir") || name == StringView("fresh") ||
        name == StringView("link-root"))
    {
        return true;  // where, or how: not a choice
    }
    for (const BoolChoice& choice : kBoolChoices)
    {
        const Text key = KeyOfOption(name);
        // A bare flag turns a choice on and `--no-<name>` turns it off; `--unity` and `--jit` take on|off.
        if (key == StringView(choice.key) && name != StringView("unity") && name != StringView("jit"))
        {
            choices->*choice.field = true;
            return true;
        }
        if (name.StartsWith("no-") && KeyOfOption(name.Substring(3)) == StringView(choice.key))
        {
            choices->*choice.field = false;
            return true;
        }
    }
    const Text key = KeyOfOption(name);
    return SetValue(key, value, choices, error);
}

void WriteChoices(const Choices& c, Text* out)
{
    out->Append(
        "# The choices of this build tree, kept by `vsebuild configure` and read by every vsebuild command run on\n"
        "# it. Run `vsebuild configure <configuration> [options]` again to change them (or edit this file).\n");
    AppendLine(out, "configuration", c.configuration);
    AppendLine(out, "build_type", BuildTypeName(c.build_type));
    AppendLine(out, "compiler", c.compiler.Length() > 0 ? c.compiler.View() : StringView("auto"));
    for (const BoolChoice& choice : kBoolChoices)
    {
        AppendLine(out, choice.key, c.*choice.field ? "on" : "off");
    }
    AppendLine(out, "windows_vulkan", AutoSwitchName(c.windows_vulkan));
    for (const TextChoice& choice : kPathChoices)
    {
        if ((c.*choice.field).Length() > 0)
        {
            AppendLine(out, choice.key, c.*choice.field);
        }
    }
}

bool ReadChoices(StringView text, Choices* out, Text* error)
{
    vse::settings::ConfigDocument doc;
    vse::settings::ConfigReport report;
    doc.Parse(text, &report);
    if (report.error_count > 0)
    {
        vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
        b.Append("vsebuild.conf line ").AppendUInt(report.errors[0].line).Append(": ").Append(report.errors[0].message);
        *error = MakeText(b.View());
        return false;
    }
    // Keys the file leaves out keep the configuration's defaults (linux-nojit's `jit = off`), not the struct's.
    StringView configuration_name;
    const Configuration* configuration = doc.Find("configuration", &configuration_name)
                                             ? FindConfiguration(configuration_name)
                                             : nullptr;
    if (configuration == nullptr)
    {
        *error = MakeText(configuration_name.Length() > 0 ? StringView("vsebuild.conf names an unknown configuration")
                                                          : StringView("vsebuild.conf names no configuration"));
        return false;
    }
    vse::Vector<vse::settings::Key> keys;
    doc.Keys(StringView(""), &keys);
    Choices c;
    DefaultChoices(*configuration, &c);
    for (const vse::settings::Key& key : keys)
    {
        StringView value;
        doc.Find(key.View(), &value);
        if (!SetValue(key.View(), value, &c, error))
        {
            vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
            b.Append("vsebuild.conf line ").AppendUInt(doc.LineOf(key.View())).Append(": ").Append(error->View());
            *error = MakeText(b.View());
            return false;
        }
    }
    *out = vse::Move(c);
    return true;
}

void SanitizerOptions(CompilerFamily family, Flavor flavor, List<Text>* compile, List<Text>* link)
{
    compile->Clear();
    link->Clear();
    if (flavor == Flavor::Plain)
    {
        return;
    }
    if (family == CompilerFamily::Msvc)
    {
        // _DISABLE_STL_ANNOTATION: the objects of the ASan flavor turn the standard library's container annotations off
        // to match Catch2's (built without ASan), or the linker refuses the mix (LNK2038). cl records the runtime
        // libraries in the objects, so the link adds nothing.
        if (flavor == Flavor::Asan)
        {
            compile->Push(MakeText("/fsanitize=address"));
            compile->Push(MakeText("/D_DISABLE_STL_ANNOTATION"));
        }
        return;
    }
    if (family == CompilerFamily::ClangCl)
    {
        return;
    }
    if (flavor == Flavor::Asan)
    {
        for (const StringView o : {StringView("-fsanitize=address,undefined"), StringView("-fno-sanitize=vptr"),
                                   StringView("-fno-omit-frame-pointer"), StringView("-g")})
        {
            compile->Push(MakeText(o));
        }
        link->Push(MakeText("-fsanitize=address,undefined"));
    }
    else
    {
        for (const StringView o :
             {StringView("-fsanitize=thread"), StringView("-fno-omit-frame-pointer"), StringView("-g")})
        {
            compile->Push(MakeText(o));
        }
        link->Push(MakeText("-fsanitize=thread"));
    }
}

bool ResolveTree(const Choices& choices, DiscoveryHost* host, StringView probe_dir, ConfiguredTree* out, Text* error)
{
    const Configuration* configuration = FindConfiguration(choices.configuration);
    if (configuration == nullptr)
    {
        return Problem(error, "unknown configuration '", choices.configuration, "'");
    }
    ToolchainRequest request;
    request.platform = configuration->platform;
    request.arch = configuration->arch;
    if (configuration->compiler_fixed)
    {
        request.family = configuration->compiler;
        request.family_given = true;
        if (choices.compiler.Length() > 0)
        {
            return Problem(error, "--compiler is for the Linux configurations; ", configuration->name, " builds with ",
                           CompilerFamilyName(configuration->compiler));
        }
    }
    else if (choices.compiler.Length() > 0)
    {
        request.family = choices.compiler == StringView("gcc") ? CompilerFamily::Gcc : CompilerFamily::Clang;
        request.family_given = true;
    }
    request.vs_install_dir = MakeText(choices.vs_install_dir);
    request.windows_sdk_dir = MakeText(choices.windows_sdk_dir);
    request.windows_sdk_version = MakeText(choices.windows_sdk_version);
    request.llvm_dir = MakeText(choices.llvm_dir);
    request.vulkan_sdk = MakeText(choices.vulkan_sdk);

    ConfiguredTree tree;
    if (!DiscoverToolchain(request, host, &tree.toolchain, error))
    {
        return false;
    }
    const Toolchain& t = tree.toolchain;

    // The flavors: plain always; the sanitizers where the compiler has them and a probe program builds.
    tree.flavors.Push(Flavor::Plain);
    for (const Flavor flavor : {Flavor::Asan, Flavor::Tsan})
    {
        Text why = MakeText("");
        bool for_good = false;  // the compiler never has it: nothing to probe, now or later
        if (t.family == CompilerFamily::ClangCl && flavor == Flavor::Asan)
        {
            for_good = true;
            why = MakeText("clang-cl: AddressSanitizer's runtime libraries are not wired up (the configuration is "
                           "plain only)");
        }
        else if (IsMsvcLike(t.family) && flavor == Flavor::Tsan)
        {
            for_good = true;
            why = MakeText("MSVC has no ThreadSanitizer");
        }
        else
        {
            ProbeFlavor(t, flavor, host, probe_dir, &why);
        }
        if (why.Length() == 0)
        {
            tree.flavors.Push(flavor);
        }
        else
        {
            Text line = MakeText(FlavorName(flavor));
            line.Append(": ");
            line.Append(why);
            tree.dropped_flavors.Push(vse::Move(line));
            tree.dropped_for_good += for_good ? 1 : 0;
        }
    }

    tree.compile_only = choices.compile_only || !t.can_run;
    if (configuration->platform == Platform::Linux)
    {
        tree.have_vulkan = true;
    }
    else if (configuration->platform == Platform::Windows)
    {
        if (choices.windows_vulkan == AutoSwitch::On && t.vulkan_sdk.Length() == 0)
        {
            return Problem(error, "--windows-vulkan=on but no Vulkan SDK was found (ENGINE_VULKAN_SDK, VULKAN_SDK, "
                                  "C:/VulkanSDK/<version>). See BUILD.md");
        }
        tree.have_vulkan = choices.windows_vulkan != AutoSwitch::Off && t.vulkan_sdk.Length() > 0;
    }
    const bool release_like = choices.build_type == BuildType::Release || choices.build_type == BuildType::MinSizeRel;
    Text build_config = MakeText("ENGINE_BUILD_CONFIG=\"");
    build_config.Append(BuildTypeName(choices.build_type));
    build_config.Append('"');
    tree.defines.Push(MakeText(release_like ? "ENGINE_CRASH_HANDLER_DEFAULT=0" : "ENGINE_CRASH_HANDLER_DEFAULT=1"));
    tree.defines.Push(vse::Move(build_config));

    CopyChoices(choices, &tree.choices);
    *out = vse::Move(tree);
    return true;
}

void DescribeTree(const ConfiguredTree& tree, Text* out)
{
    const Toolchain& t = tree.toolchain;
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.Append("configuration: ")
        .Append(tree.choices.configuration)
        .Append(" (")
        .Append(PlatformName(t.platform))
        .Append(' ')
        .Append(ArchName(t.arch))
        .Append(", ")
        .Append(BuildTypeName(tree.choices.build_type))
        .Append(")\n");
    b.Append("compiler:      ")
        .Append(CompilerFamilyName(t.family))
        .Append(' ')
        .AppendUInt(t.version.major)
        .Append('.')
        .AppendUInt(t.version.minor)
        .Append('.')
        .AppendUInt(t.version.patch)
        .Append(" (")
        .Append(t.cxx)
        .Append(")\n");
    b.Append("c compiler:    ").Append(t.cc).Append('\n');
    b.Append("archiver:      ").Append(t.archiver).Append('\n');
    b.Append("linker:        ").Append(t.linker).Append('\n');
    if (t.sysroot.Length() > 0)
    {
        b.Append("sdk:           ").Append(t.sysroot).Append('\n');
    }
    if (t.windows_sdk_dir.Length() > 0)
    {
        b.Append("windows sdk:   ").Append(t.windows_sdk_dir).Append(" (").Append(t.windows_sdk_version).Append(")\n");
    }
    if (t.platform == Platform::Windows)
    {
        b.Append("vulkan:        ")
            .Append(tree.have_vulkan ? StringView("on (SDK ") : StringView("off: Direct3D 12 only"))
            .Append(tree.have_vulkan ? t.vulkan_sdk.View() : StringView(""))
            .Append(tree.have_vulkan ? ")\n" : "\n");
    }
    b.Append("flavors:       ");
    for (usize i = 0; i < tree.flavors.Size(); ++i)
    {
        b.Append(i > 0 ? ", " : "").Append(FlavorName(tree.flavors[i]));
    }
    b.Append('\n');
    for (const Text& dropped : tree.dropped_flavors)
    {
        b.Append("  left out:    ").Append(dropped).Append('\n');
    }
    b.Append("unity:         ").Append(tree.choices.unity ? "on" : "off").Append('\n');
    b.Append("engine:        ").Append(tree.choices.shared ? "one shared library" : "static libraries").Append('\n');
    if (tree.compile_only)
    {
        b.Append("compile-only:  ")
            .Append(tree.choices.compile_only ? "on (chosen)" : "on (this machine cannot run what it builds)")
            .Append('\n');
    }
    for (const Text& note : t.notes)
    {
        b.Append("warning:       ").Append(note).Append('\n');
    }
    out->Append(b.View());
}

}  // namespace vsebuild
