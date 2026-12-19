#!/usr/bin/env bash

# SPDX-FileCopyrightText: 2026 Orcinus contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Installs the Git plugin system-wide under /usr, for the Orcinus installed there, from its own
# build directory ../build-orcinus-git-system.
#
# A developer helper for the maintainer's setup, not an installer for users: it assumes
# Debian/Ubuntu (dpkg for the collision check) on x86_64 and the build directories next to the
# checkout. Distributions use their own packages instead.
#
# The Orcinus under /usr is usually built without the plugin SDK (no headers, no CMake package),
# so the SDK comes from another prefix: ORCINUS_SDK_PREFIX, by default ../install-whale. Its plugin
# API version must be the one of the installed Orcinus: while the API is a preview (0.N), Orcinus
# loads only plugins built for exactly its version. After an API change, update the SDK prefix and
# Orcinus first, then run this script again.
#
# Steps: configure (only the first time), build, check the API version against the installed
# Orcinus, stage into a temporary DESTDIR, check for collisions and absolute RUNPATHs, then install
# with sudo.
#
# With --stage DIR ORCINUS_ROOT it stops after the checks and leaves the files in DIR (an empty
# folder); nothing is installed. The API version is then compared with the Orcinus staged in
# ORCINUS_ROOT. global-install-all.sh of Orcinus uses that.
#
# Uninstall: ./global-uninstall-orcinus-git.sh

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
parent_dir="$(cd -- "${script_dir}/.." && pwd -P)"
build_dir="${parent_dir}/build-orcinus-git-system"
sdk_prefix="${ORCINUS_SDK_PREFIX:-${parent_dir}/install-whale}"
prefix=/usr
arch_libdir="lib/x86_64-linux-gnu"

stage_only=0
orcinus_root=""
if [[ "${1:-}" == --stage && -d "${2:-}" && -d "${3:-}" ]]; then
    stage_only=1
    stage_dir="$(cd -- "$2" && pwd -P)"
    orcinus_root="$(cd -- "$3" && pwd -P)"
    orcinus_root="${orcinus_root%/}" # empty for the system itself
