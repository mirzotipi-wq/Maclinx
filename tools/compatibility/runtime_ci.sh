#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Current-source core runtime lane. All mutable state belongs to this CI run.
# Usage: runtime_ci.sh prepare|configure|build|install|identity|probe|cleanup
set -euo pipefail

case "${1:-}" in
    prepare|configure|build|install|identity|probe|cleanup) phase=$1 ;;
    -h|--help)
        printf '%s\n' 'Usage: runtime_ci.sh prepare|configure|build|install|identity|probe|cleanup' \
            'Requires a non-root GitHub Actions runner and its RUNNER_TEMP, GITHUB_RUN_ID and GITHUB_RUN_ATTEMPT.'
        exit 0 ;;
    *) printf '%s\n' 'Unknown or missing runtime CI phase.' >&2; exit 2 ;;
esac

fail() { printf '%s\n' "$*" >&2; exit 1; }
[[ $(id -u) -ne 0 ]] || fail 'Run the lane as the runner user; only install and owned cleanup use sudo.'
[[ ${GITHUB_RUN_ID:-} =~ ^[0-9]+$ && ${GITHUB_RUN_ATTEMPT:-} =~ ^[0-9]+$ ]] || \
    fail 'Numeric GITHUB_RUN_ID and GITHUB_RUN_ATTEMPT are required.'
[[ -n ${RUNNER_TEMP:-} && -d $RUNNER_TEMP && ! -L $RUNNER_TEMP ]] || fail 'RUNNER_TEMP must be a real directory.'
runner_temp=$(realpath -e -- "$RUNNER_TEMP")
repo=$(git -C "$(dirname -- "$0")" rev-parse --show-toplevel)
repo=$(realpath -e -- "$repo")
work="$runner_temp/maclinx-runtime-$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT"
build="$work/build"
evidence="$work/evidence"
install="/opt/maclinx-runtime-$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT"
export DPREFIX="$work/prefix"
owner="$GITHUB_RUN_ID:$GITHUB_RUN_ATTEMPT:$(id -u):$work"
launcher="$install/bin/darling"
identity="$evidence/identity.json"
case "$work/" in "$repo/"*) fail 'Build, prefix and evidence must be outside the source checkout.' ;; esac
# Inherited loader or profile settings must not select another runtime/prefix.
unset DARLING_PROFILE DARLING_ROOT DARLING_LIBEXEC_PATH DARLING_RUN_MODE
unset DARLING_ROOTLESS DARLING_NONROOT DARLING_NOOVERLAYFS
unset DARLING_NONROOT DARLING_ROOTLESS DARLING_NOOVERLAYFS
unset DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH DYLD_INSERT_LIBRARIES
unset DYLD_FALLBACK_LIBRARY_PATH DYLD_FALLBACK_FRAMEWORK_PATH
unset LD_LIBRARY_PATH LD_PRELOAD DESTDIR
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS

check_owner() {
    [[ -d $work && ! -L $work && -O $work && -f $work/owner ]] || fail 'No owned CI workspace.'
    [[ $(cat "$work/owner") == "$owner" ]] || fail 'CI workspace ownership marker differs.'
}

# Commands finish before their captured output is read; guest output is never piped.
run_logged() {
    local name=$1 result=0
    shift
    printf 'Running %s\n' "$name"
    printf '%q ' "$@" > "$evidence/$name.command"
    printf '\n' >> "$evidence/$name.command"
    "$@" </dev/null > "$evidence/$name.log" 2>&1 || result=$?
    printf '%s\t%d\n' "$name" "$result" >> "$evidence/stages.tsv"
    if (( result != 0 )); then
        cat "$evidence/$name.log"
    fi
    return "$result"
}

