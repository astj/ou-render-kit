# ou-classic-kit

[OpenUtau](https://github.com/openutau/OpenUtau) の CLASSIC レンダラーの計算を C++ に移植し、Swift Package と WebAssembly から使えるようにするものです。非公式で、OpenUtau の開発者とは関係ありません。自分のプロジェクトで使うために置いているもので、サポートや互換性の約束はありません。

まだ作り始めたところで、使えるものはありません。次の 2 つを入れる予定です。

- wavtool（`simple`、`convergence`、`coalesce`）
- resampler の Hifisampler のうち、ニューラルボコーダーの前後の計算。モデルと、それを動かす部分は含めない

ライセンスは [MIT](LICENSE) です。Hifisampler の部分は Apache License 2.0 にします。
