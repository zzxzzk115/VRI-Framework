-- rt_inpaint: standalone shading core of a ray-traced inpaint. A triangle BLAS/TLAS
-- (a synthetic scene) is traced by an inline ray-query compute shader that shades each
-- primary-ray hit with the triangle's geometric normal (Lambertian). This is the per-pixel
-- work the pixelwise-viewpoint-warping ray-traced inpaint performs at each disocclusion hole.
-- Gated on hasRayQuery; headless via VRF_EXAMPLE_AUTO_EXIT and VRF_EXAMPLE_SCREENSHOT.

if has_config("vrf_cook_shaders") then
    rule("vrf.cook_rt_inpaint_shaders")
        before_build(function (target)
            import("core.project.project")
            local pkg = project.required_package("vshadersystem~host")
            assert(pkg, "vrf_cook_shaders is on but the vshadersystem~host tool is unavailable")
            local vshaderc = path.join(pkg:installdir(), "bin", "vshaderc")
            if is_host("windows") and not os.isfile(vshaderc) then vshaderc = vshaderc .. ".exe" end
            assert(os.isfile(vshaderc), "vshaderc host tool not found: " .. vshaderc)
            local shaderRoot = path.join(target:scriptdir(), "shaders")
            local args = {"build", "--shader_root", shaderRoot, "-o", path.join(shaderRoot, "rt_inpaint.vshlib"), "--no-wgsl"}
            if has_config("vrf_shader_debug_info") then table.insert(args, "--debug-info") end
            os.vrunv(vshaderc, args)
            cprint("${green}[cook]${clear} regenerated shaders/rt_inpaint.vshlib")
        end)
    rule_end()
end

rule("vrf.embed_rt_inpaint_shaders")
    on_config(function (target)
        target:add("includedirs", path.join(target:autogendir(), "shaders"))
    end)
    before_build(function (target)
        local src    = path.join(target:scriptdir(), "shaders", "rt_inpaint.vshlib")
        local gendir = path.join(target:autogendir(), "shaders")
        os.mkdir(gendir)
        local data  = io.readfile(src, {encoding = "binary"})
        local parts = {}
        for i = 1, #data do
            parts[#parts + 1] = string.format("0x%02x,", data:byte(i))
            if i % 20 == 0 then parts[#parts + 1] = "\n" end
        end
        io.writefile(path.join(gendir, "rt_inpaint.vshlib.h"), table.concat(parts))
    end)
rule_end()

target("vrf_example_rt_inpaint")
    set_kind("binary")
    set_languages("cxx23")
    add_deps("vrf")
    if has_config("vrf_cook_shaders") then
        add_rules("vrf.cook_rt_inpaint_shaders")
    end
    add_rules("vrf.embed_rt_inpaint_shaders")
    add_files("main.cpp")
    set_targetdir("$(builddir)/$(plat)/$(arch)/$(mode)/vrf_example_rt_inpaint")
