set_project("VRI-Framework")

set_version("0.1.5")

set_languages("cxx23")

-- true when this file is the top-level project and not included by another one
local is_root = (os.projectdir() == os.scriptdir())
set_config("root", is_root)
set_config("project_dir", os.scriptdir())

-- global options and shared rules, also consumed by embedding projects through embed.lua
includes("xmake/options.lua")
includes("xmake/rules.lua")

-- Align package runtimes with the consuming targets: static runtime on Windows, as in
-- the VRI / libvultra ecosystem. Otherwise the prebuilt vri package (MT/MTd) does not
-- match an MD consumer and the link fails with LNK2038.
if is_plat("windows") then
    add_requireconfs("**", {configs = {runtimes = is_mode("debug") and "MTd" or "MT"}})
end

if is_plat("windows") then
    add_cxxflags("/Zc:__cplusplus", {tools = {"msvc", "cl"}}) -- report the actual __cplusplus value
    add_cxxflags("/bigobj") -- raise the section limit of object files
    add_cxxflags("-D_SILENCE_STDEXT_ARR_ITERS_DEPRECATION_WARNING")
    add_cxxflags("/EHsc")
    if is_mode("debug") then
        set_runtimes("MTd")
    else
        set_runtimes("MT")
    end
else
    add_cxxflags("-fexceptions")
end

rule("clangd.config")
    on_config(function (target)
        if is_host("windows") then
            os.cp(".clangd.win", ".clangd")
        else
            os.cp(".clangd.nowin", ".clangd")
        end
    end)
rule_end()

add_rules("mode.debug", "mode.release")
add_rules("plugin.vsxmake.autoupdate")
add_rules("plugin.compile_commands.autoupdate", {outputdir = ".vscode", lsp = "clangd"})
add_rules("clangd.config")

add_repositories("my-xmake-repo https://github.com/zzxzzk115/xmake-repo.git backup")

includes("external")

includes("source")

if has_config("vrf_build_benchmarks") then
    includes("tools")
end

if has_config("vrf_build_tests") then
    includes("tests")
end

if has_config("vrf_build_examples") then
    includes("examples")
end
