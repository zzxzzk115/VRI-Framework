-- gaussian_rt: 3D Gaussian ray tracer on the inline ray-query path. A compute pass
-- emits one AABB per splat for a procedural BLAS, and a ray-query compute shader blends
-- the splats front to back. Gated on hasRayQuery, so it also runs on the Metal backend.

if has_config("vrf_cook_shaders") then
    rule("vrf.cook_gaussian_rt_shaders")
        before_build(function (target)
            import("core.project.project")
            local pkg = project.required_package("vshadersystem~host")
            assert(pkg, "vrf_cook_shaders is on but the vshadersystem~host tool is unavailable")
            local vshaderc = path.join(pkg:installdir(), "bin", "vshaderc")
            if is_host("windows") and not os.isfile(vshaderc) then vshaderc = vshaderc .. ".exe" end
            assert(os.isfile(vshaderc), "vshaderc host tool not found: " .. vshaderc)
            local shaderRoot = path.join(target:scriptdir(), "shaders")
            local args = {"build", "--shader_root", shaderRoot, "-o", path.join(shaderRoot, "gaussian_rt.vshlib"), "--no-wgsl"}
            if has_config("vrf_shader_debug_info") then table.insert(args, "--debug-info") end
            os.vrunv(vshaderc, args)
            cprint("${green}[cook]${clear} regenerated shaders/gaussian_rt.vshlib")
        end)
    rule_end()
end

rule("vrf.embed_gaussian_rt_shaders")
    on_config(function (target)
        target:add("includedirs", path.join(target:autogendir(), "shaders"))
    end)
    before_build(function (target)
        local src    = path.join(target:scriptdir(), "shaders", "gaussian_rt.vshlib")
        local gendir = path.join(target:autogendir(), "shaders")
        os.mkdir(gendir)
        local data  = io.readfile(src, {encoding = "binary"})
        local parts = {}
        for i = 1, #data do
            parts[#parts + 1] = string.format("0x%02x,", data:byte(i))
            if i % 20 == 0 then parts[#parts + 1] = "\n" end
        end
        io.writefile(path.join(gendir, "gaussian_rt.vshlib.h"), table.concat(parts))
    end)
rule_end()

target("vrf_example_gaussian_rt")
    set_kind("binary")
    set_languages("cxx23")
    add_deps("vrf")
    if has_config("vrf_cook_shaders") then
        add_rules("vrf.cook_gaussian_rt_shaders")
    end
    add_rules("vrf.embed_gaussian_rt_shaders")
    add_files("main.cpp")
    set_targetdir("$(builddir)/$(plat)/$(arch)/$(mode)/vrf_example_gaussian_rt")
