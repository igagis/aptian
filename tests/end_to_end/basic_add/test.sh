#!/bin/sh
#
# End-to-end test for aptian: initialize a repo with a throwaway GPG key,
# add a real .deb package, and verify the resulting repository structure.
#
# Usage: test.sh <path-to-aptian-binary>
#
set -eu

APTIAN="$1"

if [ ! -x "$APTIAN" ]; then
	echo "ERROR: aptian binary not found or not executable: $APTIAN" >&2
	exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
DEB="$SCRIPT_DIR/arm64/myci_0.1.167_all.deb"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

# isolated GPG home with a throwaway key so we don't touch the user's keyring
export GNUPGHOME="$TMP_DIR/gnupg"
mkdir -p "$GNUPGHOME"
chmod 700 "$GNUPGHOME"

echo "== generating throwaway GPG key =="
gpg --batch --quiet --gen-key <<EOF
%no-protection
Key-Type: RSA
Key-Length: 2048
Name-Real: aptian test
Name-Email: aptian-test@example.com
Expire-Date: 0
%commit
EOF

GPG_KEY="$(gpg --list-keys --with-colons | awk -F: '/^fpr/{print $10; exit}')"
if [ -z "$GPG_KEY" ]; then
	echo "ERROR: failed to generate GPG key" >&2
	exit 1
fi

REPO_DIR="$TMP_DIR/repo"
mkdir -p "$REPO_DIR"

echo "== aptian init =="
"$APTIAN" init --dir="$REPO_DIR" --gpg="$GPG_KEY"

test -f "$REPO_DIR/aptian.conf" || { echo "ERROR: aptian.conf not created" >&2; exit 1; }
test -s "$REPO_DIR/pubkey.gpg" || { echo "ERROR: pubkey.gpg not created" >&2; exit 1; }

echo "== aptian add =="
"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB"

echo "== verifying repository structure =="

# the transaction must not leave staging/backup directories behind
if find "$REPO_DIR/dists" \( -name '*-tmp' -o -name '*-old' \) | grep -q .; then
	echo "ERROR: leftover transaction staging/backup directories in dists/" >&2
	exit 1
fi

PACKAGES="$REPO_DIR/dists/focal/main/binary-all/Packages"
test -f "$PACKAGES" || { echo "ERROR: $PACKAGES not created" >&2; exit 1; }
test -f "$PACKAGES.gz" || { echo "ERROR: $PACKAGES.gz not created" >&2; exit 1; }
test -f "$PACKAGES.xz" || { echo "ERROR: $PACKAGES.xz not created" >&2; exit 1; }

# the xz-compressed copy must decompress to exactly the same content as Packages
xz -dc "$PACKAGES.xz" | cmp -s - "$PACKAGES" || {
	echo "ERROR: $PACKAGES.xz does not match $PACKAGES" >&2
	exit 1
}

grep -q "^Package: myci$" "$PACKAGES" || { echo "ERROR: myci package not in Packages file" >&2; exit 1; }
grep -q "^Version: 0.1.167$" "$PACKAGES" || { echo "ERROR: wrong version in Packages file" >&2; exit 1; }
grep -q "^Architecture: all$" "$PACKAGES" || { echo "ERROR: wrong architecture in Packages file" >&2; exit 1; }
grep -q "^Filename: pool/focal/main/m/myci/myci_0.1.167_all.deb$" "$PACKAGES" || { echo "ERROR: wrong Filename in Packages file" >&2; exit 1; }

# hash sums in Packages must match the actual .deb file
DEB_MD5="$(md5sum "$DEB" | cut -d' ' -f1)"
grep -q "^MD5sum: $DEB_MD5$" "$PACKAGES" || { echo "ERROR: MD5sum in Packages file does not match the .deb" >&2; exit 1; }
DEB_SIZE="$(stat -c%s "$DEB")"
grep -q "^Size: $DEB_SIZE$" "$PACKAGES" || { echo "ERROR: Size in Packages file does not match the .deb" >&2; exit 1; }

# package file must be copied into the pool
test -f "$REPO_DIR/pool/focal/main/m/myci/myci_0.1.167_all.deb" || { echo "ERROR: package not copied into pool" >&2; exit 1; }

