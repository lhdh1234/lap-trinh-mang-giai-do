#!/usr/bin/env python3
"""Sinh assets/questions/questions.vi.txt (100 câu đố vui tiếng Việt) từ danh sách tác giả bên dưới.

Mỗi câu viết dưới dạng (chủ đề, câu hỏi, ĐÁP ÁN ĐÚNG, [3 phương án nhiễu], giải thích). Script đặt đáp án đúng
vào vị trí A/B/C/D luân phiên theo thứ tự trong từng nhóm độ khó để phân bố đều, rồi ghi file dạng:
    id|category|difficulty|question|A|B|C|D|answer|explanation
Chạy: python3 tools/build_questions.py   (từ thư mục gốc dự án). Kiểm tra bằng `make test-game` (tests/test_game.c).
"""
import os, sys

EASY = [
 ("meo", "Cái gì càng lấy đi thì càng lớn?", "Cái hố", ["Cái cây", "Viên đá", "Ngọn núi"], "Đào đi càng nhiều đất thì cái hố càng to."),
 ("dong-vat", "Con vật nào được gọi là chúa sơn lâm?", "Hổ", ["Voi", "Gấu", "Sói"], "Dân gian gọi hổ là chúa sơn lâm."),
 ("khoa-hoc", "Nước đóng băng ở bao nhiêu độ C (ở áp suất thường)?", "0 độ C", ["10 độ C", "50 độ C", "100 độ C"], "Nước đóng băng ở 0 độ C và sôi ở 100 độ C."),
 ("dia-ly", "Thủ đô của Việt Nam là thành phố nào?", "Hà Nội", ["Huế", "Đà Nẵng", "TP. Hồ Chí Minh"], "Hà Nội là thủ đô của nước Việt Nam."),
 ("toan-vui", "Một tuần có bao nhiêu ngày?", "7 ngày", ["5 ngày", "6 ngày", "8 ngày"], "Một tuần gồm 7 ngày."),
 ("toan-vui", "2 + 3 × 2 bằng bao nhiêu?", "8", ["10", "12", "7"], "Nhân trước cộng sau: 3 × 2 = 6, rồi 2 + 6 = 8."),
 ("doi-song", "Mặt Trời mọc ở hướng nào?", "Hướng Đông", ["Hướng Tây", "Hướng Nam", "Hướng Bắc"], "Mặt Trời mọc ở hướng Đông, lặn ở hướng Tây."),
 ("thien-nhien", "Loài vật nào sống dưới nước và thở bằng mang?", "Con cá", ["Con chim", "Con mèo", "Con gà"], "Cá dùng mang để thở dưới nước."),
 ("dan-gian", "Con vật nào kêu meo meo?", "Con mèo", ["Con chó", "Con gà", "Con vịt"], "Mèo kêu meo meo."),
 ("doi-song", "Một năm thường có bao nhiêu tháng?", "12 tháng", ["10 tháng", "11 tháng", "13 tháng"], "Một năm có 12 tháng."),
 ("khoa-hoc", "Hành tinh nào gần Mặt Trời nhất?", "Sao Thủy", ["Sao Kim", "Trái Đất", "Sao Hỏa"], "Sao Thủy là hành tinh gần Mặt Trời nhất."),
 ("doi-song", "Lá cây thường có màu gì?", "Màu xanh lá", ["Màu đỏ", "Màu tím", "Màu đen"], "Lá cây chứa diệp lục nên thường xanh."),
 ("meo", "Cái gì có chân mà không biết đi?", "Cái bàn", ["Con rùa", "Con cua", "Con chó"], "Cái bàn có chân nhưng đứng yên."),
 ("meo", "Cái gì có cổ nhưng không có đầu?", "Cái chai", ["Cái bàn", "Cái ghế", "Cái bát"], "Cái chai có cổ chai."),
 ("dia-ly", "Quốc kỳ Việt Nam có hình gì ở giữa nền đỏ?", "Ngôi sao vàng năm cánh", ["Mặt Trời vàng", "Mặt Trăng", "Bông sen"], "Cờ đỏ sao vàng."),
 ("dong-vat", "Con vật nào có chiếc vòi dài?", "Con voi", ["Con hổ", "Con thỏ", "Con mèo"], "Voi dùng vòi để uống nước và lấy thức ăn."),
 ("toan-vui", "10 trừ 4 bằng mấy?", "6", ["5", "7", "4"], "10 - 4 = 6."),
 ("doi-song", "Chúng ta dùng bộ phận nào để nhìn thấy mọi vật?", "Đôi mắt", ["Đôi tai", "Cái mũi", "Đôi tay"], "Mắt giúp ta nhìn."),
 ("khoa-hoc", "Trái Đất quay quanh vật thể nào?", "Mặt Trời", ["Mặt Trăng", "Sao Hỏa", "Sao Kim"], "Trái Đất quay quanh Mặt Trời."),
 ("dan-gian", "Bánh chưng gắn liền với dịp nào của người Việt?", "Tết Nguyên Đán", ["Tết Trung Thu", "Quốc khánh", "Ngày Nhà giáo"], "Bánh chưng là món truyền thống ngày Tết."),
 ("dan-gian", "Trẻ em thường rước loại đèn nào trong đêm Trung Thu?", "Đèn ông sao", ["Đèn pin", "Đèn đường", "Đèn dầu hỏa"], "Đèn ông sao là món đồ chơi Trung Thu quen thuộc."),
 ("thien-nhien", "Cây nào cho ta quả dừa?", "Cây dừa", ["Cây cau", "Cây chuối", "Cây xoài"], "Quả dừa mọc trên cây dừa."),
 ("dong-vat", "Con vật nào sau đây đẻ trứng?", "Con gà", ["Con chó", "Con mèo", "Con bò"], "Gà đẻ trứng, các con còn lại đẻ con."),
 ("toan-vui", "Một đôi giày có mấy chiếc?", "2 chiếc", ["1 chiếc", "3 chiếc", "4 chiếc"], "Một đôi gồm hai chiếc."),
 ("doi-song", "Bốn mùa gồm Xuân, Hạ, Thu và mùa nào?", "Mùa Đông", ["Mùa mưa", "Mùa nắng", "Mùa Hè"], "Bốn mùa: Xuân, Hạ, Thu, Đông."),
 ("khoa-hoc", "Con người hít vào khí gì để duy trì sự sống?", "Khí oxy", ["Khí cacbonic", "Khí heli", "Khí hydro"], "Cơ thể cần oxy để sống."),
 ("dia-ly", "Con sông nào chảy qua thủ đô Hà Nội?", "Sông Hồng", ["Sông Hương", "Sông Đà Rằng", "Sông Mã"], "Sông Hồng chảy qua Hà Nội."),
 ("doi-song", "Hai bàn tay bình thường có tất cả bao nhiêu ngón?", "10 ngón", ["8 ngón", "12 ngón", "20 ngón"], "Mỗi bàn tay có 5 ngón."),
 ("dong-vat", "Con vật nào được xem là người bạn trung thành của con người?", "Con chó", ["Con mèo", "Con ngựa", "Con lợn"], "Chó nổi tiếng trung thành."),
 ("toan-vui", "Một giờ có bao nhiêu phút?", "60 phút", ["30 phút", "100 phút", "24 phút"], "1 giờ = 60 phút."),
 ("thien-nhien", "Cầu vồng thường xuất hiện sau mưa khi có gì chiếu sáng?", "Ánh nắng Mặt Trời", ["Ánh trăng", "Ánh đèn", "Tia sét"], "Ánh nắng bị các giọt nước tán sắc thành cầu vồng."),
 ("dan-gian", "Hoàn thành câu: Con Rồng cháu ...?", "Tiên", ["Phật", "Thần", "Ma"], "Câu nói về nguồn gốc người Việt: Con Rồng cháu Tiên."),
 ("doi-song", "Đèn giao thông màu nào báo hiệu phải dừng lại?", "Màu đỏ", ["Màu xanh", "Màu vàng", "Màu trắng"], "Đèn đỏ là dừng lại."),
 ("meo", "Cái gì của bạn nhưng người khác dùng nhiều hơn bạn?", "Tên của bạn", ["Cái bút", "Điện thoại", "Quần áo"], "Người khác gọi tên bạn nhiều hơn chính bạn."),
 ("khoa-hoc", "Vật nào hút được các vật bằng sắt?", "Nam châm", ["Cục tẩy", "Quyển vở", "Que kem"], "Nam châm hút sắt."),
 ("thien-nhien", "Loài hoa nào thường được xem là quốc hoa của Việt Nam?", "Hoa sen", ["Hoa hồng", "Hoa cúc", "Hoa hướng dương"], "Hoa sen tượng trưng cho sự thanh cao."),
 ("toan-vui", "Hình vuông có mấy cạnh?", "4 cạnh", ["3 cạnh", "5 cạnh", "6 cạnh"], "Hình vuông có 4 cạnh bằng nhau."),
 ("dong-vat", "Loài chim nào nổi tiếng bắt chước được tiếng người?", "Con vẹt", ["Con gà", "Con vịt", "Con bồ câu"], "Vẹt có thể bắt chước tiếng nói."),
 ("doi-song", "Dụng cụ nào dùng để đo nhiệt độ cơ thể?", "Nhiệt kế", ["Cái cân", "Thước dây", "Đồng hồ"], "Nhiệt kế đo nhiệt độ."),
 ("dia-ly", "Quốc khánh của Việt Nam là ngày nào?", "Ngày 2 tháng 9", ["Ngày 30 tháng 4", "Ngày 1 tháng 5", "Ngày 20 tháng 11"], "Ngày 2/9/1945 Chủ tịch Hồ Chí Minh đọc Tuyên ngôn Độc lập."),
]

