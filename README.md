# Re:rhythm (VST3 / AU)

DAW 上の表示名は `Re:rhythm`。ファイル名には `:` を使えないので `Re-rhythm` になっている。

TouchDesigner `TriSystem.toe` の三角システム（base2）を 1 インスタンス = 1 三角のプラグインにしたもの。
ボールが国地形の上を転がり、orbit が A→J → C→I → B→H を一周し、各線分に入った瞬間に MIDI ノートを出す。

## ビルド
JUCE 8.0.12 をサブモジュールとして使う。
```bash
git clone --recursive git@github.com:kensho412/Re-rhythm_VST.git
cd Re-rhythm_VST
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target TriSystem_All TriSystemMidiFX_All -j 10
```
ビルド後に `~/Library/Audio/Plug-Ins/VST3/Re-rhythm.vst3`、`Components/Re-rhythm.component`、`Components/Re-rhythm MIDI FX.component` へ自動コピーされる。
配布用に Intel Mac 対応が必要なら `-DTRI_UNIVERSAL=ON`。

| 成果物 | 用途 |
|---|---|
| Re-rhythm.vst3 / .component | MIDI を出すインストゥルメント（Ableton, Studio One, Cubase, Reaper, Bitwig） |
| Re-rhythm MIDI FX.component | Logic の MIDI FX スロット用（AU aumi） |
| Re-rhythm.app (Standalone) | 単体確認用。MIDI 出力先は Options で選ぶ |

## Ableton Live での使い方
1. MIDI トラック A に Re:rhythm を挿す（インストゥルメント扱い）。
2. サンプラー/シンセを置いた MIDI トラック B の「MIDI From」を トラック A →「Re:rhythm」にし、Monitor を In にする。
3. 再生すると角ごとのノートが B に届く（停止中は画面だけ動き、MIDI は出ない）。

## GUI
- **DROP POSITION**: 三角形の上をクリック/ドラッグして落下位置を指定（外側は三角形の縁に補正）。DROP ボタンかオートメーション `Drop` で落とす。
- **TERRAIN**: 15 か国を複数選択するとブレンドされ、TD と同じ速さ（0.03/frame）で移り変わる。全 OFF でシステム停止。
  各国のドロップダウンで参加者グループ（NM 非音楽家 / WM 西洋音楽の音楽家 / LM 現地音楽の音楽家 / DA ダンサー / ST 学生 / OL オンライン）を選べる。計 39 パターン、オートメーション可（`<国> Group`）。
- **ORBIT**: Tempo Sync（1 周の長さを 1/32〜16 bars の音符で選ぶ。T=3連、D=付点。再生位置に位相を合わせる）/ Free（秒）。
- **MIDI OUT**: 角ボタン 1–3 を選んで鍵盤をクリックするとノートを割り当て。Velocity / Length / Channel。
- 3D ビュー: ドラッグで回転、ホイールでズーム、ダブルクリックで TD のカメラ位置に戻る。

## テスト
- `Tests/EngineTest.cpp` と `Tests/reference_td.py`: 移植エンジンと TD の Python を同じ地形で比較。
- `TriMidiTest`: 偽の DAW 再生ヘッド（120 BPM）で processor を回し、ノート番号・長さ・拍位置・停止時のノートオフを検査。

## 配布用インストーラー（macOS）
```bash
packaging/make_pkg.sh
```
`dist/Re-rhythm-<version>.pkg` ができる（Universal: Apple Silicon + Intel、ad-hoc 署名のみ）。
実行すると VST3 は `/Library/Audio/Plug-Ins/VST3`、AU は `/Library/Audio/Plug-Ins/Components` に入る。
インストール画面の「カスタマイズ」で VST3 / AU / MIDI FX (Logic) を選べる。
Developer ID 署名・公証をしていないので、受け取った側は初回に「システム設定 → プライバシーとセキュリティ → このまま開く」で許可が必要。

## 地形データの出典

地形は次の論文 Fig. 3b（p. 850）のリズム事前分布 39 グループを切り出したもの（CC BY 4.0）。

> Jacoby, N. et al. Commonality and variation in mental representations of music revealed by a cross-cultural comparison of rhythm priors in 15 countries. *Nature Human Behaviour* 8, 846–877 (2024). https://doi.org/10.1038/s41562-023-01800-9

切り出しは `packaging/extract_terrains.py`（図のラスタを `pdfimages -f 5 -l 5 -j paper.pdf fig` で取り出し、三角形を検出してプラグインの物理三角形に合わせて 600×600 に再サンプル）。
`Source/TerrainCatalog.h` もこのスクリプトが生成する。赤い十字やラベルはベクター描画なので画像には含まれない。
