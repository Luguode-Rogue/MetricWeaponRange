set_xmakever("3.0.0")
set_languages("c++23")
set_arch("x64")
set_runtimes("MT")
add_rules("mode.releasedbg")
includes("vendor/commonlibf4")
set_project("MetricWeaponRange")
set_version("1.1.2")

target("MetricWeaponRange")
    set_kind("shared")
    add_syslinks("user32")
    add_deps("commonlibf4")
    add_files("Plugin.cpp")
    set_targetdir("dist/F4SE/Plugins")
    add_cxxflags("/utf-8", {force=true})
    if is_plat("windows") then
        add_shflags("/PDBALTPATH:MetricWeaponRange.pdb", {force=true})
    end