elif [[ $# -gt 0 ]]; then
    echo "Usage: $0 [--stage DIR ORCINUS_ROOT]" >&2
    exit 2
else
    stage_dir="$(mktemp -d)"
    trap 'rm -rf "${stage_dir}"' EXIT
fi

# The plugin API version of the SDK, e.g. "0.2".
sdk_version_file="${sdk_prefix}/${arch_libdir}/cmake/OrcinusPlugins/OrcinusPluginsConfigVersion.cmake"
if [[ ! -f "${sdk_version_file}" ]]; then
    echo "Error: no Orcinus plugin SDK in ${sdk_prefix} (set ORCINUS_SDK_PREFIX)." >&2
    echo "       Install Orcinus there with -DWHALE_INSTALL_PLUGIN_SDK=ON." >&2
    exit 1
fi
sdk_version="$(sed -n 's/^set(PACKAGE_VERSION "\([0-9.]*\)")$/\1/p' "${sdk_version_file}" | head -n 1)"

# The plugin API version of the installed Orcinus, from the real file name of its library
# (liborcinusplugins.so.0 -> liborcinusplugins.so.0.2.0).
system_library="${orcinus_root}${prefix}/${arch_libdir}/orcinus/liborcinusplugins.so.0"
if [[ ! -e "${system_library}" ]]; then
    echo "Error: ${system_library} is missing. Is Orcinus installed under ${prefix}?" >&2
    exit 1
fi
system_version="$(basename "$(readlink -f "${system_library}")")"
system_version="${system_version#liborcinusplugins.so.}"
system_version="$(cut -d. -f1-2 <<< "${system_version}")"
if [[ "${sdk_version}" != "${system_version}" ]]; then
    echo "Error: the SDK in ${sdk_prefix} has plugin API ${sdk_version}," >&2
    echo "       the Orcinus under ${prefix} has ${system_version}. Orcinus would not load the plugin." >&2
    exit 1
fi
echo "==> Plugin API ${sdk_version} (SDK and installed Orcinus)"

if [[ ! -f "${build_dir}/CMakeCache.txt" ]]; then
    echo "==> Configuring ${build_dir}"
    # No install RPATH: it would point into the SDK prefix. Orcinus has loaded the libraries the
    # plugin needs (liborcinusplugins, libdolphinvcs) before it loads the plugin.
    cmake -S "${script_dir}" -B "${build_dir}" -G Ninja \
        -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_INSTALL_PREFIX="${prefix}" \
        -DCMAKE_PREFIX_PATH="${sdk_prefix}" \
        -DCMAKE_SKIP_INSTALL_RPATH=ON \
        -DBUILD_TESTING=OFF
fi

configured_prefix="$(sed -n 's/^CMAKE_INSTALL_PREFIX:PATH=//p' "${build_dir}/CMakeCache.txt")"
if [[ "${configured_prefix}" != "${prefix}" ]]; then
    echo "Error: ${build_dir} is configured for prefix '${configured_prefix}', expected '${prefix}'." >&2
    exit 1
fi

echo "==> Building"
cmake --build "${build_dir}"

previous_manifest="${build_dir}/install_manifest.txt"
previous_files=""
if [[ -f "${previous_manifest}" ]]; then
    previous_files="$(cat "${previous_manifest}")"
fi

echo "==> Staging the installation"
DESTDIR="${stage_dir}" cmake --install "${build_dir}" > /dev/null

# Files the previous installation of the plugin put there may be replaced, and so may files of an
# earlier install whose manifest got lost (every path contains "orcinus"). Nothing may belong to
# a package.
collisions=0
while IFS= read -r file; do
    file="${file#.}"
    if [[ -e "${file}" || -L "${file}" ]] && ! grep -qxF "${file}" <<< "${previous_files}" \
        && [[ "${file,,}" != *orcinus* ]]; then
        echo "Collision: ${file} already exists and was not installed by orcinus-git" >&2
        collisions=1
    fi
done < <(cd "${stage_dir}" && find . ! -type d)
# All files in one call, each one takes a moment. dpkg prints only those that belong to a package.
owned="$(cd "${stage_dir}" && find . ! -type d -printf '/%P\0' | xargs -0 -r dpkg -S 2> /dev/null || true)"
if [[ -n "${owned}" ]]; then
    echo "Collision: these files belong to packages (package: file):" >&2
    echo "${owned}" >&2
    collisions=1
fi

# No absolute RUNPATH into a development prefix.
while IFS= read -r file; do
    runpath="$(readelf -d "${file}" 2>/dev/null | sed -n 's/.*R\(UN\)\{0,1\}PATH.*\[\(.*\)\]/\2/p')"
    [[ -z "${runpath}" ]] && continue
    IFS=: read -ra entries <<< "${runpath}"
    for entry in "${entries[@]}"; do
        if [[ "${entry}" != '$ORIGIN'* ]]; then
            echo "Check: ${file#"${stage_dir}"} has the absolute RUNPATH entry ${entry}." >&2
            collisions=1
        fi
    done
done < <(find "${stage_dir}" -type f -name '*.so*')

if [[ ${collisions} -ne 0 ]]; then
    echo "Aborting, nothing was installed." >&2
    exit 1
fi
echo "    $(cd "${stage_dir}" && find . ! -type d | wc -l) file(s), no collisions"

if [[ ${stage_only} -eq 1 ]]; then
    # The manifest tells what is installed; staging has overwritten it.
    if [[ -n "${previous_files}" ]]; then
        printf '%s\n' "${previous_files}" > "${previous_manifest}"
    else
        rm -f -- "${previous_manifest}"
    fi
    exit 0
fi

echo "==> Installing to ${prefix} (sudo)"
sudo cmake --install "${build_dir}"
sudo chown "$(id -un):$(id -gn)" "${build_dir}/install_manifest.txt"

if pgrep -x orcinus > /dev/null; then
    echo "Note: Orcinus is running. Restart it to load the plugin." >&2
fi
echo "==> Done. The plugin is enabled by default; Configure Orcinus → Plugins turns it off."
