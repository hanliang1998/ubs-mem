#!/usr/bin/env bash
# Generate compile_commands.json so VS Code Ctrl+click can follow ubs-mem includes.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${ROOT}/cmake-build"
OUT="${ROOT}/compile_commands.json"

write_fallback_compile_commands() {
    python3 - "${ROOT}" "${OUT}" <<'PY'
import json
import os
import sys

root, out = sys.argv[1], sys.argv[2]
include_dirs = [
    "src",
    "src/include",
    "src/include/communication",
    "src/include/communication/ipc",
    "src/include/communication/rpc",
    "src/include/service",
    "src/include/utils",
    "src/app_lib",
    "src/app_lib/include",
    "src/app_lib/common",
    "src/app_lib/mxm_lease_lib",
    "src/app_lib/mxm_lease_lib/borrow_app_meta_mgr",
    "src/app_lib/mxm_lease_lib/ipc_message_sender",
    "src/app_lib/mxm_shm_lib",
    "src/app_lib/mxm_shm_lib/ipc_message_sender",
    "src/app_lib/mxm_shm_lib/shm_meta_data_mgr",
    "src/common",
    "src/common/hdagger",
    "src/common/hdagger/crc",
    "src/common/hdagger/lock",
    "src/common/hdagger/referable",
    "src/common/hdagger/strings",
    "src/common/hdagger/time",
    "src/communication",
    "src/communication/adapter",
    "src/communication/ipc",
    "src/communication/ipc/client",
    "src/communication/ipc/server",
    "src/communication/rpc",
    "src/communication/rpc/server",
    "src/dlock_utils",
    "src/logger",
    "src/mxm_lease",
    "src/mxm_message",
    "src/mxm_shm",
    "src/process",
    "src/process/common",
    "src/process/common/util",
    "src/process/daemon",
    "src/process/monitor",
    "src/ptracer/include",
    "src/ptracer/tracers",
    "src/security",
    "src/security/certify",
    "src/security/cryptor",
    "src/store",
    "src/ulog",
    "src/under_api",
    "src/under_api/openssl",
    "src/under_api/sys",
    "src/under_api/ubse",
    "src/zen_discovery",
    "3rdparty/dlock",
    "3rdparty/obmm_ub",
    "3rdparty/obmm_ub/linux",
    "3rdparty/ubse/include",
    "3rdparty/spdlog/include",
    "example",
    "test",
    "test/hcom_stub/include",
    "test/mxm-unit-tests",
    "test/mxm-unit-tests/under_api",
    "test/mxm-unit-tests/rack_com_stub",
    "test/tools",
    "test/tools/benchmarks",
]
system_includes = ["/usr/include", "/usr/include/hcom", "/usr/include/hcom/capi"]
defines = [
    "-DUBSE_SDK",
    "-DENABLE_PTRACER",
    "-D_GNU_SOURCE",
    "-D__DPAX_LINUX_USR__",
    '-DARCH_LIB_DIR="/usr/lib64"',
    '-DSYS_LIB_DIR="/usr/lib64"',
]
include_flags = [f"-I{os.path.join(root, d)}" for d in include_dirs]
include_flags.extend(f"-I{d}" for d in system_includes)

scan_roots = [
    os.path.join(root, "src"),
    os.path.join(root, "example"),
    os.path.join(root, "test", "tools"),
]
cmds = []
for scan_root in scan_roots:
    if not os.path.isdir(scan_root):
        continue
    for dirpath, _, filenames in os.walk(scan_root):
        for name in filenames:
            if not name.endswith((".c", ".cc", ".cpp", ".cxx")):
                continue
            src = os.path.join(dirpath, name)
            if name.endswith(".c"):
                compiler = "/usr/bin/gcc"
                std = "-std=gnu11"
            else:
                compiler = "/usr/bin/g++"
                std = "-std=c++17"
            command = " ".join([compiler, std, *defines, *include_flags, "-c", src])
            cmds.append({"directory": root, "command": command, "file": src})

if not cmds:
    sys.exit(2)
with open(out, "w", encoding="utf-8") as f:
    json.dump(cmds, f, indent=2)
    f.write("\n")
print(f"Wrote fallback {out} with {len(cmds)} translation units")
PY
}

link_compile_commands() {
    local src="$1"
    ln -sfn "${src}" "${OUT}"
    echo "Wrote ${OUT} -> ${src}"
}

status=0
if command -v cmake >/dev/null 2>&1; then
    mkdir -p "${BUILD}"
    set +e
    cmake -S "${ROOT}" -B "${BUILD}" \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
        -DCMAKE_BUILD_TYPE=Debug \
        -DBUILD_TEST=OFF \
        -DENABLE_PTRACER=ON \
        -DUBSE_SDK=ON
    status=$?
    set -e
    if [[ -f "${BUILD}/compile_commands.json" ]]; then
        link_compile_commands "${BUILD}/compile_commands.json"
        echo "In VS Code: Ctrl+Shift+P -> Developer: Reload Window"
        echo "then Ctrl+Shift+P -> C/C++: Reset IntelliSense Database"
        exit "${status}"
    fi
else
    echo "cmake is not installed; generating a fallback compile_commands.json." >&2
    status=1
fi

for existing in \
    "${ROOT}/build/debug/compile_commands.json" \
    "${ROOT}/build/release/compile_commands.json" \
    "${ROOT}/build/relwithdebinfo/compile_commands.json"
do
    if [[ -f "${existing}" ]]; then
        echo "cmake configure did not write ${BUILD}/compile_commands.json; reusing ${existing}." >&2
        link_compile_commands "${existing}"
        echo "In VS Code: Ctrl+Shift+P -> Developer: Reload Window"
        echo "then Ctrl+Shift+P -> C/C++: Reset IntelliSense Database"
        exit 0
    fi
done

echo "cmake did not write ${BUILD}/compile_commands.json (exit ${status})." >&2
echo "Generating a fallback compilation database from in-tree sources." >&2
write_fallback_compile_commands
echo "VS Code can still jump inside this tree via .vscode include paths."
echo "Install build deps from README.md (gcc, cmake, numactl-devel, systemd-devel,"
echo "libboundscheck, ubs-comm-devel) and retry for a cmake-accurate database."
echo "In VS Code: Ctrl+Shift+P -> Developer: Reload Window"
echo "then Ctrl+Shift+P -> C/C++: Reset IntelliSense Database"
exit 0