# release files must exist
test -s "$REPO_DIR/dists/focal/Release" || { echo "ERROR: Release not created" >&2; exit 1; }
test -s "$REPO_DIR/dists/focal/Release.gpg" || { echo "ERROR: Release.gpg not created" >&2; exit 1; }
test -s "$REPO_DIR/dists/focal/InRelease" || { echo "ERROR: InRelease not created" >&2; exit 1; }

grep -q "^Suite: focal$" "$REPO_DIR/dists/focal/Release" || { echo "ERROR: wrong Suite in Release" >&2; exit 1; }
grep -q "^Components: main$" "$REPO_DIR/dists/focal/Release" || { echo "ERROR: wrong Components in Release" >&2; exit 1; }
grep -q "main/binary-all/Packages" "$REPO_DIR/dists/focal/Release" || { echo "ERROR: Packages not listed in Release" >&2; exit 1; }
grep -q "main/binary-all/Packages\.xz" "$REPO_DIR/dists/focal/Release" || { echo "ERROR: Packages.xz not listed in Release" >&2; exit 1; }

# the Release entry for Packages.xz must carry the correct size and sha256
XZ_SIZE="$(stat -c%s "$PACKAGES.xz")"
XZ_SHA256="$(sha256sum "$PACKAGES.xz" | cut -d' ' -f1)"
grep -q " $XZ_SHA256 $XZ_SIZE main/binary-all/Packages\.xz" "$REPO_DIR/dists/focal/Release" || {
	echo "ERROR: wrong size/sha256 of Packages.xz in Release" >&2
	exit 1
}

# the signature must be a valid GPG signature by our throwaway key
gpg --verify "$REPO_DIR/dists/focal/Release.gpg" "$REPO_DIR/dists/focal/Release" 2>/dev/null || {
	echo "ERROR: Release.gpg signature verification failed" >&2
	exit 1
}

echo "== re-running init without --force must fail =="
if "$APTIAN" init --dir="$REPO_DIR" --gpg="$GPG_KEY" >/dev/null 2>&1; then
	echo "ERROR: re-init without --force should have failed" >&2
	exit 1
fi
# config must be untouched
grep -q "$GPG_KEY" "$REPO_DIR/aptian.conf" || { echo "ERROR: aptian.conf was modified by failed re-init" >&2; exit 1; }

echo "== re-running init with --force must succeed =="
"$APTIAN" init --dir="$REPO_DIR" --gpg="$GPG_KEY" --force
test -f "$REPO_DIR/aptian.conf" || { echo "ERROR: aptian.conf not recreated with --force" >&2; exit 1; }

echo "== re-running add must be idempotent (skip existing) =="
"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB"
grep -c "^Package: myci$" "$PACKAGES" | grep -q "^1$" || { echo "ERROR: duplicate package entry after re-add" >&2; exit 1; }

echo "== adding a different file with same name must fail =="
POOL_DEB="$REPO_DIR/pool/focal/main/m/myci/myci_0.1.167_all.deb"
cp "$DEB" "$DEB.bak"
printf 'CORRUPTED' >> "$POOL_DEB"
if "$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB" >/dev/null 2>&1; then
	echo "ERROR: adding a different file with same name should have failed" >&2
	mv "$DEB.bak" "$DEB"
	exit 1
fi
mv "$DEB.bak" "$DEB"
# restore the pool file to its original content for cleanliness
cp "$DEB" "$POOL_DEB"

echo "== rm: nonexistent package must fail =="
if "$APTIAN" rm --dir="$REPO_DIR" --dist=focal --comp=main nosuchpkg >/dev/null 2>&1; then
	echo "ERROR: rm of a nonexistent package should have failed" >&2
	exit 1
fi

