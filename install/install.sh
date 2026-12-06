#!/bin/sh
# NETHER installer for macOS and Linux (x86_64, arm64).
#
#   curl -fsSL https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.sh | sh
#
# Options (when piped: `| sh -s -- <options>`):
#   --version X.Y.Z    install that release instead of the latest (or env NETHER_VERSION)
#   --from <zip>       install a NETHER-<version>-<platform>.zip you already have (no download)
#   --no-modify-path   leave shell startup files alone
#   --force            reinstall even when that version is already installed
#   --uninstall        remove NETHER and the PATH line it added
#
# Layout (NETHER_HOME, default ~/.nether):
#   versions/<version>/   the runtime: nether, nether_player, docs, examples
#   current -> versions/<version>
#   bin/nether              runs current/nether; bin/ is what goes on PATH
#
# Downloads are checked against the release's SHA256SUMS. `nether update` runs the
# latest copy of this script again. Files fetched with curl carry no macOS
# quarantine flag, so Gatekeeper doesn't block the unnotarized binaries.

set -eu

REPO="${NETHER_REPO:-Netherbound-Studios/NETHER-ENGINE}"
RELEASES="${NETHER_RELEASES_URL:-https://github.com/$REPO/releases}"  # overridable for testing/mirrors
NETHER_HOME="${NETHER_HOME:-$HOME/.nether}"
MARK="# added by the NETHER installer"

say() { printf '%s\n' "$*"; }
die() { printf 'nether install: error: %s\n' "$*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "this needs '$1', which isn't installed"; }

version="${NETHER_VERSION:-}"
version="${version#v}"
from=""
modify_path=1
uninstall=0
force=0
while [ $# -gt 0 ]; do
    case "$1" in
        --version) [ $# -ge 2 ] || die "--version needs a value"; version="${2#v}"; shift 2 ;;
        --from) [ $# -ge 2 ] || die "--from needs a zip file"; from="$2"; shift 2 ;;
        --no-modify-path) modify_path=0; shift ;;
        --uninstall) uninstall=1; shift ;;
        --force) force=1; shift ;;
        -h|--help) sed -n '2,20p' "$0" 2>/dev/null | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option '$1' (see --help)" ;;
    esac
done

case "$(uname -s)" in
    Darwin) platform=macos ;;
    Linux)
        case "$(uname -m)" in
            x86_64|amd64) platform=linux-x64 ;;
            aarch64|arm64) platform=linux-arm64 ;;
            *) die "no NETHER build for $(uname -m) Linux yet (x86_64 and arm64 only)" ;;
        esac
        ;;
    *) die "unsupported system '$(uname -s)'; on Windows use install.ps1" ;;
esac

# Shell startup files that get the PATH line: the user's shell's, plus ~/.profile
# for login shells that read nothing else.
rc_files() {
    case "$(basename "${SHELL:-sh}")" in
        zsh) printf '%s\n' "${ZDOTDIR:-$HOME}/.zshrc" ;;
        bash)
            printf '%s\n' "$HOME/.bashrc"
            if [ "$platform" = macos ]; then printf '%s\n' "$HOME/.bash_profile"; fi
            ;;
        fish) printf '%s\n' "$HOME/.config/fish/conf.d/nether.fish" ;;
        *) printf '%s\n' "$HOME/.profile" ;;
    esac
}

remove_path_lines() {
    rc_files | while IFS= read -r rc; do
        [ -f "$rc" ] && grep -qF "$MARK" "$rc" || continue
        tmp_rc="$rc.nether-tmp"
        grep -vF "$MARK" "$rc" > "$tmp_rc" || true
        cat "$tmp_rc" > "$rc" && rm -f "$tmp_rc"  # cat keeps the file's owner/permissions/symlink
        say "Removed the PATH line from $rc"
    done
}

if [ "$uninstall" = 1 ]; then
    if [ -f "$NETHER_HOME/bin/nether" ] || [ -d "$NETHER_HOME/versions" ]; then
        rm -rf "$NETHER_HOME"
        say "Removed $NETHER_HOME"
    else
        say "Nothing installed in $NETHER_HOME"
    fi
    remove_path_lines
    exit 0
fi

sha256() {
    if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | cut -d' ' -f1
    else sha256sum "$1" | cut -d' ' -f1; fi
}

need unzip
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT INT TERM