# setupPrefix creates both trees; shellspawn writes to /var/log. Preserve each
# separately before shutdown or another probe can change the failed run's logs.
capture_guest_logs() {
    local destination=$1 relative path component safe result=0
    check_owner
    [[ ! -L $DPREFIX && ( ! -e $DPREFIX || -d $DPREFIX ) ]] || {
        printf '%s\n' 'Refusing log capture from an invalid guest prefix.' >&2
        return 1
    }
    for relative in private/var/log var/log; do
        path=$DPREFIX
        safe=1
        for component in ${relative//\// }; do
            path="$path/$component"
            if [[ -L $path || ( -e $path && ! -d $path ) ]]; then
                printf 'Refusing log capture through %s\n' "$path" >&2
                safe=0
                result=1
                break
            fi
        done
        if (( safe )) && [[ -d $path ]]; then
            # cp -a preserves internal symlinks without following them.
            cp -a -- "$path" "$destination/guest-logs-${relative//\//-}" || result=1
        fi
    done
    return "$result"
}

stop_owned_instance() {
    local log=$1 result=0
    [[ -f $work/guest-attempted && -x $launcher ]] || return 0
    timeout -s KILL 45 "$launcher" shutdown </dev/null > "$log" 2>&1 || result=$?
    if (( result == 0 )); then
        return 0
    fi
    # shutdown returns 1 for an already stopped prefix. Other errors/timeouts
    # are failures and leave this run's files in place for diagnosis.
    if (( result == 1 )) && [[ $(cat "$log") == 'Darling container is not running' ]]; then
        return 0
    fi
    cat "$log" >&2
    return "$result"
}

if [[ $phase == prepare ]]; then
    [[ ! -e $work && ! -L $work && ! -e $install && ! -L $install ]] || fail 'Refusing to reuse an existing build or installation.'
    mkdir -m 700 -- "$work"
    printf '%s\n' "$owner" > "$work/owner"
    mkdir -- "$evidence" "$DPREFIX"
    printf '%s\n' 'core x86_64: Mach IPC, dispatch, Objective-C runtime, CoreFoundation' > "$evidence/scope.txt"
    printf '%s\n' 'Foundation-dependent runtime-objc, GUI and audio probes are outside this core milestone.' >> "$evidence/scope.txt"
    git -C "$repo" rev-parse HEAD > "$evidence/commit.txt"
    uname -a > "$evidence/host.txt"
    exit 0
fi
check_owner

case "$phase" in
    configure)
        # SDK verification traverses headers from components outside core, so
        # the workflow initializes all pinned submodules before configuring.
        git -C "$repo" submodule status --recursive > "$evidence/submodules.txt"
        run_logged compiler clang-18 --version
        run_logged cmake-version cmake --version
        run_logged configure cmake -S "$repo" -B "$build" -G Ninja \
            -DCMAKE_BUILD_TYPE=RelWithDebInfo \
            -DCMAKE_INSTALL_PREFIX="$install" \
            -DCMAKE_C_COMPILER=clang-18 -DCMAKE_CXX_COMPILER=clang++-18 \
            -DDARLING_ARCHS=x86_64 -DCOMPONENTS=core \
            -DDARLING_BUILD_MACHO=ON -DADHOC_CODESIGN=ON \
            -DENABLE_METAL=OFF -DENABLE_PIPEWIRE=OFF \
            -DSWIFT_TOOLCHAIN=OFF -DCOMPILE_PY2_BYTECODE=OFF
        ;;
    build)
        # A bounded build leaves time for evidence collection on a cold runner.
        # The normal linker checks and current pinned source graph remain intact.
        run_logged build timeout -s TERM -k 30s 240m \
            cmake --build "$build" --parallel 2
        ;;
    install)
        [[ ! -e $install && ! -L $install ]] || fail 'Refusing to overwrite any installation.'
        sudo -n mkdir -m 755 -- "$install"
        printf '%s\n' "$owner" | sudo -n tee "$install/.maclinx-ci-owner" >/dev/null
        # Install normally so the launcher receives its intended owner/mode.
        # CMake's shutdown hook can only see this new, unique installation.
        run_logged install sudo -n cmake --install "$build"
        ;;
    identity)
        run_logged identity-create python3 "$repo/tools/compatibility/runtime_identity.py" create \
            --repo-root "$repo" --install-prefix "$install" --build-dir "$build" --output "$identity"
        run_logged identity-verify python3 "$repo/tools/compatibility/runtime_identity.py" verify \
            --repo-root "$repo" --identity "$identity" \
            --guest-root "$install/libexec/darling" --launcher "$launcher"
        ;;
    probe)
        result=0
        # These four original probes need only core. Foundation's runtime-objc
        # probe remains a separate, stronger framework milestone.
        for probe in runtime-mach runtime-dispatch runtime-objc-core corefoundation; do
            mkdir -- "$evidence/$probe"
            touch "$work/guest-attempted"
            probe_result=0
            python3 "$repo/tools/compatibility/guest.py" \
                --probe "$probe" --build-dir "$evidence/$probe" \
                --clang clang-18 \
                --linker "$install/libexec/darling/Library/Developer/DarlingCLT/usr/bin/ld" \
                --signer "$build/src/buildtools/adhoc-sign" \
                --signature-checker "$build/src/adhoc-sign-tests/adhoc-sign-check" \
                --guest-root "$install/libexec/darling" --launcher "$launcher" \
                --runtime-identity "$identity" --launcher-mode exec --run \
                </dev/null > "$evidence/$probe/runner-report.json" 2> "$evidence/$probe/runner-stderr.log" || probe_result=$?
            printf '%s\t%d\n' "$probe" "$probe_result" >> "$evidence/stages.tsv"
            # Failed and blocked probes both fail the job. Finish collecting
            # the other probes' independent evidence before returning failure.
            if (( probe_result != 0 )); then
                result=1
                cat "$evidence/$probe/runner-report.json" "$evidence/$probe/runner-stderr.log"
            fi
            capture_result=0
            capture_guest_logs "$evidence/$probe" || capture_result=$?
            if (( capture_result != 0 )); then result=1; fi
            if ! stop_owned_instance "$evidence/$probe/shutdown.log"; then
                result=1
                break
            fi
            if (( capture_result != 0 )); then break; fi
        done
        exit "$result"
        ;;
    cleanup)
        # Copy build metadata even after configure/build/install failure.
        for metadata in CMakeCache.txt install_manifest.txt; do
            if [[ -f $build/$metadata ]]; then cp -- "$build/$metadata" "$evidence/$metadata"; fi
        done
        if [[ -d $build/CMakeFiles ]]; then
            for metadata in CMakeConfigureLog.yaml CMakeOutput.log CMakeError.log; do
                if [[ -f $build/CMakeFiles/$metadata ]]; then
                    cp -- "$build/CMakeFiles/$metadata" "$evidence/$metadata"
                fi
            done
        fi
        capture_guest_logs "$evidence" || fail 'Guest log capture failed; retaining its installation and prefix.'
        stop_owned_instance "$evidence/cleanup-shutdown.log" || fail 'Owned runtime did not shut down; retaining its installation and prefix.'
        if [[ -e $install || -L $install ]]; then
            [[ ! -L $install && -f $install/.maclinx-ci-owner ]] || fail 'Refusing cleanup of an unmarked installation.'
            [[ $(cat "$install/.maclinx-ci-owner") == "$owner" ]] || fail 'Installation ownership marker differs.'
            sudo -n rm -rf --one-file-system -- "$install"
        fi
        [[ ! -L $DPREFIX ]] || fail 'Refusing cleanup of a symlinked guest prefix.'
        sudo -n rm -rf --one-file-system -- "$DPREFIX"
        ;;
esac
