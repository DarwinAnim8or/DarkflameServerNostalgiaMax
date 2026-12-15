#!/usr/bin/env bash
# Pulls main and installs the servers GitHub Actions built for that exact commit (.github/workflows/linux-server-build.yml),
# instead of compiling on this machine. Configs, res and the MySQL connector in build/ are left alone; the old binaries
# are kept in build/prev-binaries/. Does not restart anything: run `systemctl restart nostalgia-server` as root after.
#
# Needs a GitHub fine-grained token for this repository with "Actions: read" (plus "Contents: read" if the repository
# is private), in ~/.config/nostalgia-deploy/token (chmod 600), or in $GITHUB_TOKEN.
set -euo pipefail

REPO_SLUG="${REPO_SLUG:-DarwinAnim8or/DarkflameServerNostalgiaMax}"
WORKFLOW="linux-server-build.yml"
ARTIFACT="servers-linux"
SRC_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="$SRC_DIR/build"
BINARIES=(AuthServer ChatServer MasterServer WorldServer)

TOKEN="${GITHUB_TOKEN:-}"
if [ -z "$TOKEN" ] && [ -r "$HOME/.config/nostalgia-deploy/token" ]; then
	TOKEN="$(tr -d '[:space:]' < "$HOME/.config/nostalgia-deploy/token")"
fi
[ -n "$TOKEN" ] || { echo "No GitHub token: put one in ~/.config/nostalgia-deploy/token (chmod 600)." >&2; exit 1; }

api() {
	curl -fsSL -H "Authorization: Bearer $TOKEN" -H "Accept: application/vnd.github+json" \
		-H "X-GitHub-Api-Version: 2022-11-28" "https://api.github.com/repos/$REPO_SLUG/$1"
}

cd "$SRC_DIR"
git pull --ff-only
SHA="$(git rev-parse HEAD)"
echo "Source is at $(git log --oneline -1)"

RUN_ID="$(api "actions/workflows/$WORKFLOW/runs?head_sha=$SHA&status=success&per_page=1" |
	python3 -c 'import json,sys; r=json.load(sys.stdin)["workflow_runs"]; print(r[0]["id"] if r else "")')"
if [ -z "$RUN_ID" ]; then
	echo "No successful build for ${SHA:0:7} yet. Check https://github.com/$REPO_SLUG/actions (still running, or failed)." >&2
	exit 1
fi

ARTIFACT_ID="$(api "actions/runs/$RUN_ID/artifacts" |
	python3 -c 'import json,sys; a=[x for x in json.load(sys.stdin)["artifacts"] if x["name"]==sys.argv[1] and not x["expired"]]; print(a[0]["id"] if a else "")' "$ARTIFACT")"
[ -n "$ARTIFACT_ID" ] || { echo "Run $RUN_ID has no $ARTIFACT artifact (expired?)." >&2; exit 1; }

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
echo "Downloading build $RUN_ID..."
curl -fsSL -H "Authorization: Bearer $TOKEN" -o "$TMP/servers.zip" \
	"https://api.github.com/repos/$REPO_SLUG/actions/artifacts/$ARTIFACT_ID/zip"
python3 -c 'import sys,zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$TMP/servers.zip" "$TMP/out"

BUILT="$(tr -d '[:space:]' < "$TMP/out/COMMIT")"
[ "$BUILT" = "$SHA" ] || { echo "Artifact is for $BUILT, not $SHA; not installing." >&2; exit 1; }
for bin in "${BINARIES[@]}"; do
	[ -s "$TMP/out/$bin" ] || { echo "$bin missing from the artifact; not installing." >&2; exit 1; }
done

# Every binary must find its libraries here before any is swapped in.
for bin in "${BINARIES[@]}"; do
	chmod +x "$TMP/out/$bin"
	cp "$TMP/out/$bin" "$BUILD_DIR/$bin.new"
	if ldd "$BUILD_DIR/$bin.new" | grep -q "not found"; then
		ldd "$BUILD_DIR/$bin.new" | grep "not found" >&2
		rm -f "$BUILD_DIR"/*.new
		echo "$bin can't find a library; nothing installed." >&2
		exit 1
	fi
done

mkdir -p "$BUILD_DIR/prev-binaries"
for bin in "${BINARIES[@]}"; do
	[ -e "$BUILD_DIR/$bin" ] && cp -p "$BUILD_DIR/$bin" "$BUILD_DIR/prev-binaries/$bin"
	mv -f "$BUILD_DIR/$bin.new" "$BUILD_DIR/$bin" # rename: running servers keep their old file until restarted
done

echo "Installed the servers built from ${SHA:0:7}. Old ones are in build/prev-binaries/."
echo "Restart as root: systemctl restart nostalgia-server"
