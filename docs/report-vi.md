# Báo cáo Project 1 — Mini Archive Manager

## 1. Giới thiệu

Nén dữ liệu giảm kích thước thông tin bằng cách loại bỏ dư thừa. Nó chia thành hai loại: nén *mất dữ liệu* (JPEG, MP3) vứt bỏ phần thông tin giác quan người chấp nhận mất, còn nén *không mất dữ liệu* tái tạo đúng từng byte gốc — yêu cầu bắt buộc cho lưu trữ, mã nguồn và tài liệu. Đồ án này thuộc loại không mất dữ liệu.

Hai họ kỹ thuật không mất dữ liệu thống trị:

- **Entropy coding** khai thác tần suất không đều của symbol. Lý thuyết thông tin (Shannon, 1948) gắn lượng thông tin của một symbol với độ hiếm của nó; mã tối ưu cho symbol hay gặp từ code ngắn hơn. Mã Morse là tiền thân quen thuộc; Huffman coding (Huffman, 1952) là cách dựng mã tiền tố tối ưu kinh điển, còn arithmetic coding (thập niên 1970–80) tinh chỉnh xa hơn.
- **Dictionary coding** khai thác các chuỗi lặp. Thay vì mã hóa từng byte, bộ mã hóa thay một đoạn dữ liệu lặp lại bằng tham chiếu đến lần xuất hiện trước đó. Công trình nền là LZ77 (Lempel & Ziv, 1977), cửa sổ trượt của nó kiêm luôn vai trò từ điển; hậu duệ LZ78 và biến thể LZW dựng từ điển tường minh, được dùng trong Unix `compress` và GIF.

**DEFLATE**, chuẩn hóa trong RFC 1951 do Phil Katz tạo ra cho PKZIP đầu thập niên 1990, kết hợp một đại diện của mỗi họ: LZ77 loại bỏ chuỗi lặp, Huffman nén kết quả. Nó trở thành chuẩn de facto của nén đa dụng — `.zip`, gzip, PNG và vô số giao thức dựa vào nó. Sự thành công đến từ một sự cân bằng đã bền theo thời gian: tỉ lệ nén khá, giải mã nhanh, bộ nhớ tối thiểu, và không vướng bằng sáng chế.

Các thuật toán sau này đẩy biên giới về cả hai hướng: LZ4 và Snappy cho tốc độ thô, Brotli và zstd (2016) cho tỉ lệ tốt hơn ở tốc độ tương đương. Dù vậy, DEFLATE vẫn là định dạng nén được cài đặt rộng rãi nhất thế giới, và cấu trúc của nó — front-end LZ77 tham lam trên back-end Huffman — là ví dụ giáo khoa chuẩn mực cho lĩnh vực. Vì vậy nó là mục tiêu tự nhiên của đồ án này.

**Mini Archive Manager** (`marc`) là công cụ dòng lệnh viết bằng **C++20**, cài đặt từ đầu một pipeline nén dữ liệu theo phong cách **DEFLATE**: **LZ77** tìm các chuỗi lặp, sau đó **mã hóa Huffman** mã hóa dòng token thu được. Kết quả được lưu trong định dạng lưu trữ riêng của đồ án — **MARC** — và không nhằm tương thích với luồng RFC 1951 (gzip/zlib).

Mục tiêu của đồ án:

- Hiểu và tự cài đặt hai thuật toán nén nền tảng (LZ77, Huffman) thay vì dùng thư viện sẵn.
- Xây dựng một chương trình lưu trữ hoàn chỉnh: tạo, liệt kê, giải nén nhiều file.
- Đảm bảo tính đúng đắn: giải nén cho ra đúng từng byte gốc, có kiểm thử tự động.

Phạm vi và giới hạn chính:

- Mỗi file nén/giải nén độc lập theo **khối 1 MiB**; toàn bộ archive chứa tối đa **1 TiB dữ liệu giải nén**, tối đa **4.096 entry**, tên file tối đa 255 byte.
- Nếu mã hóa làm dữ liệu lớn hơn gốc, chương trình tự động fallback sang **Store** (không nén).
- Định dạng không có checksum, nên hư hỏng vẫn tạo ra luồng codec hợp lệ có thể không bị phát hiện.