# create a second version of the package to test version handling
DEB2="$TMP_DIR/myci_0.1.168_all.deb"
if command -v ar >/dev/null 2>&1 && command -v xz >/dev/null 2>&1; then
	mkdir -p "$TMP_DIR/debwork/ctrl"
	(
		cd "$TMP_DIR/debwork" &&
		ar x "$DEB" &&
		tar -C ctrl -xf control.tar.xz &&
		sed -i 's/^Version: 0.1.167/Version: 0.1.168/' ctrl/control &&
		tar -C ctrl -cf control.tar control &&
		xz -f control.tar &&
		ar rcs "$DEB2" debian-binary control.tar.xz data.tar.xz
	)
	"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB2" >/dev/null 2>&1
	[ "$(grep -c '^Package: myci$' "$PACKAGES")" -eq 2 ] || { echo "ERROR: two versions expected in Packages after adding second version" >&2; exit 1; }

	echo "== rm: --version removes only the specified version =="
	"$APTIAN" rm --dir="$REPO_DIR" --dist=focal --comp=main --version=0.1.167 myci >/dev/null 2>&1
	grep -q "^Version: 0.1.168$" "$PACKAGES" || { echo "ERROR: version 0.1.168 should remain after removing 0.1.167" >&2; exit 1; }
	if grep -q "^Version: 0.1.167$" "$PACKAGES"; then
		echo "ERROR: version 0.1.167 should have been removed" >&2
		exit 1
	fi
	test -f "$REPO_DIR/pool/focal/main/m/myci/myci_0.1.168_all.deb" || { echo "ERROR: 0.1.168 pool file should remain" >&2; exit 1; }
	test ! -f "$REPO_DIR/pool/focal/main/m/myci/myci_0.1.167_all.deb" || { echo "ERROR: 0.1.167 pool file should have been removed" >&2; exit 1; }

	echo "== rm: without --version removes all versions =="
	"$APTIAN" rm --dir="$REPO_DIR" --dist=focal --comp=main myci >/dev/null 2>&1
	if grep -q "^Package: myci$" "$PACKAGES"; then
		echo "ERROR: all versions of the package should have been removed" >&2
		exit 1
	fi
	if find "$REPO_DIR/pool" -name '*.deb' | grep -q .; then
		echo "ERROR: pool .deb files should have been removed" >&2
		exit 1
	fi

	# the compressed copies must be regenerated by rm as well
	xz -dc "$PACKAGES.xz" | cmp -s - "$PACKAGES" || {
		echo "ERROR: $PACKAGES.xz not regenerated after rm" >&2
		exit 1
	}
else
	echo "NOTE: ar/xz tools not available, skipping multi-version rm test"
fi

echo "== clean: removes orphan pool files but keeps referenced ones =="
# make sure the package is present (the rm test above may have removed it);
# re-adding is idempotent
"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB" >/dev/null 2>&1

# plant orphan files in the pool that no Packages file references
ORPHAN_DIR="$REPO_DIR/pool/focal/main/o/orphan"
mkdir -p "$ORPHAN_DIR"
cp "$DEB" "$ORPHAN_DIR/orphan_1.0_all.deb"

echo "   running clean..."
CLEAN_OUT="$("$APTIAN" clean --dir="$REPO_DIR")"
echo "$CLEAN_OUT" | grep -q "remove orphan:" || {
	echo "ERROR: clean should have reported removing the orphan file" >&2
	echo "$CLEAN_OUT" >&2
	exit 1
}

# the orphan must be gone, the referenced package must remain
test ! -f "$ORPHAN_DIR/orphan_1.0_all.deb" || { echo "ERROR: orphan pool file was not removed by clean" >&2; exit 1; }
test -f "$REPO_DIR/pool/focal/main/m/myci/myci_0.1.167_all.deb" || {
	echo "ERROR: referenced pool file was wrongly removed by clean" >&2
	exit 1
}
# the directory emptied by removing the orphan must be pruned
test ! -d "$ORPHAN_DIR" || { echo "ERROR: empty orphan directory was not pruned" >&2; exit 1; }

echo "== clean: no-op reports 'pool is clean' =="
CLEAN_OUT="$("$APTIAN" clean --dir="$REPO_DIR")"
echo "$CLEAN_OUT" | grep -q "pool is clean" || {
	echo "ERROR: clean should report 'pool is clean' when there are no orphans" >&2
	echo "$CLEAN_OUT" >&2
	exit 1
}

