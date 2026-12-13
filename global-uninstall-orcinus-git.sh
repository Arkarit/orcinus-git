#!/usr/bin/env bash

# SPDX-FileCopyrightText: 2026 Orcinus contributors
# SPDX-License-Identifier: GPL-2.0-or-later

# Removes the Git plugin that global-install-orcinus-git.sh installed under /usr.
#
# Removes the files listed in ../build-orcinus-git-system/install_manifest.txt. Without the
# manifest (e.g. the build directory was deleted) it removes the plugin module from the Orcinus
# plugin folder under /usr. Files that belong to a package are never removed.

set -euo pipefail

script_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
build_dir="$(cd -- "${script_dir}/.." && pwd -P)/build-orcinus-git-system"
manifest="${build_dir}/install_manifest.txt"
prefix=/usr
plugin_dir="${prefix}/lib/x86_64-linux-gnu/qt6/plugins/orcinus/plugins"

files=()
if [[ -f "${manifest}" ]]; then
    mapfile -t files < "${manifest}"
else
    echo "Note: ${manifest} is missing, looking in ${plugin_dir}." >&2
    files=("${plugin_dir}/orcinus_git.so")
fi

to_remove=()
for file in "${files[@]}"; do
    [[ -z "${file}" ]] && continue
    if [[ "${file}" != "${prefix}/"* ]]; then
        echo "Skipping ${file}: not under ${prefix}." >&2
    elif [[ ! -e "${file}" && ! -L "${file}" ]]; then
        echo "Already gone: ${file}"
    elif dpkg -S "${file}" > /dev/null 2>&1; then
        echo "Skipping ${file}: it belongs to package $(dpkg -S "${file}" 2>/dev/null | cut -d: -f1)." >&2
    else
        to_remove+=("${file}")
    fi
done

if [[ ${#to_remove[@]} -eq 0 ]]; then
    echo "==> Nothing to remove."
    exit 0
fi

echo "==> Removing (sudo)"
sudo rm -v -- "${to_remove[@]}"

# The plugin folder only if nothing else is left in it.
if [[ -d "${plugin_dir}" ]]; then
    sudo rmdir --ignore-fail-on-non-empty -- "${plugin_dir}"
fi

if [[ -f "${manifest}" ]]; then
    rm -f -- "${manifest}"
fi

if pgrep -x orcinus > /dev/null; then
    echo "Note: Orcinus is running. Restart it to unload the plugin." >&2
fi
echo "==> Done."
