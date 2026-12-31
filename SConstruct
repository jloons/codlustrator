import os

vars = Variables(None, ARGUMENTS)
vars.Add(EnumVariable("mode", "Build mode", "debug", allowed_values=("debug", "release")))
vars.Add(BoolVariable("sanitize", "Enable ASan + UBSan on first-party code in debug mode", True))
vars.Add(BoolVariable("portable", "Link libstdc++ and libgcc statically (Linux release builds)", False))

base_env = Environment(variables=vars, ENV=os.environ)
Help(vars.GenerateHelpText(base_env))

mode = base_env["mode"]
use_sanitizers = (mode == "debug") and bool(base_env["sanitize"])
use_portable = bool(base_env["portable"])

if mode == "debug" and not use_sanitizers:
    build_dir = "build/debug-nosan"
else:
    build_dir = f"build/{mode}"

os.makedirs(build_dir, exist_ok=True)
SConsignFile(os.path.join(build_dir, ".sconsign"))

with open("VERSION", "r", encoding="utf-8") as _vf:
    project_version = _vf.read().strip()
if not project_version:
    raise RuntimeError("VERSION file is empty")

# Third-party environment: compiled fast with -O2 and without sanitizers.
thirdparty_env = Environment(
    ENV=os.environ,
    CC="clang",
    CXX="clang++",
    CXXFLAGS=[
        "-std=c++17",
        "-O2",
        "-DNDEBUG",
        "-w",
        "-fno-exceptions",
    ],
)

# First-party environment: strict C++20 warnings, no exceptions, optional ASan + UBSan.
fp_cxxflags = [
    "-std=c++20",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-fno-exceptions",
]
fp_linkflags = []

if mode == "debug":
    fp_cxxflags += ["-g", "-O1", "-fno-omit-frame-pointer"]
    if use_sanitizers:
        san_flag = "-fsanitize=address,undefined"
        fp_cxxflags.append(san_flag)
        fp_linkflags.append(san_flag)
else:
    fp_cxxflags += ["-O3", "-DNDEBUG"]
    if use_portable:
        fp_linkflags += ["-static-libstdc++", "-static-libgcc"]

firstparty_env = Environment(
    ENV=os.environ,
    CC="clang",
    CXX="clang++",
    CXXFLAGS=fp_cxxflags,
    LINKFLAGS=fp_linkflags,
    CPPPATH=[
        Dir("#libs"),
        Dir("#core"),
    ],
    LIBS=["pthread"],
)

thorvg_lib, thorvg_inc, doctest_inc = SConscript(
    "thirdparty/SConscript",
    variant_dir=f"{build_dir}/thirdparty",
    duplicate=0,
    exports="thirdparty_env",
)

common_lib, toon_lib, expr_lib, fonts_lib, pkg_lib = SConscript(
    "libs/SConscript",
    variant_dir=f"{build_dir}/libs",
    duplicate=0,
    exports=["firstparty_env", "project_version"],
)

core_lib = SConscript(
    "core/SConscript",
    variant_dir=f"{build_dir}/core",
    duplicate=0,
    exports=["firstparty_env", "thorvg_inc"],
)

cli_bin, cli_lib = SConscript(
    "cli/SConscript",
    variant_dir=f"{build_dir}/cli",
    duplicate=0,
    exports=[
        "firstparty_env",
        "core_lib",
        "expr_lib",
        "fonts_lib",
        "pkg_lib",
        "toon_lib",
        "common_lib",
        "thorvg_lib",
        "build_dir",
    ],
)

test_bin = SConscript(
    "tests/SConscript",
    variant_dir=f"{build_dir}/tests",
    duplicate=0,
    exports=[
        "firstparty_env",
        "cli_lib",
        "core_lib",
        "expr_lib",
        "fonts_lib",
        "pkg_lib",
        "toon_lib",
        "common_lib",
        "thorvg_lib",
        "doctest_inc",
        "build_dir",
    ],
)

Default(cli_bin)

run_tests = firstparty_env.Command(
    f"{build_dir}/run_tests.stamp",
    test_bin,
    Action("${SOURCE.abspath}"),
)
AlwaysBuild(run_tests)
Alias("test", run_tests)