Cách dùng chính:

```sh
./build/marc -cf files.marc notes.txt data.csv   # tạo archive
./build/marc -tvf files.marc                     # liệt kê kèm tỉ lệ nén
./build/marc -xf files.marc -C extracted         # giải nén vào thư mục
```

## 2. Cơ sở lý thuyết

### 2.1. DEFLATE

DEFLATE là định dạng nén không mất dữ liệu được chuẩn hóa trong RFC 1951, dùng bởi gzip, zlib và PNG. Đó không phải một thuật toán đơn lẻ mà là **pipeline hai giai đoạn**: một lược đồ từ điển loại bỏ các chuỗi byte lặp, tiếp theo là bộ mã hóa entropy loại bỏ dư thừa thống kê của phần còn lại.

1. **Giai đoạn 1 — LZ77**: thay các chuỗi byte lặp lại bằng tham chiếu (khoảng cách, độ dài), loại bỏ dư thừa *vị trí*.
2. **Giai đoạn 2 — Huffman coding**: mã hóa các symbol còn lại bằng mã tiền tố biến dài, gán ít bit hơn cho symbol xuất hiện thường xuyên hơn, loại bỏ dư thừa *tần suất*.

Hai giai đoạn bổ trợ nhau: LZ77 chỉ có lợi khi dữ liệu chứa các chuỗi lặp dài, còn Huffman có lợi trên hầu mọi phân bố byte không đều. Sự kết hợp của chúng giúp DEFLATE hiệu quả trên văn bản, dữ liệu có cấu trúc và dữ liệu nhị phân.

Luồng DEFLATE là chuỗi các **khối (block)**, mỗi khối được giải mã độc lập theo một chế độ mã hóa riêng:

- **Khối stored** — sao chép nguyên vẹn; dùng khi dữ liệu không nén được.
- **Khối fixed Huffman** — bảng mã thỏa thuận sẵn; chi phí đầu ra thấp, tỉ lệ nén khiêm tốn.
- **Khối dynamic Huffman** — chính bảng mã được truyền ở dạng gọn; tỉ lệ nén tốt nhất, header hơi lớn hơn.

Bộ mã hóa có thể chọn chế độ khác nhau cho từng khối và thường chia nhỏ dữ liệu lớn để quyết định thích nghi có thể thay đổi theo thống kê dữ liệu.

Trong một khối Huffman, RFC 1951 duy trì **hai cây mã**: một trên bảng chữ cái literal/length (0–285) và một trên bảng chữ cái khoảng cách (0–29), nhờ đó mỗi bảng được tinh chỉnh độc lập. Cả hai cây được truyền dưới dạng độ dài mã canonical (chuẩn hóa) thay vì cây tường minh.

Đồ án này giữ nguyên cấu trúc pipeline nhưng đơn giản hóa giai đoạn hai: một cây Huffman duy nhất trên một dòng token LZ77 được tuần tự hóa, bảng tần suất được truyền trực tiếp (xem mục 3). Cấu trúc lõi của DEFLATE — mã hóa từ điển rồi entropy coding — vẫn được bảo toàn, trong khi định dạng đủ nhỏ để tự cài đặt và kiểm chứng.

### 2.2. LZ77

LZ77 khai thác việc hầu hết dữ liệu thực tế lặp lại ở vùng lân cận. Bộ mã hóa giữ một **cửa sổ trượt** (sliding window) các byte đã phát ra và quét dữ liệu từ trái sang phải. Tại mỗi vị trí, nó tìm match dài nhất trong cửa sổ:

- Nếu tồn tại match đủ dài, phát ra một cặp **(khoảng cách, độ dài)**: khoảng cách là độ lùi về phía trước của lần xuất hiện cũ, độ dài là số byte được bao phủ.
- Ngược lại, phát ra một **literal**: byte hiện tại nguyên dạng.

Ở phía giải mã, bộ giải nén chỉ cần cửa sổ mà nó vừa dựng lại: một match được phát lại bằng cách copy `length` byte bắt đầu từ `distance` byte lùi lại. Điều này khiến giải mã cực kỳ rẻ.

