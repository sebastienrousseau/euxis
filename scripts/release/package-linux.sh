#!/usr/bin/env bash
# Wrap a Linux release archive's static binary in a .deb and an .rpm.
#
#   scripts/release/package-linux.sh <archive.tar.gz> <tag> <amd64|arm64> <out-dir>
#
# The packages hold the same fully static (musl) binary as the tarball,
# installed as /usr/bin/euxis, so they declare no dependencies and run on
# any Debian or RPM distribution of that architecture, and the tarball's
# share/euxis/data as /usr/share/euxis/data, which the CLI copies to
# ~/.euxis/data on first run. Needs dpkg-deb and
# rpmbuild. SOURCE_DATE_EPOCH (default: the commit time) fixes timestamps.
set -euo pipefail

if [[ $# -ne 4 ]]; then
  echo "usage: $0 <archive.tar.gz> <tag> <amd64|arm64> <out-dir>" >&2
  exit 2
fi
archive=$1
tag=$2
arch=$3
out=$4

if [[ ! "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
  echo "error: tag '$tag' is not vMAJOR.MINOR.PATCH" >&2
  exit 2
fi
case "$arch" in
  amd64) rpm_arch=x86_64 ;;
  arm64) rpm_arch=aarch64 ;;
  *)
    echo "error: arch '$arch' is not amd64 or arm64" >&2
    exit 2
    ;;
esac

version=${tag#v}
name="euxis-${tag}-linux-${arch}"
repo_root=$(cd "$(dirname "$0")/../.." && pwd)
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$repo_root" log -1 --format=%ct)}
summary="Code security scanner with signed, offline-verifiable evidence packs"
homepage="https://github.com/sebastienrousseau/euxis"

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tar -xzf "$archive" -C "$work"
bin="$work/$name"
data="$work/share/euxis/data"
if [[ ! -x "$bin" ]]; then
  echo "error: $archive does not contain an executable $name" >&2
  exit 1
fi
if [[ ! -f "$data/config/playbooks/verify-everything.json" ]]; then
  echo "error: $archive does not contain share/euxis/data" >&2
  exit 1
fi
mkdir -p "$out"

# --- .deb ---
deb_root="$work/deb"
install -Dm0755 "$bin" "$deb_root/usr/bin/euxis"
install -Dm0644 "$repo_root/LICENSE" "$deb_root/usr/share/doc/euxis/copyright"
mkdir -p "$deb_root/usr/share/euxis"
cp -R "$data" "$deb_root/usr/share/euxis/data"
find "$deb_root/usr/share/euxis" -type d -exec chmod 0755 {} +
find "$deb_root/usr/share/euxis" -type f -exec chmod 0644 {} +
mkdir -p "$deb_root/DEBIAN"
cat >"$deb_root/DEBIAN/control" <<EOF
Package: euxis
Version: ${version}
Architecture: ${arch}
Maintainer: Sebastien Rousseau <sebastienrousseau@users.noreply.github.com>
Section: devel
Priority: optional
Homepage: ${homepage}
Description: ${summary}
 Statically linked against musl: no runtime dependencies.
EOF
find "$deb_root" -exec touch -h -d "@${SOURCE_DATE_EPOCH}" {} +
dpkg-deb --root-owner-group -Zxz --build "$deb_root" "$out/${name}.deb" >/dev/null

# --- .rpm ---
rpm_top="$work/rpm"
mkdir -p "$rpm_top"/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
cp "$bin" "$rpm_top/SOURCES/euxis"
cp "$repo_root/LICENSE" "$rpm_top/SOURCES/LICENSE"
cp -R "$data" "$rpm_top/SOURCES/data"
cat >"$rpm_top/SPECS/euxis.spec" <<EOF
# The binary is already stripped and static: no debuginfo, no rewriting.
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

Name:      euxis
Version:   ${version}
Release:   1
Summary:   ${summary}
License:   AGPL-3.0-only
URL:       ${homepage}
BuildArch: ${rpm_arch}
AutoReqProv: no

%description
Statically linked against musl: no runtime dependencies.

%install
install -Dm0755 %{_sourcedir}/euxis %{buildroot}/usr/bin/euxis
install -Dm0644 %{_sourcedir}/LICENSE %{buildroot}/usr/share/licenses/euxis/LICENSE
mkdir -p %{buildroot}/usr/share/euxis
cp -R %{_sourcedir}/data %{buildroot}/usr/share/euxis/data
find %{buildroot}/usr/share/euxis -type d -exec chmod 0755 {} +
find %{buildroot}/usr/share/euxis -type f -exec chmod 0644 {} +

%files
/usr/bin/euxis
/usr/share/euxis
%license /usr/share/licenses/euxis/LICENSE
EOF
rpmbuild -bb --quiet \
  --define "_topdir ${rpm_top}" \
  --define "use_source_date_epoch_as_buildtime 1" \
  --define "clamp_mtime_to_source_date_epoch 1" \
  --target "$rpm_arch" \
  "$rpm_top/SPECS/euxis.spec"
cp "$rpm_top/RPMS/${rpm_arch}/euxis-${version}-1.${rpm_arch}.rpm" "$out/${name}.rpm"

ls -l "$out/${name}.deb" "$out/${name}.rpm"
