# Sen - Trợ lý AI tiếng Việt trên ESP32-S3 (Gemini Live)

**Sen** là trợ lý giọng nói AI tiếng Việt tự làm, chạy trực tiếp trên
**ESP32-S3 Super Mini** - không cần server trung gian. Thiết bị kết nối thẳng
với **Google Gemini Live** qua WebSocket, thu âm từ INMP441, phát âm thanh
24 kHz qua MAX98357A và hiển thị đồng hồ, thời tiết,
RoboEyes, lịch dương/lịch
âm trên màn hình SSD1306 128×64.

Hỏi đáp, đặt báo thức, lịch hẹn/sự kiện, nghe radio VOV, phát podcast tiếng
Việt, xem lịch âm - tất cả bằng giọng nói, gọn trong một hộp in 3D để bàn. Mọi
cấu hình Wi-Fi/API key, báo thức, sự kiện và âm lượng được lưu trong NVS và vẫn
còn sau khi khởi động lại.

> Tên **Sen** lấy từ hoa sen - biểu tượng Việt Nam, ngắn và dễ nhớ.
> Tài liệu kiến trúc và chi tiết code dành cho lập trình viên:
> [DOCUMENT.md](DOCUMENT.md).

![Sen - trợ lý AI tiếng Việt trên ESP32-S3: thiết bị hoàn chỉnh trong hộp in 3D và các linh kiện](images/thanh-phan.jpg)

*Thiết bị hoàn chỉnh và các linh kiện: ESP32-S3 Super Mini, OLED SSD1306, micro
INMP441, amplifier MAX98357A, cảm biến chạm, pin LiPo và loa.*

Bản build tham chiếu hiện tại:

<!-- FIRMWARE_INFO:START -->
| Tài nguyên | Sử dụng |
|---|---:|
| Flash | ~1.25 MB trên phân vùng app 3 MB (41.6 %) |
| RAM nội bộ | ~70 KB trên 320 KB (21.9 %) |
| PSRAM | Board 2 MB; luồng PCM, WebSocket RX, TX slot, buffer radio |
<!-- FIRMWARE_INFO:END -->

---

## Tính năng

- Kết nối trực tiếp Gemini Live (WebSocket), gửi PCM 16 kHz và nhận PCM 24 kHz.
- **Trò chuyện trực tiếp với Gemini:** hỏi đáp bằng giọng nói theo thời gian thực, không qua server trung gian.
- Hội thoại bán song công: micro được tắt trong lúc thiết bị đang trả lời.
- Dừng trợ lý bằng giọng nói: **“dừng”**, **“kết thúc”**, **“tạm biệt”**, **“stop”**, …
- Màn hình SSD1306 SPI 128×64: đồng hồ, ngày, pin, thời tiết, trạng thái kết nối.
- Đồng hồ 12/24 giờ (mặc định 12 giờ, hiện SA/CH), lưu lựa chọn vào NVS.
- RoboEyes khi rảnh; giao diện tiếng Việt có dấu.
- Chọn phiên bản Gemini 3.1/3.8 bằng giọng nói (mặc định 3.1), lưu NVS.
- Báo thức/nhắc nhở: nhiều lịch, lặp theo thứ, trừ ngày, lưu NVS.
- Lịch hẹn/sự kiện một lần: nhắc trước 60 phút và đúng giờ, lưu lại câu nhắc
  bằng giọng của trợ lý và phát lại khi đến hạn.
- Xem lịch hẹn bằng giọng nói hoặc màn hình sự kiện.
- Đếm ngược/hẹn giờ ngắn tối đa 60 phút với màn hình đồng hồ số; tạm
  dừng/tiếp tục bằng GP1, hủy bằng giọng nói khi đang tạm dừng.
- Quản lý âm lượng dùng chung cho Gemini, chuông và radio.
- Kiểm tra mức pin bằng giọng nói: **“kiểm tra mức pin”**, **“pin còn bao nhiêu %”**.
- Bật/tắt đèn LED tích hợp bằng giọng nói: **“bật đèn”**, **“tắt đèn”**.
- Đổi màu đèn LED: **“mở đèn đỏ”**, **“bật đèn xanh dương”**, **“đổi màu đèn sang tím”**.
- Đèn tự tắt khi thiết bị chuyển sang màn hình RoboEyes nghỉ.
- Radio Internet: VOV Giao Thông TP.HCM/Hà Nội, VOV1, VOV2, VOV3, VOH FM 99.9.
- Podcast tiếng Việt: tìm theo chủ đề, lưu 100 kết quả, hiện danh sách tự
  cuộn, chọn bằng tên hoặc số thứ tự; có tập tiếp/trước và mở lại tập gần nhất.