Các tham số điển hình — cũng là tham số của đồ án — là cửa sổ 32 KiB (khoảng cách vừa khít 15 bit) và độ dài match 3–258 byte (vừa một byte sau khi trừ độ dài tối thiểu 3).

**Match chồng lấn.** Nguồn của match được đọc *trong lúc đang được ghi*: phép copy ở bộ giải mã tiến từng byte một, nên match có khoảng cách nhỏ hơn độ dài là hợp lệ và xác định rõ ràng. Ví dụ kinh điển là dãy một byte lặp lại được mã hóa bằng (khoảng cách = 1, độ dài = n): mỗi byte được copy lập tức trở thành nguồn cho byte kế tiếp. Bất kỳ cách mã hóa nào không diễn đạt được dạng này đều cần một lược đồ run-length riêng; match chồng lấn gộp trường hợp đó vào cùng một cơ chế.

**Bài toán tìm match.** Tìm kiếm ngây thơ so sánh vị trí hiện tại với mọi vị trí trong cửa sổ, tốn O(n·w) — thực tế là bậc hai với w = 32 KiB. Các bộ mã hóa thực dụng tăng tốc bằng một chỉ mục trên cửa sổ:

- **Hash chain**: băm vài byte đầu tại mỗi vị trí; mọi vị trí có cùng hash được nối thành chuỗi từ mới nhất đến cũ nhất. Quá trình tìm kiếm đi theo chuỗi, nên chỉ những vị trí thực sự có chung 3-byte tiền tố mới được so sánh, và có thể cắt sớm sau số ứng viên giới hạn.
- **Cây nhị phân / bảng băm**: các phương án của bộ mã hóa nhanh hơn như zlib; đảm bảo tiệm cận tốt hơn đổi lấy cơ chế sổ sách phức tạp hơn.

Mọi lược đồ chỉ mục cùng chia sẻ một tính chất: trong thực tế chỉ những vị trí *mới nhất* mới đáng so sánh, nên việc tìm kiếm có thể bị cắt (độ sâu chuỗi tối đa) với hầu như không mất tỉ lệ nén.

**Tuần tự hóa token.** Dòng token — literal xen kẽ match — vẫn cần một cách mã hóa gọn. LZ77 thường được tuần tự hóa bằng cơ chế cờ: mỗi bit cho biết mục tiếp theo là byte literal hay cặp (khoảng cách, độ dài). Gom, ví dụ, 8 token trên mỗi byte cờ giữ chi phí cờ ở mức 1 bit/token, và các trường độ dài cố định (khoảng cách 2 byte, độ dài lệch 1 byte) khiến luồng dễ phân tích — việc mà Huffman (mục 2.3) sau đó nén thêm.

### 2.3. Huffman coding

Mã độ dài cố định tốn cùng số bit cho mỗi symbol bất kể tần suất. **Mã độ dài biến đổi** gán từ code ngắn cho symbol hay gặp và dài hơn cho symbol hiếm, giảm độ dài trung bình.

Ràng buộc khiến điều này khả thi là **tính chất tiền tố**: không từ code nào là tiền tố của từ code khác. Với tính chất đó, bộ giải mã có thể phân tích luồng bit tham lam từ trái sang phải mà không cần dấu phân cách, không mơ hồ. Mã Morse vi phạm tính chất này (cần khoảng dừng giữa các chữ); mã Huffman thỏa mãn nó nhờ cấu trúc.

**Tính tối ưu.** Thuật toán Huffman xây dựng mã tiền tố tối ưu cho một phân bố symbol đã biết: trong mọi mã tiền tố, mã thu được có tổng độ dài mã hóa nhỏ nhất cho các tần suất đó. Cách dựng:

1. Tạo một lá cho mỗi symbol, trọng số là tần suất; đưa tất cả vào min-heap.
2. Lấy hai node trọng số thấp nhất, ghép chúng dưới một node nội bộ mới có trọng số bằng tổng, đưa lại vào heap.
3. Lặp cho đến khi còn một node — gốc của cây mã.

