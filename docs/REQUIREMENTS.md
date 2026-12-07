# Conquest — yêu cầu và nghiệp vụ

## Mục tiêu

Conquest là trò chơi chiến thuật nhiều người chơi qua TCP, chạy trên Linux Terminal. Client dùng C và `ncursesw`; server là nguồn xác thực duy nhất cho người chơi, tài nguyên, chiếm đóng, chiến đấu và kết quả. Dự án phục vụ bài tập lớn Lập trình mạng, dùng C, GCC và Makefile.

## Yêu cầu đã nêu

- Mỗi đội tối đa 3 người. Một bản đồ có đúng 6 bãi khai thác (M1–M6) và 3 lâu đài (C1–C3).
- Thời lượng mặc định là 4 giờ; chu kỳ phát tài nguyên là 30 giây.
- Mỗi bãi khai thác có ba câu hỏi, lần lượt gắn với gỗ, đá, sắt. Trả lời đúng câu hỏi cho đội nhận mỗi chu kỳ: 30 gỗ, 15 đá, 5 sắt tương ứng.
- Mỗi lâu đài có một câu hỏi khó hơn. Đội muốn chiếm lâu đài phải trả lời đúng; câu hỏi đổi sau mỗi lần chiếm thành công. Đội đang chiếm giữ nhận 5 vàng mỗi chu kỳ.
- Mỗi lâu đài chỉ trang bị một vật phẩm phòng thủ. Muốn thay vật phẩm phải hủy vật phẩm đang trang bị.
- Tấn công lâu đài có phòng thủ cần vũ khí có ATK lớn hơn hoặc bằng DEF. Vũ khí chỉ dùng một lần.
- Người chơi có thể xem tài nguyên đội khác và sức phòng thủ lâu đài.
- Bảng xếp hạng cuối trận sắp theo vàng, sắt, đá, rồi tiêu chí thứ tư chưa thống nhất (gỗ hay đồng; xem mục cần xác nhận).
- TUI có Main Menu, Login, Lobby, Team Selection, Instructions, Battlefield, Quiz, Inventory, Shop, Chat và Match Result. Header có tên game, mã trận, thời gian còn lại, tên đội; bản đồ chiếm phần lớn màn hình; bảng xếp hạng ở góc trên bên phải; nhật ký ở dưới và taskbar phím chức năng ở đáy.
- Chi tiết lâu đài chỉ hiện khi người chơi tới lâu đài đó; cửa hàng theo ngữ cảnh lâu đài. Thông tin đội/tài nguyên ẩn mặc định, mở bằng biểu tượng túi hoặc B. Chat ẩn mặc định, mở bằng Enter. Không có menu điều hướng phía trên hay menu thao tác/kho/cửa hàng luôn mở. Hướng dẫn điều khiển xuất hiện trước trận.
- Phong cách cổ đại tối giản, nền tối, màu dịu, Unicode/ASCII; chạy trong Terminal Linux bằng `ncursesw`.

## Thông số vật phẩm đã cho

| Phòng thủ | DEF | Gỗ | Đá | Sắt |
| --- | ---: | ---: | ---: | ---: |
| Fence | 200 | 200 | 50 | 0 |
| Wood wall | 1000 | 1000 | 100 | 100 |
| Stone wall | 3000 | 200 | 1000 | 200 |
| Legend wall | 8000 | 1000 | 2000 | 1000 |

| Vũ khí | ATK | Gỗ | Đá | Sắt |
| --- | ---: | ---: | ---: | ---: |
| Ballista | 1000 | 1500 | 0 | 200 |
| Catapult | 3000 | 400 | 1500 | 300 |
| Cannon | 8000 | 500 | 2500 | 1800 |

## Cần xác nhận trước khi triển khai luật liên quan

Không tự chọn phương án. Ghi nhận câu trả lời tại đây và cập nhật tài liệu liên quan.

1. **Xếp hạng:** tiêu chí cuối là gỗ như phần mô tả hay đồng như đề gốc? Nếu bằng toàn bộ tiêu chí thì xử lý hòa ra sao?
2. **Bãi khai thác:** đội chiếm/kiểm soát bãi bằng cách nào? Một bãi thuộc tối đa một đội hay nhiều đội cùng khai thác? Thành viên đội cần trả lời đúng từng câu hỏi một lần, mỗi chu kỳ, hay chỉ cần mở khóa vĩnh viễn? Câu hỏi có giới hạn thời gian/lượt và có đổi không?
3. **Lâu đài và giao tranh:** điều kiện chiếm khi lâu đài đang có chủ; vũ khí tiêu thụ khi tấn công thất bại hay chỉ khi hợp lệ; một lần tấn công có chiếm ngay lâu đài nếu ATK đủ DEF hay còn bước nào khác? Xử lý tấn công đồng thời thế nào?
4. **Phòng thủ:** vật phẩm có thể bị phá/hủy bởi đòn ATK đạt DEF hay chỉ bị gỡ khi chủ động thay? Chi phí hủy/thay thế (nếu có) là gì?
5. **Mua sắm và sở hữu:** vũ khí được chế tạo/mua ở đâu, có tồn kho/giới hạn số lượng không, và được mang theo hay gắn vào đội/người chơi? Ai có quyền xây dựng/tài trợ phòng thủ lâu đài?
6. **Người chơi/đội:** mỗi trận có bao nhiêu đội và người chơi tối thiểu/tối đa? Người chơi được đổi đội sau khi vào trận không? Tên đội và mã trận do ai tạo?
7. **Đăng nhập:** tài khoản được tạo/quản lý thế nào; thông tin lưu ở đâu; có yêu cầu mật khẩu hay chỉ tên người chơi?
8. **Bản đồ/di chuyển:** kích thước, địa hình/va chạm, tốc độ và bước di chuyển, người chơi có thể điều khiển nhân vật cùng đội ra sao? Hình minh họa địa hình hiện chưa có tọa độ/quy tắc cụ thể.
9. **Nhịp trận:** đồng hồ 4 giờ tính từ lúc nào; chu kỳ 30 giây tính từ đầu trận hay từ thời điểm sở hữu/đáp án đúng; có phát bù chu kỳ khi trạng thái đổi đúng ranh giới không? Mất kết nối và tái kết nối được xử lý thế nào?
10. **Câu hỏi:** nguồn/ngôn ngữ/ngân hàng câu hỏi, số phương án, cách chọn đáp án, cách đảm bảo độ khó của câu hỏi lâu đài, và ai chịu trách nhiệm cung cấp nội dung?
11. **Chat và quan sát:** chat toàn trận hay theo đội; có giới hạn độ dài/tốc độ không? Quan sát tài nguyên đối thủ có bao gồm vàng và vật phẩm không? Sức phòng thủ hiển thị là tên/DEF hay thêm thông tin khác?
12. **Kết thúc trận:** hết giờ là điều kiện kết thúc duy nhất hay có điều kiện khác? Có cho phép đầu hàng/rời trận? Kết quả hòa và đội không còn người chơi được tính thế nào?

## Ngoài phạm vi Phase 0

Chưa triển khai mã game, network, giao diện tương tác, lưu trữ tài khoản hay bộ câu hỏi. Chưa bổ sung luật ngoài các thông tin đã nêu.
