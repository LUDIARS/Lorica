# byte_view の先頭位置と絶対オフセットの整数読み出し {#SPEC-LR-VIEW-READ}

`Lorica::boundary` のヘッダだけの追加。`byte_view` に先頭位置の取得と、絶対オフセットを指定したエンディアン付きの整数読み出しを足し、`byte_reader` に絶対位置への移動 (`seek`) を足す。契約の ID は [security contracts](security-contracts.md) の LR-VIEW-03 と LR-READ-02。

## 目的

Exif の TIFF IFD や HEIC の箱のように、データの中に書かれたオフセットで飛び回る形式を、ポインタ演算と `memcpy` を使わずに読むため。

これまでの `byte_view` は `at()` で 1 バイトずつしか読めず、先頭ポインタも返さなかった。TIFF の 2・4 バイト値を読むたびに `subview` と `at` で組み立てるか、元の `std::span` から `byte_reader` を作り直して `skip(offset)` する必要があった。`byte_reader` は前へ進むだけで、記録されたオフセットへ戻れなかった。また SHA-256 のようにポインタと長さを取る API に渡すには、ビューを作った元の `std::span` を別に持ち回る必要があった。

## 呼び出し元

Aedilis の C++ 移行の段階 0 の L1 (`Aedilis/spec/feature/cpp-migration/stage0-portus.md`)。不足 L-1 (`lib-lorica.md` 10 章) を解消する。使うのは段階 5 のチェックイン (`checkin.md` 7.9 と 10 章):

- `cpp/src/checkin/exif/tiff.cpp`: TIFF ヘッダの `II`/`MM` で決まるバイト順で、IFD の件数 (u16)・エントリ (u16, u16, u32, u32)・RATIONAL (u32 × 2) を絶対オフセットで読む。
- `cpp/src/checkin/exif/heic.cpp`: 箱の長さ (BE u32、`size == 1` の BE u64)、`iinf`・`infe`・`iloc` の BE u16/u32/u64 を写真全体 `B` に対する絶対オフセットで読む。
- 写真の使い回し検知の SHA-256 (Portus の crypto) へ、写真のビューの `data()` と `size()` を渡す。

## API

`<lorica/byte_order.hpp>` (C++17、`<lorica/byte_view.hpp>` が含む):

```cpp
namespace lorica {
enum class byte_order : unsigned char { big_endian, little_endian };
}
```

`<lorica/byte_view.hpp>` (C++17) に足したもの:

```cpp
class byte_view final {
public:
    [[nodiscard]] constexpr const std::byte* data() const noexcept;
    template<class T>   // T: bool と文字型を除く cv 修飾の無い符号なし整数型
    [[nodiscard]] constexpr std::optional<T> read(std::size_t offset, byte_order order) const noexcept;
    template<class T>
    [[nodiscard]] constexpr std::optional<T> read_big_endian(std::size_t offset) const noexcept;
    template<class T>
    [[nodiscard]] constexpr std::optional<T> read_little_endian(std::size_t offset) const noexcept;
    // make / size / at / subview は変更なし
};
```

`<lorica/byte_reader.hpp>` (C++20) に足したもの:

```cpp
class byte_reader final {
public:
    [[nodiscard]] constexpr bool seek(std::size_t position) noexcept;
    // 既存のメンバは変更なし
};
```

### `data()`

- ビューの先頭バイトを指すポインタを返す。`subview(offset, length)` のビューでは元の先頭から `offset` 進んだ位置 (長さ 0 の末尾のビューでは末尾の次)。
- `byte_view::make(nullptr, 0, ...)` で作った空のビューだけが null を返す。
- ポインタを通した読み出しは検査されない。`size()` 未満の添字だけを使う。C++20 では `std::span<const std::byte>(view.data(), view.size())` で span にできる。
- 寿命の前提は従来どおり: 呼び出し側が生きている連続領域の本当の大きさを渡し、ビューとポインタを使い終わるまでその領域を変えない。ポインタの妥当性・解放済み・型の取り違えは検査しない。

### `read<T>` / `read_big_endian<T>` / `read_little_endian<T>`