if [ -n "$from" ]; then
    [ -f "$from" ] || die "no such file: $from"
    zip="$from"
    zip_name="$(basename "$from")"
    if [ -z "$version" ]; then  # NETHER-<version>-<platform>.zip
        version="$(printf '%s' "$zip_name" | sed -nE 's/^NETHER-([0-9][0-9.]*)-.*\.zip$/\1/p')"
        [ -n "$version" ] || die "can't tell the version from '$zip_name'; add --version"
    fi
else
    need curl
    if [ -z "$version" ]; then  # /releases/latest redirects to /releases/tag/v<version>
        latest="$(curl -fsSLI -o /dev/null -w '%{url_effective}' "$RELEASES/latest")" ||
            die "can't reach $RELEASES (no release yet?)"
        tag="${latest##*/}"
        case "$tag" in
            v[0-9]*) version="${tag#v}" ;;
            *) die "no NETHER release found at $RELEASES" ;;
        esac
    fi
    # already there (`nether update` with nothing new): say so instead of reinstalling
    if [ "$force" = 0 ] && [ -x "$NETHER_HOME/versions/$version/nether" ] &&
        [ "$(readlink "$NETHER_HOME/current" 2>/dev/null)" = "versions/$version" ]; then
        say "NETHER $version is already installed and up to date (--force reinstalls it)."
        exit 0
    fi
    zip_name="NETHER-$version-$platform.zip"
    base="$RELEASES/download/v$version"
    say "Downloading NETHER $version ($platform)..."
    curl -fSL --progress-bar "$base/$zip_name" -o "$tmp/$zip_name" ||
        die "no $platform download in NETHER $version ($base/$zip_name)"
    curl -fsSL "$base/SHA256SUMS" -o "$tmp/SHA256SUMS" || die "the release has no SHA256SUMS"
    expected="$(awk -v f="$zip_name" '$2 == f || $2 == "*" f { print $1 }' "$tmp/SHA256SUMS")"
    [ -n "$expected" ] || die "SHA256SUMS doesn't list $zip_name"
    [ "$(sha256 "$tmp/$zip_name")" = "$expected" ] || die "checksum mismatch for $zip_name: download corrupted or tampered with"
    zip="$tmp/$zip_name"
fi

# unpack next to the final place, then swap it in
mkdir -p "$NETHER_HOME/versions" "$NETHER_HOME/bin"
unzip -q "$zip" -d "$tmp/unpacked"
src="$(find "$tmp/unpacked" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
[ -n "$src" ] && [ -f "$src/nether" ] || die "$zip_name doesn't contain a NETHER runtime for this system"
dest="$NETHER_HOME/versions/$version"
rm -rf "$dest"
mv "$src" "$dest"
chmod +x "$dest/nether" "$dest/nether_player"
[ "$platform" = macos ] && xattr -dr com.apple.quarantine "$dest" 2>/dev/null || true
printf '%s\n' "$NETHER_HOME" > "$dest/.nether-install"  # lets `nether update` find this install

ln -sfn "versions/$version" "$NETHER_HOME/current"
cat > "$NETHER_HOME/bin/nether" <<EOF
#!/bin/sh
exec "$NETHER_HOME/current/nether" "\$@"
EOF
chmod +x "$NETHER_HOME/bin/nether"

# keep only this version (a running older nether on macOS/Linux is unaffected)
for old in "$NETHER_HOME"/versions/*; do
    [ "$old" = "$dest" ] || rm -rf "$old"
done

say "Installed NETHER $version in $NETHER_HOME"

case ":$PATH:" in
    *":$NETHER_HOME/bin:"*) on_path=1 ;;
    *) on_path=0 ;;
esac
if [ "$modify_path" = 1 ]; then
    rc_files | while IFS= read -r rc; do
        if [ -f "$rc" ] && grep -qF "$MARK" "$rc"; then continue; fi
        mkdir -p "$(dirname "$rc")"
        case "$rc" in
            *.fish) printf '\nfish_add_path "%s/bin" %s\n' "$NETHER_HOME" "$MARK" >> "$rc" ;;
            *) printf '\nexport PATH="%s/bin:$PATH" %s\n' "$NETHER_HOME" "$MARK" >> "$rc" ;;
        esac
        say "Added $NETHER_HOME/bin to PATH in $rc"
    done
fi

say ""
if [ "$on_path" = 0 ]; then
    say "Open a new terminal (or run: export PATH=\"$NETHER_HOME/bin:\$PATH\"), then:"
else
    say "Get started:"
fi
say "  nether new mygame && nether mygame"
say "Docs: $dest/README.md and $dest/docs/lua-api.md. Update later with: nether update"