Mỗi bước ghép kết dính hai mục hiếm nhất, chúng lọt sâu nhất trong cây và nhận mã dài nhất. Chi phí của một lá là độ sâu của nó, nên tổng chi phí bằng tổng mọi trọng số ghép — lập luận hoán vị của Huffman chứng minh giá trị đó là nhỏ nhất. Kết quả cần nhiều nhất ⌈log₂(1/p)⌉ + 1 bit cho symbol xác suất p, nằm trong khoảng một bit so với cận dưới entropy cho mỗi symbol.

**Dựng và đi qua cây.** Cây dựng từ dưới lên, mã được đọc từ trên xuống: đường đi từ gốc đến mỗi lá chính là từ code của symbol đó. Theo quy ước một nhánh (ví dụ trái) là bit 0 và nhánh kia (phải) là bit 1; quy ước tùy ý nhưng phải khớp giữa bộ mã hóa và bộ giải mã.

Hai chi tiết đáng chú ý trong cài đặt thực tế:

- **Tính xác định.** Trọng số bằng nhau xuất hiện liên tục (ví dụ dữ liệu ngẫu nhiên đều). Phép so sánh heap phải có tiêu chí hòa xung đột xác định (ví dụ thứ tự tạo node) để hai bên dựng cùng một cây.
- **Trường hợp một symbol.** Cây chỉ có một lá thì không có cạnh, tức mã rỗng. Phải xử lý tường minh — thường bằng cách dành riêng một bit cho mỗi symbol — nếu không bộ giải mã không thể tiến con trỏ bit.

**Tuần tự hóa cây.** Bộ giải mã phải biết mã. Hai lựa chọn chuẩn:

- **Truyền độ dài mã** của mọi symbol theo thứ tự canonical; bộ giải mã suy ra các mã từ độ dài (đây là cách DEFLATE làm).
- **Truyền tần suất thô** (hoặc chính cây); bộ giải mã dựng lại cây bằng cùng thuật toán xác định. Tốn hơn vài byte, nhưng đơn giản hơn nhiều để cài đúng.

Sau phần mã, payload là luồng bit: các từ code của symbol được nối liền và đóng gói thành byte, byte cuối đệm tới tròn byte. Bộ giải mã dựng lại cây và đi qua nó từng bit; như một biện pháp toàn vẹn, nó cũng có thể kiểm tra số symbol đã giải khớp tổng khai báo và các bit đệm bằng 0.

## 3. Cài đặt thuật toán

Phần này trình bày cách các thành phần trên được lắp ráp trong đồ án. Codec nằm trong bốn file; lớp archive và CLI xây dựng bên trên.

### 3.1. Cấu trúc mã nguồn

| File | Vai trò |
| --- | --- |
| `src/core/compression.hpp/.cpp` | Hằng số codec, enum `Method`, `deflateEncode()`, `decode()`, `compress()` (Store fallback) |
| `src/core/lz77.cpp` | `lzEncode()` / `lzDecode()` — hash chain, tuần tự hóa token |
| `src/core/huffman.cpp` | `appendHuffman()` / `huffmanEncode()` / `huffmanDecode()` — bảng tần suất, cây, luồng bit |
| `src/core/binary.hpp` | `Byte`/`Bytes`/`ByteView`, tiện ích đọc/ghi little-endian |
| `src/core/archive.cpp` | Định dạng MARC: tạo, liệt kê, giải nén, staging file |
| `src/main.cpp` | CLI dựa trên `getopt_long` (cú pháp flag và positional) |

Tham số chính nằm trong `compression.hpp`:

```cpp
inline constexpr std::size_t maxFileSize = 1024 * 1024 * 1024; // giới hạn từng codec
inline constexpr std::size_t windowSize  = 32768;              // khoảng cách 15 bit
inline constexpr std::size_t minMatch    = 3;
inline constexpr std::size_t maxMatch    = 258;                // length - 3 vừa một byte
```

### 3.2. Pipeline: `deflateEncode()`

`deflateEncode()` dài bốn dòng — toàn bộ pipeline DEFLATE-style chỉ là phép hợp composition:

```cpp
Bytes deflateEncode(ByteView input) {
    const auto tokens = lzEncode(input);          // giai đoạn 1: LZ77
    Bytes payload;
    appendLittle(payload, static_cast<uint32_t>(tokens.size()));
    appendHuffman(payload, tokens);               // giai đoạn 2: Huffman
    return payload;
}
```

Số token được ghi trước vì giải mã Huffman cần biết token stream kết thúc ở đâu, còn giải mã LZ77 cần kích thước file gốc (giữ trong header entry MARC).

Giải mã trong `decode()` (`compression.cpp`) đi ngược luồng và kiểm tra tại mọi điểm nối:

```cpp
case Method::deflate: {
    const auto size = takeLittle<uint32_t>(payload);
    // Each token uses at most one byte per decoded byte, plus the group flags.
    if (size > originalSize + (originalSize + 7) / 8)
        throw runtime_error("Invalid DEFLATE-style token stream size");
    return lzDecode(huffmanDecode(payload, size), originalSize);
}
```

Chặn `size` trên là bất biến thực tế, không phải phỏng đoán: bộ mã hóa LZ77 phát ra nhiều nhất một byte cho mỗi byte đầu vào (literal) cộng thêm ⅛ cho cờ, nên luồng khai báo lớn hơn là dữ liệu hỏng và bị từ chối trước khi bất kỳ công việc giải mã nào diễn ra.

### 3.3. LZ77 trong `lz77.cpp`

**Trạng thái tìm kiếm.** Hai mảng cài đặt hash chain, bộ nhớ tỉ lệ với cửa sổ:

- `head[32768]` — vị trí mới nhất trong mỗi bucket;
- `previous[32768]` — node cha trong chuỗi, đánh chỉ số bằng `position % windowSize`, nên mục cũ được tái sử dụng khi cửa sổ trượt (ring buffer).

Hàm băm trên ba byte đầu:

```cpp
size_t hashAt(ByteView input, size_t position) {
    return ((input[position] * 251u + input[position + 1]) * 251u + input[position + 2])
           % bucketCount;   // bucketCount = 32768
}
```

**Quá trình tìm kiếm.** Tại mỗi vị trí, bộ mã hóa đi theo chuỗi tối đa `maxChainLength = 64` ứng viên, mới nhất trước, dừng sớm khi chạm biên cửa sổ (`candidate == first`) hoặc match tối đa (`length == available`):

```cpp
for (size_t visited = 0; candidate != noPosition && candidate >= first && visited < maxChainLength;
     ++visited) {
    size_t length = 0;
    // Reading through the current position allows self-overlapping matches.
    while (length < available && input[candidate + length] == input[position + length])
        ++length;
    if (length >= minMatch && length > best.length)
        best = {0, static_cast<uint16_t>(position - candidate), static_cast<uint16_t>(length)};
    ...
    candidate = previous[candidate % windowSize];
}
```

Tiêu chí hòa xung đột ẩn trong phép duyệt: ứng viên đến theo thứ tự mới nhất trước và best chỉ được thay khi match *dài hơn* nghiêm ngặt, nên các match bằng độ dài giữ nguồn **gần nhất** — cũng giúp giảm bit khoảng cách phía sau.

**Xử lý chồng lấn** chính là phép đọc `input[candidate + length]` trên: `candidate + length` có thể vượt qua `position`, so sánh những byte bộ mã hóa chưa tiêu thụ. Ở phía giải mã, copy theo từng byte (`output.push_back(output[output.size() - distance])`), nên khoảng cách 1 với độ dài 200 tái tạo đúng chuỗi 200 byte.

**Chính sách chèn.** Sau khi phát token tại `position`, mọi vị trí mà match bao phủ được chèn vào chỉ mục hash (`for (i = position; i < next; ...)`) — không chỉ vị trí bắt đầu. Không có điều này, các match nằm trên khoảng cách bị bỏ sót sẽ không bao giờ được tìm thấy về sau; với nó, mỗi byte bên trong một match là một tiền tố 3-byte có thể tra cứu.