- ビューの先頭から `offset` バイト目に `order` の順で格納された `sizeof(T)` バイトの符号なし整数を返す。ホストのバイト順やアラインメントに依らず、1 バイトずつ組み立てる。
- `[offset, offset + sizeof(T))` がビューの内側にあるときだけ値を返す。判定は `contains_range(size(), offset, sizeof(T))` (`offset <= size && sizeof(T) <= size - offset`) で、`offset + sizeof(T)` の和を作らないので、`SIZE_MAX` 付近の巨大なオフセットでも桁あふれしない。
- 境界はビューの `size()` で、背後のバッファではない。`subview` で切り出したビューの外にある後続バイトは、元の領域に在っても読まない。
- `byte_order` を実行時の値で渡せるので、TIFF のようにデータがバイト順を宣言する形式で 1 つの関数を使い回せる。
- `T` は `std::uint8_t`〜`std::uint64_t` などの符号なし整数型。`bool`・`char`・`wchar_t`・`char8_t`・`char16_t`・`char32_t`・符号付き整数・cv 修飾型・浮動小数点・`std::byte` は多重定義の候補に入らない (SFINAE。呼び出しはコンパイルできない)。符号付きを除くのは、C++17 では符号なしから符号付きへの範囲外の変換が処理系定義だから。符号付きが要る呼び出し側は `narrow` などで自分で変換する。
- `constexpr`・`noexcept`。確保しない。状態を持たない。

### `byte_reader::seek`

- カーソルを span の先頭から数えた `position` へ動かす。前にも後ろにも動ける。
- `position == size()` (末尾) は有効な位置。`position > size()` なら `false` を返し、カーソルは動かない。
- 他のメンバと同じく 1 つの読み手は 1 スレッドで使う。

### 内部の共有

整数の組み立ては `lorica::detail::assemble_unsigned` (`byte_order.hpp`) にまとめ、`byte_view` の読み出しと `byte_reader` の 1 バイトずつの経路 (C++20、または `std::byteswap` の無い環境) が同じ関数を使う。`byte_reader` は span を添字で渡すので、標準ライブラリの堅牢化された範囲検査は 1 バイトごとに残る。C++23 の `byte_reader` は従来どおり `std::byteswap` の経路を使い、結果は同じ。

## 上限

- 読み出し 1 回の幅は `sizeof(T)` (最大 8 バイト)。読み出しも `seek` もバッファを確保しない。
- オフセットに上限は無い (任意の `size_t`)。範囲の外は空になるだけで、計算は桁あふれしない。
- ビューそのものの上限は従来どおり `make` の `maximum`、要求ごとの量は `input_budget` で呼び出し側が持つ。IFD の件数や `iloc` の item 数などデータ由来の繰り返し回数は、Lorica ではなく呼び出し側が `input_budget::consume` で計上する。
- データ由来のオフセットに定数を足すとき (`at + 8` など) は、呼び出し側が `checked_add` で和を作るか、`read` の範囲判定に任せられる形 (足す前の値をそのまま渡す) にする。

## 失敗時の振る舞い

- 範囲外の読み出しは空の `std::optional` を返し、背後のメモリを読まない (LR-VIEW-02 と同じ)。定数式の中で範囲外を読めばコンパイルできないので、テストはこれをコンパイル時に確かめる。
- 範囲外の `seek` は `false` を返し、カーソルを変えない (LR-READ-02)。
- 例外も abort も使わない。期待される不正入力 (切れたファイル、壊れたオフセット) は値で返し、呼び出し側が「Exif なし」などに写す。

## できないこと

- ポインタの妥当性・寿命・由来は検査しない。`data()` を通した読み書きは検査の外。
- `byte_view` の読み出しは生ポインタの添字でバイトを読む。守りは読む前の `contains_range` (LR-VIEW-03) だけで、`byte_reader` の span の添字のような、堅牢化された標準ライブラリの 1 バイトごとの範囲検査は掛からない。`make` に渡した大きさが本当の大きさであることは、従来どおり呼び出し側の前提。
- 符号付き整数・浮動小数点・可変長整数は読まない。
- `byte_view` はビューを共有して並行に読めるが (安全な公開の後)、背後のバイトを並行に書き換えてはならない。`byte_reader` はスレッド安全ではない。

## 互換性

既存の API と結果は変わらない。`byte_reader` の 1 バイトずつの経路を共有関数へ置き換えたが、既存の振る舞いのテスト (`reader`・`reader_wide`) の期待値は変えていない。`byte_view.hpp` は `byte_order.hpp` と `<type_traits>` を新たに含む。

