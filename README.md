# ou-classic-kit

[OpenUtau](https://github.com/openutau/OpenUtau) の CLASSIC レンダラーの計算を C++ に移植し、Swift Package と WebAssembly から使えるようにしたものです。非公式で、OpenUtau の開発者とは関係ありません。自分のプロジェクトで使うために置いているもので、サポートや互換性の約束はありません。

今あるもの:

- wavtool の `simple`、`convergence`、`coalesce`（`COuWavtool`）

これから入れるもの:

- resampler の Hifisampler のうち、ニューラルボコーダーの前後の計算。モデルと、それを動かす部分は含めない。この部分のライセンスは Apache License 2.0 にして、別のターゲットに分ける

## 使い方

- Swift: `COuWavtool` を依存に加える。関数は [ou_wavtool.h](Sources/COuWavtool/include/ou_wavtool.h) にある。
- WebAssembly: `wasm/ou-classic.wasm` を使う。同じ関数と `malloc` / `free` を公開している。呼び方の例は [wasm/test.mjs](wasm/test.mjs)。

音符を順に `OuWavtoolAdd` へ渡し、最後に `OuWavtoolFinish` を呼ぶと、1 フレーズ分の音ができる。resampler の出力は、先に `OuQuantize` で 16 ビットの値に丸めておく。

## 確かめ方

```
swift test
ZIG="python3 -m ziglang" wasm/build.sh   # wasm を作り直す（pip install ziglang==0.17.1）
node wasm/test.mjs
```

C++ を変えたら `swift test --sanitize address` と `--sanitize thread` でも回し、wasm を作り直して一緒に commit する。テストに使うフレーズは計算で作ったもので、音源は使っていない。

CPU と wasm の間では、`coalesce` の結果が丸め誤差の範囲で違うことがある（指数や対数の関数が別の実装のため）。ほかの 2 つは同じになる。

## ライセンス

[MIT](LICENSE) と、[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にある各ソフトウェアのものです。ビルドしたものを配るときは、`THIRD_PARTY_NOTICES.md` の内容（wasm では `wasm/licenses` も）を添えてください。