- Lịch dương và lịch âm; xem lịch âm cho một ngày bất kỳ.
- Portal cấu hình Wi-Fi ngay trên thiết bị: AP mở, mã QR trên màn hình và
  dropdown chọn mạng từ danh sách quét được.
- Tự động tắt micro sau 2 phút không hội thoại; phiên Gemini vẫn giữ ấm.
- Hẹn giờ ngủ: **“đặt chế độ nghỉ sau 30 phút”**; hết giờ tự vào deep sleep.
- Tắt máy bằng giọng nói: **“đi ngủ”**, **“tắt máy”** - vào deep sleep ngay,
  chạm GP1 để đánh thức.
- Deep sleep sau 5 phút tạm dừng; chạm GP1 để đánh thức (khởi động lại và kết
  nối lại Gemini).

---

## Phần cứng cần thiết

| Linh kiện | Ghi chú |
|---|---|
| ESP32-S3 Super Mini | 4 MB flash, 2 MB PSRAM |
| INMP441 | Micro I2S |
| MAX98357A | Amplifier I2S mono |
| SSD1306 128×64 SPI | Màn hình OLED |
| Cảm biến chạm GP1 hoặc nút nhấn | Tạm dừng / tiếp tục / vào cài đặt |
| Pin Li-ion/LiPo 1S 3.7 V | Hàn vào pad `B+`/`B-` mặt sau; board sạc qua USB-C |
| Công tắc gạt nguồn | Khuyến khích; Đóng/ngắt nguồn chính từ pin |
| Chia áp 100k/100k | Không bắt buộc; 2 điện trở 100k, dùng để đo pin trên GP2 |
| Loa | Kết nối với MAX98357A |