Lorica 自身のソースの形を固定している解析のテストは、ヘッダが変わったので期待値を更新した (振る舞いの変更ではない):

- `lorica.analysis.extract` (`tests/analysis/test_extract.py` の `SELF_EXPECTED`): `include/lorica/byte_order.hpp` の `lorica::detail::assemble_unsigned` を追加。`byte_view.hpp` に `data`・`read`・`read_big_endian`・`read_little_endian` を、`byte_reader.hpp` の `skip` の後に `seek` を、ソースの順で追加。
- `lorica.analysis.complexity` (`tests/analysis/test_complexity.py` の `LORICA_CYCLOMATIC`): `lorica::byte_reader::shifted` を 4 (for、?:、?:) から 2 (?:) へ。ループと 2 つの `?:` は `assemble_unsigned` へ移ったので、`lorica::detail::assemble_unsigned` を 4 (for、?:、?:) で、新しい `lorica::byte_view::read` を 2 (if) で手数えの値として追加。

## テスト

| テスト | 内容 |
| --- | --- |
| `lorica.boundary`、`lorica.boundary.cxx23` (`tests/boundary.cpp`) | C++17 と C++23。3 バイトちょうどの定数配列のビューで、範囲外の読み出しが空であることを `static_assert` で確かめる (読めばコンパイルできない)。`data()` が元の先頭・`subview` の位置・空のビューの null を返すこと。読めない型 (bool、文字型、符号付き、cv 修飾、float、`std::byte`) が多重定義の候補に入らないこと。TIFF ヘッダ形の 16 バイトで 1・2・4・8 バイトの両順、整列していない位置、実行時のバイト順、末尾ちょうどと 1 バイト先、`SIZE_MAX` 付近のオフセット、`subview` の外の後続バイトを読まないこと、空のビュー。同じ関数を定数式と実行時の両方で評価する。実行時はバイトを `volatile` の配列に通してから読むので、最適化で定数に畳まれず、コンパイルされたコードの経路を通る。`byte_view` の読み出しは生ポインタの添字で読み、守りは `contains_range` (LR-VIEW-03) だけなので、この実行時の評価に堅牢化された標準ライブラリの 1 バイトごとの検査は掛からない |
| `lorica.checked.cxx20`、`lorica.checked.cxx23` (`tests/checked.cpp`) | `seek` の前後移動・末尾・末尾の先・`SIZE_MAX`・既定構築の読み手、`seek` 後の長さ付き欄。全オフセット・全幅・両順で `byte_view` の読み出しと `byte_reader` の読み出しが一致すること (C++23 では `std::byteswap` の経路と比べる) |
| `lorica.analysis.extract`、`lorica.analysis.complexity` (`tests/analysis/`) | Lorica 自身のヘッダの関数の一覧と手数えの循環的複雑度。新しい `byte_order.hpp` と追加したメンバを含めた期待値 (上の互換性を参照) |
| `lorica_boundary_fuzz` (`tests/fuzz_boundary.cpp`、Linux Clang で `-DLORICA_BUILD_FUZZER=ON`) | 任意のオフセットで 4 バイトの両順の読み出しが、範囲の内側でだけ値を返し、その値が生の入力バイトから独立に組んだ値と一致すること |

記録 (2026-12-10): Windows MSVC 19.52 x64 (Visual Studio 2026) の Release で、`-DLORICA_BUILD_TESTS=ON` の全ターゲットのビルドが通った (上の `static_assert` はこのコンパイルで評価済み)。変更したテストは `/W4` でも警告 0 件。Clang 22 のフロントエンド (clang-tidy、MSVC STL) で `-Wall -Wextra -Wconversion -Wsign-conversion -Wshadow -Wpedantic` の警告 0 件。**CTest と各テストの実行、Linux GCC/Clang のビルド、fuzz は未実行** (実行の許可待ち)。

記録 (2026-12-10、レビュー対応): 同じ MSVC 19.52 x64 Release で `-DLORICA_BUILD_TESTS=ON` の全ターゲットを作り直して通過。`tests/boundary.cpp` は `/W4 /permissive-` で C++17 と C++latest のどちらも警告 0 件。解析のテストの期待値 (互換性を参照) は抽出器と複雑度の規則 (`tools/lorica_analysis/extract.py`・`complexity.py`) から手で数えて直し、Python の構文解析だけ確かめた。**`lorica.analysis.*` も未実行**。
