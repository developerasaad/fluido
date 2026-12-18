# Makes the MSVC toolchain (cl.exe, the Windows SDK and its ICU) visible to
# bash on a Windows runner, following the mandate that one Bash pipeline runs
# on all platforms. Sourced by the CI steps; safe to source from any cwd.

VSWHERE="/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe"
if [[ ! -f "$VSWHERE" ]]; then
    echo "msvc-env.sh: vswhere not found; is this a Visual Studio machine?" >&2
    return 1 2>/dev/null || exit 1
fi

VSPATH=$("$VSWHERE" -latest -products '*' \
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
    -property installationPath | tr -d '\r')
DEVCMD="$VSPATH/Common7/Tools/VsDevCmd.bat"
if [[ ! -f "$DEVCMD" ]]; then
    echo "msvc-env.sh: VsDevCmd.bat not found under $VSPATH" >&2
    return 1 2>/dev/null || exit 1
fi

# Run VsDevCmd through a temporary batch file: calling it inline through
# `cmd /c` mangles the quoted path with spaces under MSYS.
TMPDIR_M=$(mktemp -d)
BAT="$TMPDIR_M/msvc-env.bat"
cat > "$BAT" <<EOF
@call "$(cygpath -w "$DEVCMD")" -arch=amd64 -host_arch=amd64 -no_logo >nul
@if errorlevel 1 exit /b 1
@set
EOF
cmd //c "$(cygpath -w "$BAT")" | tr -d '\r' > "$TMPDIR_M/env.txt"
rm -f "$BAT"
grep -q '^PATH=' "$TMPDIR_M/env.txt" || {
    echo "msvc-env.sh: VsDevCmd.bat failed" >&2
    rm -rf "$TMPDIR_M"
    return 1 2>/dev/null || exit 1
}

while IFS='=' read -r key value; do
    case "$key" in
        PATH)
            # Windows PATH list, native separators, to a bash PATH.
            NEWPATH=""
            IFS=';' read -ra PARTS <<< "$value"
            for p in "${PARTS[@]}"; do
                [[ -z "$p" ]] && continue
                case "$p" in
                    [A-Za-z]:\\* | [A-Za-z]:/*) NEWPATH="${NEWPATH:+$NEWPATH:}$(cygpath -u "$p")" ;;
                esac
            done
            export PATH="/usr/bin:$NEWPATH"
            ;;
        INCLUDE | LIB | LIBPATH | Platform | WindowsSdkDir | VCINSTALLDIR | VCToolsInstallDir | \
        ExtensionSdkDir | UniversalCRTSdkDir | VSCMD_ARG_TGT_ARCH | ExternalIncludePath)
            export "$key=$value"
            ;;
    esac
done < "$TMPDIR_M/env.txt"
rm -rf "$TMPDIR_M"

command -v cl >/dev/null 2>&1 || {
    echo "msvc-env.sh: cl.exe still not on PATH" >&2
    return 1 2>/dev/null || exit 1
}
echo "MSVC environment ready ($(cl 2>&1 | head -1))"
