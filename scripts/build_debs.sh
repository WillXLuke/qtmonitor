#!/bin/bash
set -euo pipefail

# build_debs.sh - Build amd64 and arm64 .deb packages for QtMonitor.
# Run this from the project root.

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build-arm64"
VERSION="0.0.3-1"

cd "$PROJECT_DIR"

# Clean any leftover root-level build artifacts from older layouts.
rm -f Makefile qtmonitor .qmake.stash
rm -f moc_*.cpp moc_*.h qrc_resources.cpp

# ----- amd64 native build -----
rm -rf build
dpkg-buildpackage -us -uc -b

# Move resulting amd64 package into the project directory if it's above.
for arch in amd64; do
    if [ -f "../qtmonitor_${VERSION}_${arch}.deb" ]; then
        mv "../qtmonitor_${VERSION}_${arch}.deb" "${PROJECT_DIR}/qtmonitor_${VERSION}_${arch}.deb"
    fi
    # Also move the dbgsym ddeb if present.
    if [ -f "../qtmonitor-dbgsym_${VERSION}_${arch}.ddeb" ]; then
        mv "../qtmonitor-dbgsym_${VERSION}_${arch}.ddeb" "${PROJECT_DIR}/qtmonitor-dbgsym_${VERSION}_${arch}.ddeb"
    fi
done

# ----- arm64 cross build -----
rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

aarch64-linux-gnu-qmake6 \
    -spec /usr/lib/aarch64-linux-gnu/qt6/mkspecs/linux-aarch64-gnu-g++ \
    CONFIG+=release \
    "${PROJECT_DIR}/qtmonitor.pro" \
    -o "$BUILD_DIR/Makefile"

make -C "$BUILD_DIR" -j"$(nproc)"

# Stage arm64 .deb manually.
STAGE_DIR="$(mktemp -d)"
mkdir -p "${STAGE_DIR}/DEBIAN" "${STAGE_DIR}/usr/bin"
cp "${BUILD_DIR}/qtmonitor" "${STAGE_DIR}/usr/bin/qtmonitor"
chmod 755 "${STAGE_DIR}/usr/bin/qtmonitor"

if [ -f "${PROJECT_DIR}/scripts/cli_demo.py" ]; then
    mkdir -p "${STAGE_DIR}/usr/share/doc/qtmonitor/examples"
    cp "${PROJECT_DIR}/scripts/cli_demo.py" "${STAGE_DIR}/usr/share/doc/qtmonitor/examples/"
fi

# Ship the .desktop file and multi-resolution hicolor icons so the arm64
# taskbar / app-grid shows the custom icon exactly like the amd64 package.
if [ -f "${PROJECT_DIR}/packaging/debian/qtmonitor.desktop" ]; then
    mkdir -p "${STAGE_DIR}/usr/share/applications"
    cp "${PROJECT_DIR}/packaging/debian/qtmonitor.desktop" "${STAGE_DIR}/usr/share/applications/qtmonitor.desktop"
fi
for s in 16 24 32 48 64 128 256; do
    if [ -f "${PROJECT_DIR}/icons/qtmonitor_${s}.png" ]; then
        mkdir -p "${STAGE_DIR}/usr/share/icons/hicolor/${s}x${s}/apps"
        cp "${PROJECT_DIR}/icons/qtmonitor_${s}.png" \
           "${STAGE_DIR}/usr/share/icons/hicolor/${s}x${s}/apps/qtmonitor.png"
    fi
done

cat > "${STAGE_DIR}/DEBIAN/control" <<EOF
Package: qtmonitor
Version: ${VERSION}
Architecture: arm64
Maintainer: QtMonitor Team <dev@qtmonitor.local>
Priority: optional
Section: utils
Depends: libqt6core6t64, libqt6gui6, libqt6widgets6, libqt6network6, libqt6printsupport6, libqt6openglwidgets6, libsensors5
Description: Hardware temperature monitoring with Qt6 and lm-sensors
 QtMonitor is a desktop application that reads hardware temperature sensors
 via lm-sensors and displays real-time charts, statistics, alarms, and
 logging. It supports dark/light themes, sensor selection, curve coloring,
 remote sync, and offline operation.
EOF

# Generate md5sums
find "${STAGE_DIR}" -type f ! -path "*/DEBIAN/*" -print0 | \
    xargs -0 md5sum | sed "s| ${STAGE_DIR}/| /|" > "${STAGE_DIR}/DEBIAN/md5sums"
chmod 644 "${STAGE_DIR}/DEBIAN/md5sums"
chmod 644 "${STAGE_DIR}/DEBIAN/control"

dpkg-deb --root-owner-group --build "${STAGE_DIR}" "${PROJECT_DIR}/qtmonitor_${VERSION}_arm64.deb"
rm -rf "${STAGE_DIR}"

echo "Build complete."
ls -la "${PROJECT_DIR}/qtmonitor_${VERSION}"*.deb