MEDIUM = [
 ("logic", "Trong một cuộc đua, bạn vượt qua người đứng thứ hai. Bạn đang đứng thứ mấy?", "Thứ hai", ["Thứ nhất", "Thứ ba", "Thứ tư"], "Bạn chiếm vị trí của người thứ hai."),
 ("meo", "Có 3 quả táo, bạn lấy đi 2 quả. Bạn đang cầm mấy quả táo?", "2 quả", ["1 quả", "3 quả", "0 quả"], "Bạn đã lấy 2 quả nên đang cầm 2 quả."),
 ("meo", "Tháng nào trong năm có 28 ngày?", "Tất cả các tháng", ["Chỉ tháng 2", "Tháng 2 và tháng 4", "Không tháng nào"], "Tháng nào cũng có ít nhất 28 ngày."),
 ("meo", "Cái gì luôn đi trước bạn nhưng bạn không bao giờ nhìn thấy?", "Tương lai", ["Cái bóng", "Quá khứ", "Bước chân"], "Tương lai luôn ở phía trước."),
 ("logic", "Một người có 10 con gà, tất cả trừ 9 con đều chết. Còn sống mấy con?", "9 con", ["1 con", "0 con", "10 con"], "Trừ 9 con chết nghĩa là 9 con còn sống."),
 ("khoa-hoc", "Nguyên tố nào có ký hiệu hóa học là Fe?", "Sắt", ["Flo", "Đồng", "Chì"], "Fe là sắt (Ferrum)."),
 ("logic", "Nếu hôm qua là thứ Sáu thì ngày mai là thứ mấy?", "Chủ nhật", ["Thứ Bảy", "Thứ Hai", "Thứ Sáu"], "Hôm nay là thứ Bảy nên ngày mai là Chủ nhật."),
 ("meo", "Cái gì có nhiều răng nhưng không thể cắn?", "Cái lược", ["Con cá sấu", "Cái kéo", "Cái bát"], "Cái lược có răng lược."),
 ("meo", "Cái gì chỉ đi lên mà không bao giờ đi xuống?", "Tuổi tác", ["Cầu thang", "Thang máy", "Bóng bay"], "Tuổi chỉ tăng, không giảm."),
 ("meo", "Cái gì càng lau càng ướt?", "Cái khăn tắm", ["Cái ô", "Cái áo mưa", "Cái bàn"], "Khăn thấm nước nên càng dùng càng ướt."),
 ("dan-gian", "Con gì sáng đi bốn chân, trưa đi hai chân, tối đi ba chân?", "Con người", ["Con gà", "Con chó", "Con khỉ"], "Bé bò bằng bốn chân, lớn đi hai chân, già chống gậy."),
 ("meo", "Cái gì bạn vẫn giữ sau khi đã trao cho người khác?", "Lời hứa", ["Cuốn sách", "Chiếc bút", "Số tiền"], "Hứa với ai thì bạn vẫn phải giữ lời."),
 ("toan-vui", "Hình chữ nhật dài 5 cm, rộng 3 cm có chu vi bao nhiêu?", "16 cm", ["15 cm", "8 cm", "30 cm"], "Chu vi = 2 × (5 + 3) = 16."),
 ("toan-vui", "Số nào nhân với chính nó thì bằng 49?", "7", ["6", "8", "9"], "7 × 7 = 49."),
 ("doi-song", "Một tá bút chì có bao nhiêu cây?", "12 cây", ["10 cây", "20 cây", "24 cây"], "Một tá là 12."),
 ("toan-vui", "Trong các số sau, số nào là số nguyên tố?", "13", ["9", "15", "21"], "13 chỉ chia hết cho 1 và 13."),
 ("toan-vui", "Nhà An cách trường 2 km. An đi bộ 4 km/giờ thì mất bao lâu?", "30 phút", ["15 phút", "45 phút", "1 giờ"], "2 : 4 = 0,5 giờ = 30 phút."),
 ("khoa-hoc", "Khí nào chiếm tỉ lệ lớn nhất trong không khí?", "Khí nitơ", ["Khí oxy", "Khí cacbonic", "Khí hydro"], "Nitơ chiếm khoảng 78% không khí."),
 ("thien-nhien", "Bộ phận nào của cây hút nước từ đất?", "Rễ", ["Lá", "Hoa", "Quả"], "Rễ hút nước và muối khoáng."),
 ("dong-vat", "Con vật nào sau đây là loài thú đẻ trứng?", "Thú mỏ vịt", ["Cá heo", "Con dơi", "Cá voi"], "Thú mỏ vịt là loài thú hiếm hoi đẻ trứng."),
 ("dia-ly", "Đỉnh núi nào cao nhất Việt Nam?", "Fansipan", ["Bạch Mã", "Ngọc Linh", "Yên Tử"], "Fansipan cao khoảng 3143 m."),
 ("dia-ly", "Vịnh Hạ Long thuộc tỉnh nào?", "Quảng Ninh", ["Hải Phòng", "Thanh Hóa", "Quảng Bình"], "Vịnh Hạ Long nằm ở Quảng Ninh."),
 ("van-hoa", "Ai là tác giả của Truyện Kiều?", "Nguyễn Du", ["Nguyễn Trãi", "Hồ Xuân Hương", "Nguyễn Đình Chiểu"], "Truyện Kiều do đại thi hào Nguyễn Du sáng tác."),
 ("dia-ly", "Thủ đô của Nhật Bản là thành phố nào?", "Tokyo", ["Osaka", "Kyoto", "Seoul"], "Tokyo là thủ đô Nhật Bản."),
 ("dia-ly", "Đại dương nào lớn nhất thế giới?", "Thái Bình Dương", ["Đại Tây Dương", "Ấn Độ Dương", "Bắc Băng Dương"], "Thái Bình Dương là đại dương lớn nhất."),
 ("khoa-hoc", "Kim loại nào ở thể lỏng ở nhiệt độ phòng?", "Thủy ngân", ["Sắt", "Đồng", "Nhôm"], "Thủy ngân là kim loại lỏng."),
 ("khoa-hoc", "Vì sao ta thấy tia chớp trước khi nghe tiếng sấm?", "Ánh sáng truyền nhanh hơn âm thanh", ["Sấm ở xa hơn chớp", "Chớp mạnh hơn sấm", "Gió thổi tiếng sấm đi chậm"], "Ánh sáng nhanh hơn âm thanh rất nhiều."),
 ("dong-vat", "Con vật nào có bộ lông sọc đen trắng và sống ở thảo nguyên châu Phi?", "Ngựa vằn", ["Gấu trúc", "Con hổ", "Linh cẩu"], "Ngựa vằn có sọc đen trắng."),
 ("dong-vat", "Loài động vật nào lớn nhất hiện nay trên Trái Đất?", "Cá voi xanh", ["Voi châu Phi", "Cá mập voi", "Hươu cao cổ"], "Cá voi xanh là động vật lớn nhất."),
 ("khoa-hoc", "Đơn vị đo cường độ dòng điện là gì?", "Ampe", ["Vôn", "Oát", "Ôm"], "Ampe (A) đo cường độ dòng điện."),
 ("toan-vui", "2 mũ 10 bằng bao nhiêu?", "1024", ["1000", "512", "2048"], "2^10 = 1024."),
 ("logic", "Hôm nay là thứ Ba. 10 ngày nữa là thứ mấy?", "Thứ Sáu", ["Thứ Năm", "Thứ Bảy", "Thứ Tư"], "10 ngày = 1 tuần + 3 ngày: Ba + 3 = Sáu."),
 ("doi-song", "Trộn hai màu vẽ xanh dương và vàng sẽ được màu gì?", "Màu xanh lá", ["Màu cam", "Màu tím", "Màu nâu"], "Xanh dương + vàng = xanh lá."),
 ("logic", "Dãy số 2, 4, 8, 16, ... số tiếp theo là gì?", "32", ["24", "30", "20"], "Mỗi số gấp đôi số trước."),
 ("logic", "Dãy số 1, 1, 2, 3, 5, 8, ... số tiếp theo là gì?", "13", ["11", "12", "10"], "Mỗi số bằng tổng hai số liền trước: 5 + 8 = 13."),
 ("van-hoa", "Đàn bầu của Việt Nam có mấy dây?", "1 dây", ["2 dây", "3 dây", "4 dây"], "Đàn bầu còn gọi là đàn độc huyền."),
 ("van-hoa", "Món phở có nguồn gốc từ miền nào của Việt Nam?", "Miền Bắc", ["Miền Trung", "Miền Nam", "Tây Nguyên"], "Phở xuất phát từ vùng đồng bằng Bắc Bộ."),
 ("khoa-hoc", "Cơ quan nào bơm máu đi khắp cơ thể?", "Tim", ["Phổi", "Gan", "Dạ dày"], "Tim là máy bơm máu."),
 ("khoa-hoc", "Nhật thực xảy ra khi nào?", "Mặt Trăng che khuất Mặt Trời", ["Trái Đất che khuất Mặt Trăng", "Mặt Trời ngừng phát sáng", "Mây đen phủ kín bầu trời"], "Mặt Trăng nằm giữa Trái Đất và Mặt Trời."),
 ("meo", "Bạn bước vào phòng tối chỉ có một que diêm, một đèn dầu, một bếp lửa và một cây nến. Bạn thắp gì trước?", "Que diêm", ["Đèn dầu", "Bếp lửa", "Cây nến"], "Phải quẹt que diêm trước mới thắp được cái khác."),
]

