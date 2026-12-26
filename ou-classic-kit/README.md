# ou-classic-kit

[OpenUtau](https://github.com/openutau/OpenUtau) の CLASSIC レンダラーの計算を C++ に移植し、Swift Package と WebAssembly から使えるようにしたものです。非公式で、OpenUtau の開発者とは関係ありません。自分のプロジェクトで使うために置いているもので、サポートや互換性の約束はありません。

入っているもの:

| ターゲット | 中身 | ライセンス |
|---|---|---|
| `COuWavtool` | wavtool の `simple`、`convergence`、`coalesce` | MIT |
| `COuHifisampler` | resampler の Hifisampler のうち、ニューラルネットワークの前後の計算 | Apache License 2.0 |

ニューラルネットワーク（ボコーダーの pc-nsf-hifigan と、倍音を分ける hnsep）は、モデルも、それを動かす部分も入っていません。使う側で動かします。

## 使い方

- Swift: 使うターゲットを依存に加える。関数は [ou_wavtool.h](Sources/COuWavtool/include/ou_wavtool.h) と [ou_hifisampler.h](Sources/COuHifisampler/include/ou_hifisampler.h) にある。
- WebAssembly: `wasm/ou-classic.wasm` を使う。両方の関数と `malloc` / `free` を公開している。呼び方の例は [wasm/test.mjs](wasm/test.mjs)。

wavtool は、音符を順に `OuWavtoolAdd` へ渡し、最後に `OuWavtoolFinish` を呼ぶと、1 フレーズ分の音ができる。resampler の出力は、先に `OuQuantize` で 16 ビットの値に丸めておく。

Hifisampler は、`OuHifisamplerCreate` で作ったメルスペクトログラムとピッチをボコーダーに渡し、返ってきた波形を `OuHifisamplerAddWaveform` へ渡して、`OuHifisamplerFinish` を呼ぶと、1 音ができる。長い音は何回かに分かれる。録音の一部だけを渡すこともできる。

本家の Hifisampler との違い:

- 表情（gender、tension、breathiness、voicing）は、カーブのほかに、音符ごとの値も指定でき、両方は足し合わせる。
- `e`、`A` はない。
- 長い音は、分けてボコーダーに渡す。分けない指定もできる。
- tension で倍音の大きさを読む位置は、一番大きいビンの隣までにする。
- 足す雑音は、種が同じならいつも同じ。

## 確かめ方

```
swift test
ZIG="python3 -m ziglang" wasm/build.sh   # wasm を作り直す（pip install ziglang==0.17.1）
node wasm/test.mjs
```

C++ を変えたら `swift test --sanitize address` と `--sanitize thread` でも回し（Linux の `address` は XCTest 自身のリークを報告するので、`ASAN_OPTIONS=detect_leaks=0` を付ける）、wasm を作り直して一緒に commit する。テストに使う音は計算で作ったもので、音源は使っていない。

CPU と wasm の間では、`coalesce` と Hifisampler の結果が丸め誤差の範囲で違うことがある（指数や対数の関数が別の実装のため）。`simple` と `convergence` は同じになる。

## ライセンス

`Sources/COuHifisampler` は [Apache License 2.0](Sources/COuHifisampler/LICENSE)、ほかは [MIT](LICENSE) です。元にしたソフトウェアは [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にあります。ビルドしたものを配るときは、`THIRD_PARTY_NOTICES.md` の内容（Hifisampler を使うときはその LICENSE、wasm では両方と `wasm/licenses` も）を添えてください。
