# worldline-kit

[OpenUtau](https://github.com/openutau/OpenUtau) の歌声合成エンジン worldline（`cpp/worldline`）を、Swift Package と WebAssembly から使えるようにしたものです。非公式で、OpenUtau の開発者とは関係ありません。自分のプロジェクトで使うために置いているもので、サポートや互換性の約束はありません。

本家のコードをほぼそのまま使っています（コミット `edd6c4a`）。大きな違いは次の 2 つで、すべての変更点は [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にあります。

- 本家が使う `spline.h` は GPL なので、自作の実装に置き換えた。**本家のコードを更新するときも、このファイルを入れないこと。**
- 乱数の状態をスレッドごとに持ち、並列に合成できるようにした。

使い方:

- Swift: `CWorldline` を依存に加える。関数は `Sources/CWorldline/include/cworldline.h` にある。
- Swift で、倍音と雑音を分けるネットワーク（hnsep）の前後の計算も使うとき: `CSeparation` を依存に加える。関数は `Sources/CSeparation/include/cseparation.h` にある。OpenUtau の C# のコードを C++ に移植したもので、WORLDLINE-R1.1 と Hifisampler が使う。モデルと、それを動かす部分は入っていない。
- Swift で、素材を分析して切り貼りし、フレーズをまとめて合成するとき: `CPhrase` を依存に加える。関数は `Sources/CPhrase/include/cphrase.h` にある。OpenUtau の WORLDLINE-R / R1.1 の、使う範囲の決定・伸縮・クロスフェードと、時間変化のカーブと音量の適用を C++ に移植したもの。
- WebAssembly: `wasm/worldline.wasm` を使う。同じ関数と `malloc` / `free` を公開している。`wasm/build.sh` で作り直せる。
- `swift test`、`node wasm/test-separation.mjs`、`node wasm/test-phrase.mjs` で、`CSeparation` と `CPhrase` を確かめる。
- `node wasm/compare.mjs <OpenUtau のフォルダ>` で、合成の出力が本家の wasm と一致することを確かめる。

ライセンスは [MIT](LICENSE)（自作の部分）と、[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) にある各ソフトウェアのものです。ビルドしたものを配るときは、`THIRD_PARTY_NOTICES.md` の内容（wasm では `wasm/licenses` も）を添えてください。