Board ESP32-S3 Super Mini có mạch sạc Li-ion 1S tích hợp ở mặt sau với hai pad
`B+`/`B-` (thường dùng TP4054). Kiểm tra biến thể board: nếu không có pad sạc,
dùng module TP4056 ngoài (`OUT+` → `5V`, `OUT-` → `GND`). Chi tiết cách đấu và
lưu ý an toàn: [DOCUMENT.md §2.3](DOCUMENT.md#23-sạc-pin).

Sơ đồ chân GPIO và ghi chú đấu dây:
[xem DOCUMENT.md §2.2](DOCUMENT.md#22-sơ-đồ-chân).

---

## Yêu cầu phần mềm

- [PlatformIO](https://platformio.org/) (CLI hoặc extension cho VS Code).
- Python 3 (PlatformIO dùng để chạy các script trong `tools/`).
- Driver USB-Serial/JTAG của ESP32-S3 (Linux thường có sẵn; Windows cần driver
  tương ứng với board).
- Tài khoản Google và **Gemini API key** có quyền dùng model Gemini Live.

---

## Lấy Gemini API key

Firmware dùng **Gemini API key** tạo từ Google AI Studio. Đây là loại key dùng
trực tiếp với Gemini API, không phải OAuth/service account của Google Cloud
Vertex AI.

1. Mở [Google AI Studio](https://aistudio.google.com/) và đăng nhập bằng tài
   khoản Google.
2. Vào trang [API Keys](https://aistudio.google.com/app/apikey).
3. Chọn **Create API key** (hoặc **Get API key**).
4. Chọn một Google Cloud project có sẵn hoặc để AI Studio tạo project mới.
5. Sao chép key vừa tạo. Key thường có dạng `AIza...`.
6. Dán key vào một trong hai nơi:
   - Portal cấu hình trên thiết bị (mục **Cấu hình lần đầu** bên dưới), hoặc
   - Biến `GEMINI_API_KEY` trong `include/secrets.h`.

```c
#define GEMINI_API_KEY "AIza...your-key..."
```

Lưu ý:

- Key cần có quyền truy cập model Gemini Live đang dùng. Firmware hỗ trợ
  `GEMINI_MODEL_31` (`models/gemini-3.1-flash-live-preview`, mặc định) và
  `GEMINI_MODEL_38` (`models/gemini-3.8-live`) trong `src/config.h`; có thể đổi
  bằng giọng nói. Nếu model chưa khả dụng cho tài khoản/khu vực của bạn, hãy
  chọn model Live khác mà key được phép dùng.
- Gói miễn phí của Gemini API có giới hạn hạn mức. Nếu kết nối bị đóng ngay sau
  khi gửi setup, kiểm tra hạn mức/quyền của key trước.
- **Không chia sẻ key** và **không commit** `include/secrets.h` lên GitHub.
  `include/secrets.h` đã nằm trong `.gitignore`.
- Nếu nghi ngờ key bị lộ, hãy xóa key trong AI Studio và tạo key mới.

---

## Cài đặt nhanh

```bash
git clone <repo-url> sen
cd sen

# Tạo file cấu hình cục bộ (không commit file này)
cp include/secrets.example.h include/secrets.h

# Biên dịch
pio run

# Nạp firmware
pio run -t upload

# Xem log nếu cần
pio device monitor
```

Cổng nạp thường là `/dev/ttyACM0` trên Linux, `COMx` trên Windows. Kiểm tra
bằng:

```bash
pio device list
```

---

## Cấu hình lần đầu

Thông tin đăng nhập được lưu trong NVS (namespace `gemini`) và không mất khi
reset.

### Cách 1 - Portal trên thiết bị

Khi chưa có Wi-Fi/API key, hoặc giữ GP1 khoảng 3 giây:

1. Kết nối Wi-Fi **`Gemini-Setup`** (mạng mở, không mật khẩu). Màn hình hiển thị
   mã QR của `http://192.168.4.1/`; quét mã để mở trang cấu hình.
2. Mở `http://192.168.4.1/` nếu cổng captive không tự mở.
3. Chọn mạng Wi-Fi 2.4 GHz từ danh sách quét được (mạng đang lưu vẫn hiện nếu bị
   ẩn), nhập mật khẩu và Gemini API key.
4. Lưu; thiết bị khởi động lại và tự kết nối.

Portal chỉ dùng danh sách Wi-Fi quét được, không có ô nhập SSID thủ công và
không chọn múi giờ. Múi giờ lấy mặc định `Asia/Ho_Chi_Minh` trong NVS; bấm
**Quét lại** nếu danh sách chưa hiện mạng cần chọn.

Nếu mạng đã lưu không truy cập được, portal sẽ tự mở ở lần khởi động sau.

### Cách 2 - Ghi sẵn trong `include/secrets.h`

```c
#define WIFI_SSID      "ten-wifi-2.4ghz"
#define WIFI_PASSWORD  "mat-khau-wifi"
#define GEMINI_API_KEY "google-ai-studio-key"
```

Các giá trị này chỉ là mặc định cho lần khởi động đầu. Giá trị nhập qua portal
sẽ được ưu tiên.

> `include/secrets.h` đã nằm trong `.gitignore`. Không commit API key hoặc mật
> khẩu Wi-Fi lên GitHub.

---

## Điều khiển bằng nút GP1

| Thao tác | Chức năng |
|---|---|
| Nhấn ngắn | Tạm dừng / tiếp tục trợ lý; đóng màn hình lịch/danh sách podcast; tắt radio/podcast |
| Giữ ~3 giây | Mở portal cấu hình (giữ nguyên thông tin đã lưu) |
| Giữ ~3 giây trong portal | Thoát và khởi động lại nếu cấu hình đã đầy đủ |

Sau khi kết nối Gemini thành công (kể cả khi tiếp tục bằng GP1), thiết bị phát
một chuông hai nốt.

---

## Cách hoạt động

| Trạng thái | Khi nào | Thiết bị làm gì |
|---|---|---|
| Đang nghe | Sau khi kết nối Gemini | Micro mở, hỏi bất kỳ lúc nào |
| Tạm dừng (tắt micro) | 2 phút không hội thoại, hoặc nhấn ngắn GP1 | Tắt micro nhưng **giữ phiên Gemini/Wi-Fi**; màn hình chuyển sang RoboEyes. Nhấn GP1 để nói tiếp gần như tức thì |
| Deep sleep | 5 phút ở trạng thái tạm dừng, hoặc khi ra lệnh “đi ngủ”/“tắt máy” | Đóng phiên, tắt màn hình; chạm GP1 để đánh thức (khởi động lại, kết nối lại) |
| Radio/podcast | Khi mở đài hoặc podcast | Micro tắt, phiên Gemini vẫn mở nhưng âm thanh Gemini bị bỏ; nhấn ngắn GP1 để dừng radio (micro mở lại ngay) |
| Hẹn giờ nghỉ | Khi hết giờ hẹn | Dừng radio, tắt micro và vào deep sleep |

Trợ lý giữ phiên Gemini ấm suốt từ lúc boot đến khi deep sleep; “tạm dừng” chỉ
tắt micro, không ngắt kết nối. Báo thức hoặc sự kiện đang chờ vẫn đánh thức được
thiết bị khỏi deep sleep. Thiết bị không tự ngủ khi radio đang phát, trừ khi có
hẹn giờ nghỉ hoặc lệnh “đi ngủ”/“tắt máy”.

---

## Các lệnh thoại

### Dừng trợ lý

Nói một trong các cụm:

> “dừng”, “dừng lại”, “ngừng”, “tạm dừng”, “kết thúc”, “tạm biệt”, “thôi”,
> “tắt”, “không cần nữa”, “stop”, “goodbye”, …

Thiết bị để Gemini nói câu tạm biệt ngắn rồi mới tạm dừng (tối đa 8 giây).
“Đi ngủ” và “tắt máy” không dùng để tạm dừng; chúng vào deep sleep ngay.

### Báo thức và nhắc nhở

| Câu nói | Kết quả |
|---|---|
| “Đặt báo thức lúc 5 giờ 30 mỗi sáng” | Báo thức hằng ngày |
| “Đặt báo thức 5 giờ 30 mỗi ngày trừ thứ 7 và chủ nhật” | Lặp thứ 2 → thứ 6 |
| “Đặt báo thức lúc 6 giờ vào các ngày thứ 2, thứ 4, thứ 6” | Lặp các thứ đã nêu |
| “Đặt báo thức lúc 8 giờ thứ 7 và chủ nhật” | Lặp cuối tuần |
| “Đặt báo thức sau 10 giờ nữa” | Nhắc một lần theo khoảng thời gian |
| “Đặt nhắc nhở sau 30 phút nữa” | Nhắc một lần |
| “Có bao nhiêu báo thức?” | Đọc số lượng |
| “Liệt kê các báo thức” | Đọc danh sách kèm giờ và tên, mở màn hình |
| “Có bao nhiêu báo thức đang đặt?” | Đọc số lượng báo thức |
| “Hủy báo thức uống thuốc” | Hủy theo tên |
| “Hủy tất cả báo thức” | Hủy toàn bộ |

Tối đa **10 báo thức**. Báo thức lặp tự lên lịch lại sau khi reo; báo thức một
lần tự xóa. Báo thức bị lỡ quá 15 phút (do thiết bị tắt) sẽ được bỏ qua thay vì
reo muộn.

### Lịch hẹn và sự kiện

| Câu nói | Kết quả |
|---|---|
| “Đặt lịch hẹn khám bệnh lúc 9 giờ 30 ngày 5 tháng 12” | Sự kiện một lần |
| “Tạo lịch sự kiện họp lớp 19 giờ ngày mai” | Sự kiện một lần |
| “Tạo nhắc nhở đóng tiền điện vào 8 giờ sáng thứ 2 tuần sau” | Sự kiện một lần |
| “Liệt kê sự kiện” / “lịch hẹn của tôi” | Đọc danh sách và mở màn hình sự kiện |
| “Có bao nhiêu sự kiện?” | Đọc số lượng sự kiện |
| “Hủy sự kiện khám bệnh” | Hủy theo tên |
| “Hủy tất cả sự kiện” | Hủy toàn bộ |

Tối đa **5 sự kiện**. Mỗi sự kiện nhắc **trước 60 phút** và **đúng giờ**. Câu
xác nhận của trợ lý được lưu thành clip 12 kHz (tối đa ~6 giây) trong SPIFFS và
phát lại khi nhắc. Khi nhắc, thiết bị tạm tắt micro vài giây để phát clip nhưng
**vẫn giữ kết nối Gemini**; phiên làm việc không bị tạm dừng và micro hoạt động
lại ngay sau clip. Báo thức cũng giữ phiên Gemini nếu thiết bị đang hoạt động.
Các lệnh tạo/liệt kê/hủy sự kiện không kích hoạt chế độ dừng, kể cả khi câu nói
có “thôi” hoặc “tắt”. Sự kiện bị lỡ quá 15 phút sẽ được bỏ qua. Nếu thiết bị
reset ngay sau khi reo T0 nhưng chưa hoàn tất, sự kiện sẽ reo lại một lần nếu
vẫn còn trong 15 phút. Khác với báo
thức, sự kiện không lặp theo tuần.

### Đếm ngược

| Câu nói | Kết quả |
|---|---|
| “Đếm ngược 10 phút” | Bắt đầu từ 10:00 |
| “Hẹn giờ 1 giờ” | Bắt đầu từ 60:00 |
| “Đếm ngược 90 giây” | Bắt đầu từ 01:30 |
| “Hủy đếm ngược” / “Kết thúc” / “Hủy” khi đang tạm dừng | Hủy bộ đếm |

Tối đa **60 phút**. Khi đếm ngược chạy, micro tắt nhưng **phiên Gemini vẫn giữ
ấm**; màn hình hiện đồng hồ số. Chạm **GP1** để tạm dừng - micro mở lại gần như
tức thì (icon micro ở góc phải dưới); nói “kết thúc” / “hủy” / “hủy đếm ngược”;
chạm lần nữa để tiếp tục. Khi hết giờ, thiết bị phát chuông rồi mở micro trở lại
và về màn hình chính.

### Âm lượng

> “Tăng âm lượng lên 80%”, “giảm âm lượng”, “giảm âm lượng xuống 50%”,
> “âm lượng hiện tại bao nhiêu”.

Một mức 0-100 % dùng chung cho Gemini, chuông/báo thức và radio.

### Hẹn giờ nghỉ / ngủ

> “Đặt chế độ nghỉ sau 30 phút”, “hủy chế độ nghỉ”, “còn bao lâu thì nghỉ”.

Khi hết giờ, thiết bị dừng radio (nếu đang phát), tắt micro và vào deep sleep.
Báo thức hoặc sự kiện đang chờ vẫn có thể đánh thức thiết bị; sau khi wake, Gemini
kết nối lại từ đầu.

Muốn ngủ ngay, nói **“đi ngủ”**, **“ngủ đi”**, **“tắt máy”** hoặc **“vào chế độ
ngủ”**. Thiết bị nói một câu xác nhận ngắn rồi vào deep sleep; chạm GP1 để đánh
thức. Khác với hẹn giờ nghỉ, lệnh này có hiệu lực ngay và không lưu vào NVS.

### Radio Internet

> “Mở đài VOV1”, “mở đài VOV Giao Thông”, “mở VOV2”, “mở VOH FM 99.9”.

Các kênh hỗ trợ:

| Kênh | Từ khóa |
|---|---|
| VOV Giao Thông TP.HCM (mặc định) | `vov_giao_thong`, `vov_giao_thong_hcm` |
| VOV Giao Thông Hà Nội | `vov_giao_thong_hn` |
| VOV1 | `vov1` |
| VOV2 | `vov2` |
| VOV3 | `vov3` |
| VOH FM 99.9 | `voh_fm999` |

Nhấn ngắn GP1 để tắt radio; micro mở lại ngay vì phiên Gemini vẫn được giữ ấm.
Thiết bị không ngủ khi radio đang phát, trừ khi hẹn giờ nghỉ đã được đặt hoặc
người dùng ra lệnh “đi ngủ”/“tắt máy”.

### Podcast

> “Mở podcast về công nghệ”, “mở podcast nói về tâm lý học”,
> “Cà phê công nghệ”, “số 3”, “tìm tiếp”, “tập tiếp theo”, “tập trước”,
> “mở podcast đang nghe đó”, “mở podcast lần trước”.

Podcast chỉ tìm nội dung tiếng Việt, không giới hạn thời lượng tập. Sau khi tìm,
thiết bị tải tối đa 100 kết quả, lưu vào `/podcast.cache` và hiện 5 kết quả mỗi
trang. Nói **“tìm tiếp”**, **“tiếp tục tìm thêm”** hoặc **“xem thêm”** để đọc
trang kế tiếp từ file đã lưu, không tải lại. Tên tập được xuống dòng đầy đủ,
không cắt bớt, và cả trang tự cuộn lên mượt rồi lặp lại để đọc. Nói tên tập hoặc
số thứ tự (“số 3”) để phát; nhấn ngắn GP1 để đóng danh sách. Khi tập phát xong,
thiết bị tự dừng và trở về màn hình đồng hồ.

Vị trí đang nghe được lưu vào NVS. Nói **“mở podcast đang nghe đó”**,
**“mở podcast lần trước”** hoặc **“nghe tiếp podcast”** để mở lại tập gần nhất;
MP3/WAV tiếp tục từ vị trí đã lưu, M4A phát lại từ đầu. Kết quả tìm kiếm được
giữ trong `/podcast.cache` và bị xóa khi tìm chủ đề mới. Vì Gemini bị ngắt khi
phát podcast, hãy nhấn GP1 để dừng trước khi nói “tập tiếp theo”; danh sách kết
quả vẫn được giữ.

### Lịch dương và lịch âm

| Câu nói | Kết quả |
|---|---|
| “Mở lịch” / “hiện lịch” | Lịch tháng hiện tại |
| “Mở lịch tháng 12 năm 2026” | Lịch tháng được yêu cầu |
| “Mở lịch âm” / “hôm nay âm lịch là ngày mấy” | Lịch âm hôm nay |
| “Ngày 20 tháng 11 lịch âm như thế nào” | Lịch âm của ngày dương được nêu |
| “Xem lịch âm ngày mai” / “hôm qua” | Lịch âm tương đối |
| “Đóng lịch” / “thoát lịch” / “quay lại đồng hồ” | Đóng màn hình lịch |

Màn hình lịch tự đóng sau 60 giây; nhấn ngắn GP1 cũng đóng ngay.

### Thời gian

> “Mấy giờ rồi?”, “hôm nay là ngày mấy?”, “hôm nay thứ mấy?”.

> “Đặt kiểu giờ 12 giờ”, “chuyển sang 24 giờ”, “đang dùng kiểu giờ nào?”.

Kiểu giờ được lưu vào NVS và giữ sau khi khởi động lại. Mặc định là 12 giờ với
hậu tố **SA** (sáng) / **CH** (chiều).

### Phiên bản Gemini

> “Đổi gemini 3.8”, “đổi mô hình 3.8”, “đổi phiên bản 3.1”,
> “đang dùng mô hình nào?”.

Mặc định là **3.1** (`models/gemini-3.1-flash-live-preview`); bản 3.8 dùng
`models/gemini-3.8-live`. Lựa chọn được lưu vào NVS. Vì model nằm trong gói setup
của WebSocket, thiết bị nói một câu xác nhận ngắn rồi mới kết nối lại phiên mới
(vài giây); phiên cũ không được resume sang model khác.

---

## Màn hình hiển thị

- Đồng hồ và ngày ở phía trên; giờ dùng font khối 3×. Ở chế độ 12 giờ, giờ
  không có số 0 đứng đầu (`1:13`) và hậu tố `SA`/`CH` nằm cạnh số phút, căn
  đỉnh. Dấu `:` được thu hẹp 3 px mỗi bên để đồng hồ gọn hơn.
- Icon pin 16×8 ở góc phải trên, hiển thị 8 mức và khung sạc. Điện áp đầy được
  hiệu chỉnh theo board thực tế (4.18 V).
- Icon mức tín hiệu Wi-Fi nằm ngay bên trái icon pin, lấy từ RSSI. Mất kết nối
  hiện `wifi-0`.
- Khi có báo thức đang chờ, icon chuông 8×8 xuất hiện bên phải chữ số giờ,
  căn đáy với chữ số. Khi có sự kiện/lịch hẹn, icon cờ 8×8 nằm trên dòng ngày,
  căn đáy với chữ ngày. Hai icon có thể hiện cùng lúc.
- Icon trạng thái ở góc phải dưới: micro (đang nghe), stop (micro đang tắt,
  nhưng phiên Gemini vẫn ấm), vòng tròn mũi tên (đang kết nối), loa (đang nói).
- Danh sách báo thức hoặc sự kiện mở bằng giọng nói sẽ hiện riêng trên màn
  hình và tự đóng sau 60 giây; nhấn ngắn GP1 để đóng ngay.
- Danh sách podcast hiện tên tập đầy đủ, tự cuộn lên mượt và lặp lại; nói tên
  hoặc số thứ tự để phát, nhấn ngắn GP1 để đóng.
- Đếm ngược hiện tiêu đề và đồng hồ số `MM:SS` căn giữa, không có dòng hướng dẫn
  hay chữ “HỦY”. Khi tạm dừng, góc phải dưới hiện icon đang kết nối hoặc micro
  (đã sẵn sàng nghe lệnh hủy).
- Icon thời tiết 24×24 ở góc trái dưới, kèm nhiệt độ và độ ẩm. Icon vẫn hiển
  thị khi radio/podcast đang phát; tên đài và icon radio nằm ở phía bên phải.
- Khi phát radio: hiện tên đài ngắn (`VOVGT.SG`, `VOVGT.HN`, `VOV1`, …) và icon
  radio.
- Khi phát podcast: icon podcast ở góc phải dưới.
- Sau 2 phút không hội thoại: màn hình chuyển sang RoboEyes.

---

## Cấu hình

Các tham số build-time nằm trong [`src/config.h`](src/config.h); nội dung hướng
dẫn Gemini nằm trong [`src/system_prompt.h`](src/system_prompt.h).

---

## Sự cố thường gặp

| Hiện tượng | Xử lý nhanh |
|---|---|
| Không vào được portal | Kết nối Wi-Fi `Gemini-Setup` (mạng mở), mở `http://192.168.4.1/`, hoặc giữ GP1 khoảng 3 giây để mở lại portal. |
| Không có âm thanh | Kiểm tra MAX98357A `SD` nối 3V3 và loa đúng cực; INMP441 `L/R` nối GND; nhấn GP1 để dừng radio trước khi dùng Gemini. |
| Âm thanh trả lời bị ngắt quãng | Wi-Fi yếu là nguyên nhân phổ biến; đưa thiết bị lại gần router hoặc tăng `PLAYBACK_PREBUFFER_MAX_MS` trong `src/config.h`. |
| Gemini không nghe rõ | Tăng `MIC_GAIN_FACTOR` trong `src/config.h`; kiểm tra micro không bị che bởi vỏ hộp. |
| Radio không phát | Radio cần Wi-Fi; thử mạng khác nếu HLS/VPN bị chặn. |
| Không thấy thời tiết | Chờ khoảng 10 giây sau khởi động và kiểm tra kết nối Wi-Fi. |
| Lịch âm sai ngày | Múi giờ mặc định `Asia/Ho_Chi_Minh` (lưu trong NVS); lịch âm dùng UTC+7. |
| Nạp firmware lỗi USB-Serial/JTAG | Xem quy trình ROM loader và phục hồi bootloader trong [DOCUMENT.md §14](DOCUMENT.md#14-xử-lý-sự-cố). |

### Kiểm tra tình trạng thiết bị

> “Kiểm tra kết nối”, “kiểm tra thiết bị”, “âm thanh bị giật”, “micro không nghe rõ”.

Thiết bị gọi `get_status` và đọc RSSI, số lần reconnect, frame mic bị mất,
underrun, dung lượng RAM/PSRAM còn trống và thời gian hoạt động. Hữu ích khi
không có cáp USB để xem log.

Chi tiết đầy đủ, log serial và chẩn đoán nâng cao:
[xem DOCUMENT.md §14](DOCUMENT.md#14-xử-lý-sự-cố).

---

## Bảo mật

Đây là prototype: TLS chưa kiểm tra chứng chỉ và API key được lưu dạng plaintext
trong NVS. Danh sách đầy đủ các hạn chế:
[xem DOCUMENT.md §15](DOCUMENT.md#15-hạn-chế-đã-biết).

---

## Giấy phép và ghi công

- Bản quyền: © 2026 copthuy.
- Mã nguồn dự án: GPL-3.0 - xem [LICENSE](LICENSE).
- [`ESP32-audioI2S` 2.0.6](https://github.com/schreibfaul1/ESP32-audioI2S): GPL-3.0.
- [`lvgl`](https://github.com/lvgl/lvgl): MIT.
- [`ArduinoJson`](https://github.com/bblanchon/ArduinoJson): MIT.
- [`RoboEyes v1.1.2`](https://github.com/FluxGarage/RoboEyes), GPL-3.0 (lấy qua `lib_deps`, patch khi build).
- Thuật toán lịch âm tham khảo từ [`copthuy/amlich`](https://github.com/copthuy/amlich)
  (dựa trên nghiên cứu của Hồ Ngọc Đức).
- Icon thời tiết/trạng thái được tạo và chuyển đổi trong `tools/` và `docs/`.

Nếu bạn dùng lại dự án, hãy giữ ghi công cho các thư viện và tác giả gốc.
