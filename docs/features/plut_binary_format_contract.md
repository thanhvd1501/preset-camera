# Contract nhị phân .plut v1

Nguồn chuẩn trong code là `app/src/main/cpp/common/plut_format.h`, tương ứng mục 4.1 của `AGENT.md`. Header little-endian, alignas(4), kích thước 64 byte. Khoảng byte trong bảng tính cả hai đầu.

| Byte | Trường | Kiểu và giá trị |
|---|---|---|
| 0–3 | magic | uint32, 0x54554C50, byte ASCII PLUT |
| 4–5 | version | uint16, 1 |
| 6–7 | lutSize | uint16, 33 |
| 8–11 | flags | uint32, 0 hoặc bit 0 vignette, bit 1 grain, bit 2 tone approximation |
| 12–15 | vignetteAmount | float32 [-1,1], âm làm tối góc |
| 16–19 | vignetteMidpoint | float32 [0,1], mặc định 0.5 |
| 20–23 | grainAmount | float32 [0,1] |
| 24–27 | grainSize | float32 [0,1], mặc định 0.25 |
| 28–31 | highlightsApprox | float32 [-1,1] |
| 32–35 | shadowsApprox | float32 [-1,1] |
| 36–63 | reserved | 28 byte, writer phải ghi zero |

Payload bắt đầu ở byte 64, dài 143748 byte, tổng file 143812 byte. Mỗi voxel gồm R,G,B,A dạng uint8, A = 255. Với r,g,b từ 0 đến 32, chỉ số byte so với đầu payload là `((b * 33 + g) * 33 + r) * 4`. R thay đổi nhanh nhất.

Header có static_assert cho endian, float IEEE 754 4 byte, standard layout, trivially copyable, alignof, sizeof, offsetof của cả 11 trường và hai hằng kích thước. Phần 1 khai báo layout; việc điền giá trị mặc định và kiểm tra nội dung file thuộc phần baker/reader. Khi có compiler C++20, build target contract_smoke để compiler kiểm tra các assertion hoặc build Android và đọc sizeof trên màn hình.
