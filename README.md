# Re:rhythm (VST3 / AU)

DAW 上の表示名は `Re:rhythm`。ファイル名には `:` を使えないので `Re-rhythm` になっている。

v0.5.0。TouchDesigner `TriSystem.toe` の三角システム（base2）を 1 インスタンス = 1 三角のプラグインにしたもの。
ボールが国地形の上を転がり、orbit が H→B → I→C → J→A を一周し、角に着いた瞬間（次の線分に入る瞬間）にその角の MIDI ノートを出す。H, I, J はボールを通り三角形の辺に平行な線が辺と交わる点（TD と同じ作図）。

### ボールの位置とリズムの対応（v0.3.0 で修正）
Jacoby et al. (2024) のリズムの三角形に合わせている。間隔 (s1, s2, s3) のリズムは Σ (si/s) Pi の点（p. 860。P1 = A 左下、P2 = B 右下、P3 = C 頂点）。
Fig. 3b の事前分布は、各間隔が 300 ms 以上（周期 2000 ms）の**内側の三角形**だけを描いている（p. 848）。地形画像はその内側の三角形を物理の三角形いっぱいに貼っているので、
ボールの重心座標 (b1, b2, b3) は間隔の割合 si/s = 0.15 + 0.55·bi を表す。1 周期は「A を鳴らす → s1 → B → s2 → C → s3」。
v0.2.x までは (1) 三角形全体を割合 0〜1 として扱い（山の位置と鳴る比がずれる。1:1:2 の山で約 1:1:3.5）、(2) A→C→B の順に (s3, s2, s1) で鳴らしていた（逆行形）。
`Tests/MappingTest.cpp`（`TriMappingTest`）で、各整数比の点に置いたボールが A, B, C を s1, s2, s3 の間隔で鳴らすことと、H, I, J がボールを通る平行線上にあることを確かめる。
v0.3.0〜v0.4.1 は orbit を「角から辺に沿って割合 si/s の長さ」で描いていたため、経路（と 3D ビューのボールから H, I, J への線）がボールの位置と合っていなかった。v0.4.2 で TD の作図に戻した。線分の長さは b に比例し、かかる時間は 0.15 + 0.55·b に比例するので、線分ごとに orbit の速さが少し違う。
角 2・3 の割り当ては v0.2.x の C・B から B・C に変わった。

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
- **TERRAIN**（v0.4.0 で世界地図、v0.4.1 で全グループ常時表示）: 15 か国の位置に印があり、各国の近くの海の上に、その国の参加者グループ（NM 非音楽家 / WM 西洋音楽の音楽家 / LM 現地音楽の音楽家 / DA ダンサー / ST 学生 / OL オンライン）がチェックボックスで全部並ぶ（39 個。国ごとにまとめた札で、印と線でつながる）。
  39 グループはそれぞれ独立に ON/OFF でき、同じ国の別のグループどうし（例: 日本の WM・LM・ST）も混ぜられる。選んだグループの地形を**等重みで平均**し、TD と同じ速さ（0.03/frame、時定数 約 0.55 秒）で移り変わる。
  国名をクリックするとその国の全グループを ON（全部 ON なら全 OFF）。選んだグループがある国は印と札が黄色になり、印の中に選んだ数が出る。地図の下に混ぜているグループの一覧、`clear` で全 OFF。全 OFF でシステム停止。
- **COMMON ⇄ UNIQUE**（v0.5.0、パラメータ `mixFocus`、名前 `Terrain Common/Unique`、-1〜+1、既定 0）: 地図の下のフェーダー。混ぜ方を 1 本で変える。
  地形の暗い（低い）所はボールが落ち着く谷＝そのグループが好むリズム。
  - 中央（0）: 今までどおりの等重み平均。
  - 左端（COMMON, -1）: 画素ごとの**最大値**。谷は選んだ**全グループに谷がある所だけ**残る＝どこの地域でも見られる比率が強調される。
  - 右端（UNIQUE, +1）: **平均 + 2 ×（平均 − 最大値）**。平均の山と谷はそのまま残し、一部のグループにしかない谷（平均 − 最大値が負の所）を深く掘る。全グループが共有する谷は相対的に浅くなる＝その地域の固有性が強調される。最初の案（平均 − 最大値だけ）はグループが一致する所が全部平らになったので、こちらにした。
  - 途中の値は平均と各端の線形補間。COMMON は平均と同じ高さの範囲（最小〜最大）に、UNIQUE は平均と同じ平均値・標準偏差に合わせるので、起伏の大きさ（ボールの動きの激しさ）はおよそ変わらない。変化は地形の切り替えと同じく約 0.55 秒でなめらかに移る。
  - グループが 1 つだけ（または同じ地形だけ）のときは効果がない（フェーダーが薄く表示される）。ダブルクリックで中央に戻る。
