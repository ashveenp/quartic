#!/bin/bash
# Pirogue and Quartic: install everything needed to build, test and publish on a fresh machine.
# Paste this into the cloud environment's setup script. Safe to run twice: it skips what is already installed.
#
# Needs these hosts in the environment's allowed domains (besides GitHub and the package registries):
#   pkgman.jieliapp.com, jl-update.oss-cn-shenzhen.aliyuncs.com (JieLi's toolchain), gitee.com (the AC79 SDK files)
set -u

EMSDK_VERSION="6.0.10"
SDK_BRANCH="AC79NN_SDK_V1.2.1_2023-12-13"

retry() {   # retry 5 times: these hosts drop connections
    local n
    for n in 1 2 3 4 5; do
        "$@" && return 0
        echo "cloud_setup: attempt $n failed: $*" >&2
        sleep 5
    done
    return 1
}

# the repositories: every checkout in the directory that holds them, or the current directory
for d in pirogue quartic ./ ..; do
    [ -f "$d/scripts/cloud_setup.sh" ] || continue
    (cd "$d" && retry git submodule update --init --recursive) || echo "cloud_setup: submodules not fetched in $d" >&2
done

# 1. JieLi's compiler toolchain, into ~/.jieli
if [ ! -e "$HOME/.jieli/toolchain" ]; then
    mkdir -p "$HOME/.jieli"
    retry sh -c 'curl -fL --retry 3 https://pkgman.jieliapp.com/s/linux-toolchain | tar -xJ -C "$HOME/.jieli"' || echo "cloud_setup: toolchain FAILED" >&2
    TC="$(ls -d "$HOME"/.jieli/jieli-linux-toolchains-* 2>/dev/null | sort | tail -1)"
    [ -n "$TC" ] && ln -sfn "$(basename "$TC")" "$HOME/.jieli/toolchain"
fi

# 2. the three AC79 SDK files (cpu/wl82/tools), from Gitee
if [ ! -d "$HOME/fw-AC79_AIoT_SDK/cpu/wl82/tools" ]; then
    rm -rf "$HOME/fw-AC79_AIoT_SDK"
    retry git clone --depth 1 --filter=blob:none --sparse --branch "$SDK_BRANCH" \
        https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK.git "$HOME/fw-AC79_AIoT_SDK" \
        && retry git -C "$HOME/fw-AC79_AIoT_SDK" sparse-checkout set cpu/wl82/tools \
        || echo "cloud_setup: SDK FAILED" >&2
fi

# 3. Python 3 with Pillow (fonts)
python3 -c "import PIL" 2>/dev/null || retry python3 -m pip install --quiet Pillow || echo "cloud_setup: Pillow FAILED" >&2

# 4. Emscripten (emsdk), for the browser emulator
if [ ! -x "$HOME/emsdk/emsdk" ]; then
    retry git clone --depth 1 https://github.com/emscripten-core/emsdk.git "$HOME/emsdk" || echo "cloud_setup: emsdk clone FAILED" >&2
fi
if [ -x "$HOME/emsdk/emsdk" ]; then
    (cd "$HOME/emsdk" \
        && { [ -x upstream/emscripten/emcc ] || retry ./emsdk install "$EMSDK_VERSION"; } \
        && ./emsdk activate "$EMSDK_VERSION" >/dev/null) || echo "cloud_setup: emsdk install FAILED" >&2
fi

# 5. environment for every later shell
ENVFILE="$HOME/.pirogue_env"
cat > "$ENVFILE" <<EOF
export JIELI_TOOLCHAIN="\$HOME/.jieli/toolchain"
export AC79_SDK="\$HOME/fw-AC79_AIoT_SDK"
[ -f "\$HOME/emsdk/emsdk_env.sh" ] && . "\$HOME/emsdk/emsdk_env.sh" >/dev/null 2>&1
EOF
cp "$ENVFILE" "$HOME/.quartic_env"     # Quartic's CLAUDE.md names this file; the contents are the same
grep -q pirogue_env "$HOME/.bashrc" 2>/dev/null || echo '. "$HOME/.pirogue_env"' >> "$HOME/.bashrc"

echo "cloud_setup: done"