if command -v ar >/dev/null 2>&1 && command -v xz >/dev/null 2>&1; then
	echo "== prune: keeps only the latest version (dpkg order, not string order) =="
	# the repo currently has myci 0.1.167 (re-added by the clean test above).
	# build two more versions: 0.1.169 and 0.1.9. by dpkg version comparison
	# 0.1.169 is the latest (169 > 167 > 9), but as a plain string 0.1.9 sorts
	# *after* 0.1.169, so keeping 0.1.169 (and dropping 0.1.9) proves that dpkg
	# comparison is used rather than a string compare.
	for v in 0.1.169 0.1.9; do
		work="$TMP_DIR/prune-deb-$v"
		rm -rf "$work" && mkdir -p "$work/ctrl"
		(
			cd "$work" &&
			ar x "$DEB" &&
			tar -C ctrl -xf control.tar.xz &&
			sed -i "s/^Version: .*/Version: $v/" ctrl/control &&
			tar -C ctrl -cf control.tar control &&
			xz -f control.tar &&
			ar rcs "$TMP_DIR/myci_${v}_all.deb" debian-binary control.tar.xz data.tar.xz
		)
		rm -rf "$work"
	done

	"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$TMP_DIR/myci_0.1.169_all.deb" >/dev/null 2>&1
	"$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$TMP_DIR/myci_0.1.9_all.deb" >/dev/null 2>&1

	[ "$(grep -c '^Package: myci$' "$PACKAGES")" -eq 3 ] || {
		echo "ERROR: three versions expected in Packages before prune" >&2
		exit 1
	}

	PRUNE_OUT="$("$APTIAN" prune --dir="$REPO_DIR" --dist=focal --comp=main)"
	echo "$PRUNE_OUT" | grep -q "pruned 2 version(s)" || {
		echo "ERROR: prune should have reported pruning 2 versions" >&2
		echo "$PRUNE_OUT" >&2
		exit 1
	}

	# only the latest version (0.1.169) must remain in Packages
	grep -q "^Version: 0.1.169$" "$PACKAGES" || {
		echo "ERROR: latest version 0.1.169 should remain after prune" >&2
		exit 1
	}
	if grep -q "^Version: 0.1.167$" "$PACKAGES" || grep -q "^Version: 0.1.9$" "$PACKAGES"; then
		echo "ERROR: older versions should have been pruned" >&2
		exit 1
	fi

	# the pruned .deb files must be removed from the pool, the latest must remain
	test -f "$REPO_DIR/pool/focal/main/m/myci/myci_0.1.169_all.deb" || {
		echo "ERROR: latest pool file should remain after prune" >&2
		exit 1
	}
	if find "$REPO_DIR/pool" -name '*.deb' | grep -q -e 'myci_0.1.167' -e 'myci_0.1.9'; then
		echo "ERROR: pruned pool .deb files should have been removed" >&2
		exit 1
	fi

	echo "== prune: no-op reports 'nothing to prune' =="
	PRUNE_OUT="$("$APTIAN" prune --dir="$REPO_DIR" --dist=focal --comp=main)"
	echo "$PRUNE_OUT" | grep -q "nothing to prune" || {
		echo "ERROR: prune should report 'nothing to prune' when only one version remains" >&2
		echo "$PRUNE_OUT" >&2
		exit 1
	}
else
	echo "NOTE: ar/xz tools not available, skipping prune test"
fi

echo "== add must fail immediately when repository is locked =="
if command -v flock >/dev/null 2>&1; then
	# hold the lock file from another process for 2 seconds
	flock -x "$REPO_DIR/dists/focal.lock" -c 'sleep 2' &
	FLOCK_PID=$!
	sleep 0.3
	if "$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB" >/dev/null 2>&1; then
		echo "ERROR: add should have failed while the repository is locked" >&2
		kill $FLOCK_PID 2>/dev/null || true
		wait $FLOCK_PID 2>/dev/null || true
		exit 1
	fi
	wait $FLOCK_PID 2>/dev/null || true
else
	echo "NOTE: flock command not available, skipping lock test"
fi

echo "== failed add must leave dist untouched (transaction) =="
DIST_SNAP="$TMP_DIR/dist-snap"
cp -r "$REPO_DIR/dists/focal" "$DIST_SNAP"
# break the gpg key so that Release signing fails inside the transaction
sed -i 's/gpg{.*}/gpg{nonexistent-key@example.com}/' "$REPO_DIR/aptian.conf"
if "$APTIAN" add --dir="$REPO_DIR" --dist=focal --comp=main "$DEB" >/dev/null 2>&1; then
	echo "ERROR: add with invalid gpg key should have failed" >&2
	exit 1
fi
diff -r "$DIST_SNAP" "$REPO_DIR/dists/focal" || {
	echo "ERROR: dist directory was modified by the failed add" >&2
	exit 1
}
# no staging/backup directories must be left behind
if find "$REPO_DIR/dists" \( -name '*-tmp' -o -name '*-old' \) | grep -q .; then
	echo "ERROR: leftover transaction staging/backup directories after failed add" >&2
	exit 1
fi

echo "basic_add end-to-end test PASSED"