**Tuần tự hóa token.** Tối đa tám token chia sẻ một byte cờ; literal là một byte thô, match là `u16 distance` + `u8(length - 3)`:

```cpp
if (tokenIndex == 0) { flagOffset = payload.size(); payload.push_back(0); }
if (best.distance != 0) {
    payload[flagOffset] |= static_cast<Byte>(1u << tokenIndex);
    appendLittle(payload, best.distance);
    payload.push_back(static_cast<Byte>(best.length - minMatch));
} else {
    payload.push_back(input[position]);
}
tokenIndex = (tokenIndex + 1) % 8;
```

Bộ giải mã đối xứng và từ chối mọi thứ bất khả thi về cấu trúc: khoảng cách 0, khoảng cách vượt cửa sổ hoặc vượt số byte đã xuất, độ dài vượt phần còn lại, bit cờ dư khác 0, byte thừa sau token cuối. Kiểm tra sớm (`payload.size() < (originalSize + maxMatch - 1) / maxMatch`) phát hiện luồng bị cắt trước vòng lặp.

### 3.4. Huffman trong `huffman.cpp`

**Tần suất và bảng.** `array<uint32_t, 256>` tĩnh đếm symbol; bảng được ghi thành `u16 count` rồi các cặp `(symbol, u32 frequency)` — phương án "tần suất thô" của mục 2.3, chọn vì cho phép hai bên chia sẻ một hàm dựng cây. Một `static_assert` chứng minh giới hạn đầu vào giữ count trong khoảng hợp lệ:

```cpp
inline constexpr size_t maxHuffmanInput = maxFileSize + (maxFileSize + 7) / 8;
static_assert(maxHuffmanInput <= UINT32_MAX);
```

**Dựng cây** đúng theo thuật toán min-heap của mục 2.3, với tính xác định được xây sẵn:

```cpp
// Order by weight, then by node ID so both encoder and decoder break ties alike.
using Entry = pair<uint32_t, int>;
priority_queue<Entry, vector<Entry>, greater<>> queue;
```

Lá được tạo khi quét symbol 0…255 theo thứ tự, nên thứ tự node ID hoàn toàn xác định bởi bảng tần suất; các bước ghép cùng trọng số luôn pop cùng node ở cả hai phía.

**Gán mã** là DFS từ gốc mang theo đường đi dạng vector byte; cạnh trái là 0, cạnh phải là 1:

```cpp
void assignCodes(span<const Node> nodes, int index, Bytes& path, Codes& codes) {
    const auto& node = nodes[index];
    if (node.symbol >= 0) {
        codes[node.symbol] = path.empty() ? Bytes{0} : path;   // cây một symbol
        return;
    }
    path.push_back(0);                    // cạnh trái = 0
    assignCodes(nodes, node.left, path, codes);
    path.back() = 1;                      // cạnh phải = 1 (tái dùng ô cuối)
    assignCodes(nodes, node.right, path, codes);
    path.pop_back();
}
```

Trường hợp một symbol của mục 2.3 là dòng `path.empty() ? Bytes{0} : path`: symbol đơn lẻ nhận mã một bit thay vì mã rỗng.

**Đóng gói bit** theo MSB-first, kích thước bộ đệm tính trước một lần:

```cpp
uint64_t encodedBits = 0;
for (size_t symbol = 0; symbol < frequencies.size(); ++symbol)
    encodedBits += uint64_t{frequencies[symbol]} * codes[symbol].size();
payload.reserve(payload.size() + (encodedBits + 7) / 8);
...
if (bitCount % 8 == 0) payload.push_back(0);
payload.back() |= bit << (7 - bitCount % 8);
```

**Giải mã** (`huffmanDecode`) kiểm tra mọi thứ bộ mã hóa biết:

1. `count ≤ 256` và `count ≤ originalSize`; không symbol trùng; mọi tần suất khác 0; `total == originalSize` chính xác.
2. Cây được dựng lại bằng cùng `buildTree()`, nên không cần truyền bảng mã.
3. Mỗi symbol được giải bằng cách đi từ gốc; một bản sao bảng tần suất được trừ dần theo mỗi symbol phát ra, nên symbol vượt số lần ghi nhận bị từ chối.
4. Luồng một symbol phải giải thành toàn bit 0; bit đệm phải bằng 0; và `(position + 7) / 8` phải bằng `payload.size()`, nên byte thừa gây lỗi.