- **ORBIT**: Tempo Sync（1 周の長さを 1/32〜16 bars の音符で選ぶ。T=3連、D=付点。再生位置に位相を合わせる）/ Free（秒）。
- **MIDI OUT**: 角ボタン 1–3 を選んで鍵盤をクリックするとノートを割り当て。Velocity / Length / Channel。
- 3D ビュー: ドラッグで回転、ホイールでズーム、ダブルクリックで TD のカメラ位置に戻る。
  v0.5.0 から地形の上に等高線を引く。地は TD と同じ白黒（h²）のまま。高さを今の地形の最小〜最大に合わせて 12 段に分け、4 本ごとに太い主曲線。線は暗い地では明るく、明るい地では暗く引く。線の太さは地形の傾きで割って決めるので、急な所でも細いまま。

## パラメータ ID の変更（v0.4.0）と古いプロジェクト
v0.3.x までの地形パラメータ `country0`〜`country14`（国の ON/OFF、名前 `Terrain <国>`）と `variant0`〜`variant14`（国ごとのグループ選択、名前 `<国> Group`）は**廃止**した。
代わりにグループごとの ON/OFF `grp_<国>_<グループ>`（例: `grp_Japan_WM`, `grp_US_NYCNM`, `grp_Bolivia_TsimaneNM`。名前は `Terrain Japan WM` など）が 39 個ある。

- **保存状態**: v0.3.x 以前で保存したプロジェクト/プリセットは読み込み時に変換される。ON だった国それぞれについて、そのとき選ばれていたグループ 1 つが ON になる（OFF の国は全グループ OFF）。地形以外のパラメータはそのまま。変換は `migrateLegacyState`（`Source/PluginProcessor.cpp`）で、`TriMixTest` が確かめている。保存し直すと新しい形式になる。
- **DAW のオートメーション**: JUCE はパラメータ ID の文字列から VST3/AU のパラメータ番号を作るので、古い `Terrain <国>` / `<国> Group` のオートメーションやコントローラー割り当ては新しいパラメータにつながらない（DAW によっては「見つからないパラメータ」として残るか消える）。プロジェクトの読み込み自体は落ちない。必要なら新しい `Terrain <国> <グループ>` で書き直す。
- パラメータの総数は 15 + 13 から 39 に変わった。
- v0.5.0 で `mixFocus` が 1 つ増えた。これを持たない v0.4.x 以前の保存状態は 0（等重み平均）で読み込まれ、以前と同じ地形になる。

## テスト
- `Tests/EngineTest.cpp` と `Tests/reference_td.py`: 移植エンジンと TD の Python を同じ地形で比較（ボールの物理のみ一致。orbit の区間は v0.3.0 で TD と異なる）。
- `Tests/MappingTest.cpp`: ボールの位置 → リズムの対応を Jacoby の三角形と照合。
- `TriMixTest`: 39 グループのパラメータ、同じ国の複数グループの等重み混合（物理地形が平均に収束すること）、全 OFF で停止、v0.3 の保存状態の変換、v0.4 の保存状態の往復、COMMON/UNIQUE（独立に計算した COMMON・UNIQUE の地形に収束するか、UNIQUE の起伏（標準偏差）が平均と同じか、1 グループでは効かないか、保存の往復、`mixFocus` の無い古い状態が 0 になるか）。
- `TriEditorSnapshot <出力フォルダ>`: エディタを画面外で PNG にし、地図上のグループと国名のクリックで選択が正しく変わるかを確かめる（OpenGL の 3D ビューは写らない）。日本 WM + ボツワナ Etsha-LM の COMMON / 平均 / UNIQUE の地形も `terrain_focus_*.png` に書き出す。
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
各国の印の位置（緯度経度）は `TerrainCatalog.h` の `lat` / `lon`。国のおおよその内側の点で、調査地そのものではない。隣どうしが重ならないよう少しずらしている（ナミビア/ボツワナ、ブルガリア/トルコ、韓国/日本）。

## 世界地図の出典
地形選択の世界地図の輪郭は **Natural Earth** の 1:110m「Land」（`ne_110m_land`、パブリックドメイン）を簡略化したもの。
https://www.naturalearthdata.com/downloads/110m-physical-vectors/110m-land/ （GeoJSON は https://github.com/nvkelso/natural-earth-vector の `geojson/ne_110m_land.geojson`）
`packaging/make_worldmap.py` が Douglas–Peucker（0.5°）で簡略化し、小さな島（4 平方度未満）と南極を除いて `Source/WorldMap.h` に埋め込む。
```bash
python3 -I packaging/make_worldmap.py ne_110m_land.geojson > Source/WorldMap.h
```
利用条件: https://www.naturalearthdata.com/about/terms-of-use/ （パブリックドメイン。クレジット表記は不要だが、ここに記す）
