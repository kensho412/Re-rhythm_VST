#!/bin/zsh
# Builds universal (arm64 + x86_64) plugins and packs them into one macOS installer:
#   dist/Re-rhythm-<version>.pkg
# The installer puts the plugins into the system plug-in folders:
#   /Library/Audio/Plug-Ins/VST3/Re-rhythm.vst3
#   /Library/Audio/Plug-Ins/Components/Re-rhythm.component
#   /Library/Audio/Plug-Ins/Components/Re-rhythm MIDI FX.component
# Unsigned: receivers must allow it in System Settings > Privacy & Security on first open.
set -euo pipefail

ROOT="${0:A:h:h}"
VERSION=$(sed -nE 's/^project\(TriSystemVST VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")
BUILD="$ROOT/build-universal"
WORK="$ROOT/build-pkg"
DIST="$ROOT/dist"

cmake -B "$BUILD" -S "$ROOT" -DCMAKE_BUILD_TYPE=Release -DTRI_UNIVERSAL=ON >/dev/null 2>&1
cmake --build "$BUILD" --target TriSystem_VST3 TriSystem_AU TriSystemMidiFX_AU -j 10 >/dev/null 2>&1

rm -rf "$WORK"; mkdir -p "$WORK/vst3" "$WORK/au" "$WORK/midifx" "$WORK/pkgs" "$DIST"
ditto "$BUILD/TriSystem_artefacts/Release/VST3/Re-rhythm.vst3" "$WORK/vst3/Re-rhythm.vst3"
ditto "$BUILD/TriSystem_artefacts/Release/AU/Re-rhythm.component" "$WORK/au/Re-rhythm.component"
ditto "$BUILD/TriSystemMidiFX_artefacts/Release/AU/Re-rhythm MIDI FX.component" "$WORK/midifx/Re-rhythm MIDI FX.component"

# Ad-hoc sign so Apple Silicon will load the universal binaries.
for b in "$WORK/vst3/Re-rhythm.vst3" "$WORK/au/Re-rhythm.component" "$WORK/midifx/Re-rhythm MIDI FX.component"; do
    xattr -cr "$b"
    codesign --force --deep --sign - "$b"
done

make_component () {   # <id> <payload dir> <install location>
    local id=$1 dir=$2 loc=$3
    local plist="$WORK/$id.plist"
    pkgbuild --analyze --root "$dir" "$plist" >/dev/null
    # Always install to the fixed folder (never "relocate" to an older copy elsewhere).
    /usr/libexec/PlistBuddy -c "Delete :0:BundleIsRelocatable" "$plist" 2>/dev/null || true
    /usr/libexec/PlistBuddy -c "Add :0:BundleIsRelocatable bool false" "$plist"
    # Reinstalling the same version must still overwrite.
    /usr/libexec/PlistBuddy -c "Set :0:BundleIsVersionChecked false" "$plist"
    pkgbuild --root "$dir" --component-plist "$plist" --install-location "$loc" \
             --identifier "com.trisystem.rerhythm.pkg.$id" --version "$VERSION" "$WORK/pkgs/$id.pkg" >/dev/null
}
make_component vst3   "$WORK/vst3"   "/Library/Audio/Plug-Ins/VST3"
make_component au     "$WORK/au"     "/Library/Audio/Plug-Ins/Components"
make_component midifx "$WORK/midifx" "/Library/Audio/Plug-Ins/Components"

cat > "$WORK/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Re:rhythm $VERSION</title>
    <welcome file="welcome.txt"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <choices-outline>
        <line choice="vst3"/>
        <line choice="au"/>
        <line choice="midifx"/>
    </choices-outline>
    <choice id="vst3" title="Re:rhythm VST3" description="Ableton Live, Studio One, Cubase, Reaper, Bitwig などで使う VST3 インストゥルメント（MIDI 出力）">
        <pkg-ref id="com.trisystem.rerhythm.pkg.vst3"/>
    </choice>
    <choice id="au" title="Re:rhythm AU" description="AU 版インストゥルメント（MIDI 出力）">
        <pkg-ref id="com.trisystem.rerhythm.pkg.au"/>
    </choice>
    <choice id="midifx" title="Re:rhythm MIDI FX (Logic)" description="Logic Pro の MIDI FX スロット用 AU">
        <pkg-ref id="com.trisystem.rerhythm.pkg.midifx"/>
    </choice>
    <pkg-ref id="com.trisystem.rerhythm.pkg.vst3">vst3.pkg</pkg-ref>
    <pkg-ref id="com.trisystem.rerhythm.pkg.au">au.pkg</pkg-ref>
    <pkg-ref id="com.trisystem.rerhythm.pkg.midifx">midifx.pkg</pkg-ref>
</installer-gui-script>
EOF

mkdir -p "$WORK/resources"
cat > "$WORK/resources/welcome.txt" <<EOF
Re:rhythm $VERSION

三角形の地形を転がるボールと、それを巡る orbit が角を通るたびに MIDI ノートを出すプラグインです。

インストール先:
  VST3  /Library/Audio/Plug-Ins/VST3
  AU    /Library/Audio/Plug-Ins/Components

インストール後、DAW でプラグインを再スキャンしてください。
Ableton Live: トラック A に Re:rhythm を挿し、音源のあるトラック B の MIDI From を「A / Re:rhythm」、Monitor を In にします。
EOF

OUT="$DIST/Re-rhythm-$VERSION.pkg"
productbuild --distribution "$WORK/distribution.xml" --resources "$WORK/resources" \
             --package-path "$WORK/pkgs" "$OUT" >/dev/null
echo "$OUT"