HARD = [
 ("logic", "Lúc 3 giờ 15 phút, góc giữa kim giờ và kim phút là bao nhiêu độ?", "7,5 độ", ["0 độ", "15 độ", "22,5 độ"], "Kim phút ở 90 độ, kim giờ ở 90 + 7,5 = 97,5 độ."),
 ("toan-vui", "Tổng 1 + 2 + 3 + ... + 100 bằng bao nhiêu?", "5050", ["5000", "5100", "5005"], "100 × 101 : 2 = 5050."),
 ("logic", "Có 8 viên bi giống hệt nhau, một viên nặng hơn. Cần ít nhất mấy lần cân thăng bằng để chắc chắn tìm ra nó?", "2 lần", ["1 lần", "3 lần", "4 lần"], "Chia 3-3-2: cân 3 với 3, rồi cân tiếp tối đa 1 lần nữa."),
 ("logic", "Hoa súng phủ gấp đôi mặt ao mỗi ngày và kín ao sau 30 ngày. Đến ngày nào thì phủ một nửa ao?", "Ngày 29", ["Ngày 15", "Ngày 28", "Ngày 20"], "Ngày 30 gấp đôi ngày 29."),
 ("toan-vui", "Hai tàu cách nhau 100 km chạy ngược chiều, mỗi tàu 25 km/giờ. Sau bao lâu gặp nhau?", "2 giờ", ["4 giờ", "1 giờ", "3 giờ"], "Tốc độ gộp 50 km/giờ: 100 : 50 = 2."),
 ("logic", "Dãy số 2, 6, 12, 20, 30, ... số tiếp theo là gì?", "42", ["40", "44", "36"], "Các số là n × (n + 1): 6 × 7 = 42."),
 ("toan-vui", "Đi từ A đến B với 60 km/giờ rồi quay về với 40 km/giờ. Tốc độ trung bình cả quãng là bao nhiêu?", "48 km/giờ", ["50 km/giờ", "52 km/giờ", "45 km/giờ"], "2 × 60 × 40 : (60 + 40) = 48."),
 ("logic", "Ông Tư có 4 con gái, mỗi cô đều có một người anh trai. Ông có tất cả mấy người con?", "5 người", ["4 người", "6 người", "8 người"], "Cả 4 cô cùng chung một người anh: 4 + 1 = 5."),
 ("khoa-hoc", "Tốc độ ánh sáng trong chân không xấp xỉ bao nhiêu?", "300.000 km/giây", ["30.000 km/giây", "3.000 km/giây", "1.000.000 km/giây"], "Khoảng 299.792 km/giây."),
 ("dia-ly", "Quốc gia nào có diện tích lớn nhất thế giới?", "Nga", ["Canada", "Trung Quốc", "Hoa Kỳ"], "Nga rộng hơn 17 triệu km vuông."),
 ("dia-ly", "Sa mạc nóng lớn nhất thế giới là sa mạc nào?", "Sahara", ["Gobi", "Kalahari", "Ả Rập"], "Sahara ở Bắc Phi."),
 ("van-hoa", "Trận Bạch Đằng năm 1288 do Trần Hưng Đạo chỉ huy đã đánh bại quân nào?", "Quân Nguyên Mông", ["Quân Minh", "Quân Thanh", "Quân Tống"], "Ba lần kháng chiến chống Nguyên Mông của nhà Trần."),
 ("van-hoa", "Vị vua nào dời đô từ Hoa Lư ra Thăng Long năm 1010?", "Lý Thái Tổ", ["Đinh Tiên Hoàng", "Lê Đại Hành", "Trần Thái Tông"], "Chiếu dời đô của Lý Công Uẩn."),
 ("toan-vui", "Năm người họp, mỗi hai người bắt tay nhau đúng một lần. Có bao nhiêu cái bắt tay?", "10", ["5", "15", "20"], "5 × 4 : 2 = 10."),
 ("logic", "Ba hộp đều dán nhãn sai: Táo, Cam, Táo và Cam. Bốc một quả từ hộp nhãn Táo và Cam được quả táo. Hộp đó chứa gì?", "Chỉ có táo", ["Chỉ có cam", "Táo và cam", "Không xác định được"], "Nhãn sai nên hộp đó không thể là hỗn hợp."),
 ("logic", "3 con mèo bắt 3 con chuột trong 3 phút. 100 con mèo bắt 100 con chuột mất bao lâu?", "3 phút", ["100 phút", "33 phút", "1 phút"], "Mỗi con mèo bắt 1 con chuột trong 3 phút."),
 ("toan-vui", "Tổng các góc trong của một ngũ giác lồi bằng bao nhiêu độ?", "540 độ", ["360 độ", "450 độ", "720 độ"], "(5 - 2) × 180 = 540."),
 ("logic", "Số nhỏ nhất có ba chữ số khác nhau là số nào?", "102", ["100", "101", "123"], "100 và 101 có chữ số lặp lại."),
 ("thien-nhien", "Thủy triều chủ yếu do tác động hấp dẫn của thiên thể nào?", "Mặt Trăng", ["Sao Hỏa", "Sao Kim", "Sao Thổ"], "Mặt Trăng là nguyên nhân chính của thủy triều."),
 ("toan-vui", "Mua gà 1 triệu, bán 1,2 triệu, mua lại 1,3 triệu, bán 1,5 triệu. Cuối cùng lời hay lỗ?", "Lời 0,4 triệu", ["Lời 0,2 triệu", "Lời 0,3 triệu", "Lỗ 0,1 triệu"], "-1 + 1,2 - 1,3 + 1,5 = 0,4."),
]