### 3.5. Định dạng MARC

`compress()` quyết định phương thức và áp dụng fallback của mục 1:

```cpp
Compressed compress(ByteView input) {
    auto payload = deflateEncode(input);
    if (payload.size() > input.size())
        return {Method::store, {input.begin(), input.end()}};
    return {Method::deflate, move(payload)};
}
```

**Bố cục.** Header: magic `MARC`, phiên bản `u16` (luôn là 2), số file `u32`. Mỗi entry: độ dài tên `u16`, byte basename, kích thước gốc `u64`, kích thước nén `u64`, phương thức `u8`, payload. Mọi số nguyên là little-endian, ghi từng trường qua template `writeLittle`/`readLittle` trong `binary.hpp` — không struct padding, định dạng giống hệt nhau trên mọi nền tảng.

| Method | Giá trị | Payload |
| --- | --- | --- |
| Store | 0 | Byte gốc |
| DEFLATE-style | 1 | `[u32 kích thước token stream][Huffman payload]` |
| Blocks | 2 | Chuỗi khối `[u32 gốc][u32 nén][u8 method][payload]` |

**Chế độ khối.** `createArchive()` (`archive.cpp`) luôn ghi archive là phiên bản 2. File vượt `blockSize` (1 MiB) được dẫn qua `forEachSourceBlock()`, đọc đúng một khối mỗi lần — đây là điều giới hạn bộ nhớ làm việc ở ~1 MiB mỗi file kể cả với entry 1 TiB:

```cpp
forEachSourceBlock(source, [&](ByteView block) {
    const auto compressed = compress(block);           // chọn phương thức theo khối
    writeField(out, static_cast<uint32_t>(block.size()));
    writeField(out, static_cast<uint32_t>(compressed.payload.size()));
    packedSize += blockHeaderSize + compressed.payload.size();
    writeField(out, static_cast<Byte>(compressed.method));
    writeBytes(out, compressed.payload);
});
```

Vì kích thước nén của entry chỉ biết sau khi mọi khối đã ghi, nó được ghi placeholder rồi **vá lại** bằng `seekp(sizeOffset)`, giữ luồng ghi payload một lượt duy nhất trong khi vẫn cho phép liệt kê bỏ qua toàn bộ payload. Giải mã đối xứng trong `readBlocks()`, kiểm tra từng header khối (`original` phải khớp kích thước còn lại, `method` phải là Store hoặc deflate, kích thước phải thỏa `validatePayload()`) trước khi giải mã.

**Kiểm tra phía đọc.** `openArchive()` kiểm tra lại mọi thứ nó đọc: magic, phiên bản (chỉ nhận 2), count ≤ 4096, độ dài tên ≤ 255 và tên hợp lệ (`validateName()` từ chối separator, dấu hai chấm, control character, `.`/`..`), tên trùng, offset payload nằm trong file, kích thước tối thiểu theo phương thức trong `validatePayload()`, và archive kết thúc đúng sau entry cuối. Archive v2 cho phép 1 TiB tổng qua đường dẫn khối.

### 3.6. Nguyên tử và an toàn

Cả tạo lẫn giải nén phát hành file qua `StagedFile` (`archive.cpp`): đầu ra ghi vào thư mục staging đặt tên độc nhất (`.marc-stage-<random>`) trong thư mục đích, và `publish()` đóng file rồi hard-link sang tên cuối:

```cpp
void publish(const fs::path& destination) {
    out_.close();
    // Publishing with a hard link atomically fails when any destination exists.
    fs::create_hard_link(directory_ / "payload", destination);
}
```

Vì tạo hard-link thất bại nếu đích tồn tại, `publish()` kiêm luôn kiểm tra tồn tại — `requireUnused()` (dùng `symlink_status`, cũng thấy symlink rỗng) chạy trước đó để trả thông báo lỗi rõ hơn. Khi có exception, destructor xóa thư mục staging, nên lần chạy thất bại không để lại đầu ra dở dang; trong giải nén nhiều file, các entry đã phát hành trước một lỗi về sau được giữ nguyên.

