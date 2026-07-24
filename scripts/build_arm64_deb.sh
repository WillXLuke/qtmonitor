#!/bin/bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${PROJECT_DIR}/build-arm64"
VERSION="0.0.3-1"

cd "$PROJECT_DIR"

# Rebuild arm64 binary if needed
if [ ! -f "${BUILD_DIR}/qtmonitor" ] || [ "${BUILD_DIR}/qtmonitor" -ot "${PROJECT_DIR}/src/mainwindow.cpp" ]; then
    rm -rf "$BUILD_DIR"
    mkdir -p "$BUILD_DIR"
    aarch64-linux-gnu-qmake6 \
        -spec /usr/lib/aarch64-linux-gnu/qt6/mkspecs/linux-aarch64-gnu-g++ \
        CONFIG+=release \
        "${PROJECT_DIR}/qtmonitor.pro" \
        -o "$BUILD_DIR/Makefile"
    make -C "$BUILD_DIR" -j"$(nproc)"
fi

STAGE_DIR="$(mktemp -d)"
mkdir -p "${STAGE_DIR}/DEBIAN" "${STAGE_DIR}/usr/bin" \
         "${STAGE_DIR}/usr/share/applications" \
         "${STAGE_DIR}/usr/share/icons/hicolor/16x16/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/24x24/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/32x32/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/48x48/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/64x64/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/128x128/apps" \
         "${STAGE_DIR}/usr/share/icons/hicolor/256x256/apps"
cp "${BUILD_DIR}/qtmonitor" "${STAGE_DIR}/usr/bin/qtmonitor"
chmod 755 "${STAGE_DIR}/usr/bin/qtmonitor"
cp "${PROJECT_DIR}/packaging/debian/qtmonitor.desktop" "${STAGE_DIR}/usr/share/applications/"
for s in 16 24 32 48 64 128 256; do
    cp "${PROJECT_DIR}/icons/qtmonitor_${s}.png" \
       "${STAGE_DIR}/usr/share/icons/hicolor/${s}x${s}/apps/qtmonitor.png"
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

find "${STAGE_DIR}" -type f ! -path "*/DEBIAN/*" -print0 | \
    xargs -0 md5sum | sed "s| ${STAGE_DIR}/| /|" > "${STAGE_DIR}/DEBIAN/md5sums"
chmod 644 "${STAGE_DIR}/DEBIAN/md5sums"
chmod 644 "${STAGE_DIR}/DEBIAN/control"

dpkg-deb --root-owner-group --build "${STAGE_DIR}" "${PROJECT_DIR}/qtmonitor_${VERSION}_arm64.deb"
rm -rf "${STAGE_DIR}"

echo "ARM64 package built: ${PROJECT_DIR}/qtmonitor_${VERSION}_arm64.deb"