LETTERS = "ABCD"

def emit(group, diff, start_id, out):
    for n, (cat, q, good, bad, expl) in enumerate(group):
        pos = n % 4                      # đáp án đúng xoay vòng A,B,C,D để phân bố đều
        opts = list(bad)
        opts.insert(pos, good)
        assert len(opts) == 4 and len(set(opts)) == 4, q
        for field in [q, expl] + opts:
            assert "|" not in field and "\n" not in field, field
        out.append("|".join([str(start_id + n), cat, diff, q] + opts + [LETTERS[pos], expl]))

def main():
    assert (len(EASY), len(MEDIUM), len(HARD)) == (40, 40, 20), (len(EASY), len(MEDIUM), len(HARD))
    lines = []
    emit(EASY, "easy", 1, lines)
    emit(MEDIUM, "medium", 41, lines)
    emit(HARD, "hard", 81, lines)
    qs = [l.split("|")[3] for l in lines]
    assert len(set(qs)) == 100, "câu hỏi trùng"
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    path = os.path.join(root, "assets", "questions", "questions.vi.txt")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Ngân hàng 100 câu đố vui tiếng Việt (UTF-8). Sinh bởi tools/build_questions.py - đừng sửa tay.\n")
        f.write("# id|category|difficulty|question|A|B|C|D|answer|explanation\n")
        f.write("\n".join(lines) + "\n")
    print("đã ghi", path, len(lines), "câu")

if __name__ == "__main__":
    sys.exit(main())
