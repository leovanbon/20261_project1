# Báo cáo Project 1 của Nguyễn Gia Khánh (202416803)

Giảng viên hướng dẫn là Tiến sỹ Bùi Quốc Trung.

## Biên dịch

Mở tệp main.tex với pdfLaTeX. Cần có phông tiếng Việt T5, vnTeX, Latin Modern, TikZ và algorithmicx (algpseudocode). Có thể nhập gói ZIP vào Overleaf. Để biên dịch cục bộ, chạy lệnh sau trong thư mục chứa main.tex.

~~~sh
latexmk -pdf -halt-on-error -interaction=nonstopmode main.tex
~~~

Báo cáo dựa trên docs/report.md và được chia thành năm chương. Chương 2 đối chiếu định dạng riêng của MARC với RFC 1951. Chương 3 mô tả mã nguồn C++20 và các cấu trúc dữ liệu. Chương 4 dùng số liệu trong measurements/. Phụ lục C hướng dẫn chạy lại các phép đo.

## Tái lập phép đo

Không cần dữ liệu thử nghiệm để biên dịch PDF. Khi chạy lại phép đo, đặt thư mục này tại docs/project_1_report trong kho mã nguồn Mini Archive Manager. Thực hiện các bước trong Phụ lục A và C từ thư mục gốc của dự án trên Linux.

Gói báo cáo chứa bốn tệp CSV và mã chạy thực nghiệm. Tải [silesia.zip](https://sun.aei.polsl.pl/~sdeor/corpus/silesia.zip) từ [Silesia Corpus](https://sun.aei.polsl.pl/~sdeor/index.php?page=silesia) vào build/report/ để chạy phép đo tệp lớn. Tập lệnh silesia.py cần Python 3, diff và hai chương trình marc, marc_bench. Thư mục tạm cần khoảng 500 MB trống.

Các phép đo mới ghi kết quả vào build/report/. Thời gian phụ thuộc cấu hình máy và tải hệ thống. Mẫu source sử dụng trực tiếp tệp src/core/archive.cpp của phiên bản đang chạy.