## 4. Thử nghiệm & kết luận

### 4.1. Kiểm thử

CTest chạy hai bộ unit test (`compression_tests.cpp`, `archive_tests.cpp`) và một test CLI (`cli_test.cmake`). Phạm vi: round-trip cho mọi phương thức, Store fallback, match chồng lấn, hành vi hash chain, luồng và archive hỏng, giải nén chọn lọc, và phân tích CLI gồm `--` cùng quy tắc đặt `-f` cuối.

### 4.2. Kết quả benchmark

Benchmark (`tools/benchmark.cpp`, dữ liệu mẫu từ `tools/benchmark_data.py`) chạy ba lần mỗi bộ dữ liệu, kiểm tra từng byte của mọi lần giải mã, báo trung vị; kết quả ghi trong `docs/benchmark-results.csv`:

| Bộ dữ liệu | Gốc (B) | Nén (B) | Tỉ lệ | Phương thức | Nén (ms) | Giải nén (ms) |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| text | 42.240 | 542 | 1,28% | DEFLATE-style | 0,244 | 0,081 |
| source (C++) | 11.507 | 5.062 | 43,99% | DEFLATE-style | 0,514 | 0,188 |
| csv | 27.832 | 10.459 | 37,58% | DEFLATE-style | 1,362 | 0,580 |
| json | 58.832 | 7.290 | 12,39% | DEFLATE-style | 0,824 | 0,348 |
| repeated | 40.960 | 929 | 2,27% | DEFLATE-style | 0,193 | 0,063 |
| random | 40.960 | 40.960 | 100% | Store | 1,602 | 0,001 |
| gzip (đã nén) | 41.637 | 41.637 | 100% | Store | 1,309 | 0,001 |

Kết quả khớp với lý thuyết ở mục 2: văn bản lặp nhiều (chủ yếu match dài) nén tốt nhất; dữ liệu có cấu trúc hòa trộn hai giai đoạn; dữ liệu ngẫu nhiên và dữ liệu đã nén fallback sang Store đúng thiết kế.

### 4.3. Kết luận

**Kết quả đạt được:**

- Pipeline DEFLATE-style hoàn chỉnh, cài từ đầu bằng C++20: LZ77 với hash chain, Huffman hai phần, cùng bộ giải mã tương ứng; mọi lần giải mã tái tạo **chính xác byte gốc**.
- Công cụ lưu trữ thực dụng: CLI kiểu tar (`-c/-t/-x`, `-C`, `-v`), file tới 1 TiB với bộ nhớ làm việc hữu hạn, giải nén chọn lọc entry, phát hành nguyên tử bằng hard link.
- Kiểm thử phủ các trường hợp chính: round-trip, Store fallback, match chồng lấn, hash chain, dữ liệu hỏng, giải nén độc lập và CLI.

**Hạn chế:**

- **Không tương thích gzip/zlib**: dùng định dạng MARC riêng, bố cục token và Huffman khác RFC 1951.
- **Không có checksum** (CRC32): hư hỏng vẫn tạo luồng codec hợp lệ có thể giải sai mà không bị phát hiện.
- **Một cây Huffman cho cả token stream** thay vì tách literal/distance như DEFLATE thật — đơn giản hơn nhưng bỏ lỡ một phần tỉ lệ nén, và mỗi khối mang bảng tần suất (tối đa 256 × 5 byte) làm metadata.
- **Không có nén song song**: các khối 1 MiB độc lập hiện được xử lý tuần tự.

**Hướng phát triển:**

- Thêm CRC32 cho từng entry/khối để phát hiện hư hỏng.
- Tách cây literal/distance và dùng độ dài mã Huffman canonical để giảm metadata, tiến gần tỉ lệ nén của DEFLATE thật.
- Nén song song các khối độc lập (multi-thread) để tăng thông lượng trên file lớn.
- Hỗ trợ cây thư mục và quyền file trong archive.
