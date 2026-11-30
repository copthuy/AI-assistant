# Trợ lý giọng nói Gemini Live trên ESP32-S3 - Tài liệu phát triển

Tài liệu này mô tả chi tiết bên trong firmware: phần cứng, tác vụ, luồng dữ
liệu, ranh giới module, gọi tool Gemini, lưu trữ, hệ thống build và quy ước.
Phần cài đặt và lệnh thoại dành cho người dùng: xem [README.md](README.md).

---

## 1. Tổng quan

Firmware là ứng dụng Arduino/PlatformIO độc lập cho **ESP32-S3 Super Mini**.
Thiết bị kết nối trực tiếp với **Google Gemini Live** qua WebSocket, truyền PCM
từ micro INMP441, phát âm thanh trả lời 24 kHz qua MAX98357A và điều khiển màn
hình OLED SSD1306 128×64 với đồng hồ, thời tiết, RoboEyes, lịch, báo thức,
lịch hẹn/sự kiện và đồng hồ đếm ngược.

Các lựa chọn thiết kế chính:

- Không có backend cloud; thiết bị nói chuyện trực tiếp với Gemini.
- Giọng nói bán song công: micro tắt trong khi phát câu trả lời.
- Buffer luồng âm thanh lớn và buffer nhận WebSocket nằm trong PSRAM.
- Báo thức lặp theo tuần, sự kiện một lần có clip nhắc bằng giọng trợ lý, âm
  lượng và thông tin Wi-Fi/Gemini vẫn còn sau khi khởi động lại nhờ NVS/SPIFFS.
- Trình phát radio/podcast sở hữu I2S1 khi hoạt động; đường loa Gemini tạm dừng
  rồi được khôi phục sau.
- Các tool Gemini được đăng ký trong một bảng trung tâm
  (`src/net/gemini_tools.cpp`) để tầng transport không cần sửa theo từng lệnh.

Bản build tham chiếu hiện tại:

<!-- FIRMWARE_INFO:START -->
| Tài nguyên | Sử dụng |
|---|---:|
| Flash | ~1.25 MB trên phân vùng app 3 MB (41.7 %) |
| RAM nội bộ | ~70 KB trên 320 KB (21.9 %) |
| PSRAM | Board 2 MB; luồng PCM, WebSocket RX, TX slot, buffer radio |
<!-- FIRMWARE_INFO:END -->

---

## 2. Phần cứng

### 2.1 Danh sách linh kiện

| Linh kiện | Mục đích |
|---|---|
| ESP32-S3 Super Mini, 4 MB flash, 2 MB PSRAM | MCU chính |
| INMP441 | Micro I2S |
| MAX98357A | Amplifier class-D mono I2S |
| SSD1306 128×64 OLED, SPI | Màn hình |
| Cảm biến chạm GP1 hoặc nút nhấn | Tạm dừng/tiếp tục/cài đặt |
| Pin Li-ion/LiPo 1S 3.7 V | Hàn vào pad `B+`/`B-` mặt sau; board sạc qua USB-C |
| Công tắc gạt nguồn | Khuyến khích; Đóng/ngắt nguồn chính từ pin |
| Chia áp 100k/100k | Không bắt buộc; 2 điện trở 100k, đo pin trên GP2 |
| Loa | Kết nối với MAX98357A |

### 2.2 Sơ đồ chân

Mọi định nghĩa chân nằm trong `src/config.h`.

| Tín hiệu | GPIO | Ghi chú |
|---|---:|---|
| OLED SCK | 7 | Hardware SPI |
| OLED MOSI | 6 | Hardware SPI |
| OLED CS | 3 | |
| OLED DC | 4 | |
| OLED RESET | 5 | |
| INMP441 SCK | 9 | I2S0 BCLK |
| INMP441 WS | 8 | I2S0 word select |
| INMP441 SD | 10 | I2S0 data in |
| MAX98357A BCLK | 11 | I2S1 BCLK |
| MAX98357A LRC | 12 | I2S1 word select |
| MAX98357A DIN | 13 | I2S1 data out |
| GP1 nút/cảm biến chạm | 1 | Mặc định active-high |
| GP2 đo pin | 2 | ADC, chia áp 1:1 |
| WS2812 onboard | 48 | Tắt ngay khi khởi động |

Ghi chú đấu dây:

- `SD` của MAX98357A nối 3V3; không có mute amplifier bằng phần mềm.
- `L/R` của INMP441 nối GND, chọn kênh trái.
- Chia áp pin là `BAT+ → 100k → GP2 → 100k → GND` trừ khi đổi
  `BATTERY_DIVIDER_RATIO`. `BAT+` chính là pad `B+` ở mặt sau board.
- Màn hình được lật cả hai trục (`DISPLAY_MIRROR_X/Y = true`).
- Nếu dùng nút nhấn nối GND thay cho cảm biến chạm active-high, đặt
  `CONFIG_BUTTON_ACTIVE_HIGH` bằng `0`.

### 2.3 Sạc pin

Board ESP32-S3 Super Mini có mạch sạc Li-ion 1S tích hợp (thường là TP4054 -
kiểm tra kỹ biến thể board). Mặt sau board có hai pad **`B+`** và **`B-`** để
hàn trực tiếp cell Li-ion/LiPo 3.7 V (đầy 4.2 V); board tự sạc qua USB-C.

- **`B+`** là cực dương cell, **`B-`** là cực âm/GND. Không đảo cực.
- Một số board có cặp pad cấu hình dòng sạc ở mặt sau: để hở ~100 mA, nối tắt
  để ~300 mA. Chỉ nối tắt khi cell và cáp USB chịu được; mặc định nên để hở.
- Mạch sạc tự dừng khi đầy và cho phép vừa sạc vừa chạy. Nên dùng cell có
  mạch bảo vệ (PCM/BMS) và không để cell phồng.
- LED xanh (nếu có) nhấp nháy khi chưa gắn pin là bình thường.
- Mạch sạc **không** đưa điện áp pin ra ADC. Muốn hiển thị % pin vẫn cần chia áp
  `B+ → 100k → GP2 → 100k → GND` như §2.2.
- Kiểm tra mặt sau board trước khi hàn: một số biến thể Super Mini không có mạch
  sạc/pad `B+`. Khi đó dùng module sạc ngoài (TP4056) và đấu `OUT+` vào `5V`,
  `OUT-` vào `GND` của board.

### 2.4 Định dạng âm thanh

| Chiều | Định dạng |
|---|---|
| Micro → Gemini | 16 kHz, mono, PCM 16-bit, base64 trong JSON |
| Gemini → loa | 24 kHz, mono, PCM 16-bit |
| Radio/podcast Internet | HLS/AAC (dự phòng MP3-in-TS) qua MAX98357A |

Micro được khuếch đại +6 dB (`MIC_GAIN_FACTOR` 4.0) và qua bộ soft-limiter
trước khi gửi Gemini, để giọng nói ở xa vẫn rõ mà không bị méo gắt khi nói lớn.
Ngưỡng RMS cục bộ cho nhãn "Đang nghe" được nâng tương ứng lên 1600.

### 2.5 Vỏ hộp 3D

Vỏ hộp được thiết kế trong [FreeCAD](https://www.freecad.org/). Tệp nguồn và
các bản in nằm trong thư mục `3d-box/`:

| Tệp | Mục đích |
|---|---|
| `box.FCStd` | Mô hình nguồn FreeCAD |
| `box-Box.3mf` | Bản in phần thân hộp |
| `box-Bottom Cover.3mf` | Bản in nắp đáy |

---

## 3. Kiến trúc runtime

### 3.1 Tác vụ

| Tác vụ | Core | Stack | Ưu tiên | Trách nhiệm |
|---|---:|---:|---:|---|
| `main` (Arduino loop) | 1 | mặc định | 1 | Trạng thái UI, nút, pin, thăm dò thời tiết, báo thức, ngủ |
| `net` | 0 | 24 KB | 4 | Vòng đời Wi-Fi, WebSocket Gemini, điều phối tool |
| `mic` | 1 | 6 KB | 5 | Đọc INMP441, dựng frame JSON base64 |
| `spk` | 1 | 4 KB | 6 | Giải mã luồng PCM Gemini ra MAX98357A |
| `radio` | 0 | 16 KB | 4 | Phát HLS, sở hữu I2S1 khi hoạt động |
| `weather` | 0 | 8 KB | 2 | Định vị theo IP + Open-Meteo |
| `roboeyes` | 1 | 8 KB | 2 | Vòng lặp hiển thị màn hình |

> Kích thước stack và độ ưu tiên là hằng số biên dịch trong các lệnh gọi
> `*_taskStart()` / `xTaskCreate*()` tương ứng.

### 3.2 Máy trạng thái hội thoại

`src/app/app_state.h` định nghĩa trạng thái dùng chung:

```text
CONV_BOOT → CONV_CONNECTING → CONV_LISTENING ⇄ CONV_SPEAKING
                   │                │
                   ├→ CONV_PAUSED   └→ CONV_RADIO
                   └→ CONV_RADIO
```

| Trạng thái | Ý nghĩa |
|---|---|
| `CONV_BOOT` | Khởi động / trước lần kết nối đầu tiên |
| `CONV_CONNECTING` | Đang kết nối Wi-Fi/Gemini |
| `CONV_LISTENING` | Frame từ micro đang được gửi |
| `CONV_SPEAKING` | Âm thanh trả lời của Gemini đang được nhận/phát |
| `CONV_PAUSED` | Micro tắt; phiên Gemini/Wi-Fi vẫn mở (ấm) |
| `CONV_RADIO` | Radio/podcast sở hữu I2S1; micro tắt, phiên Gemini vẫn mở |

`CONV_PAUSED` và `CONV_RADIO` **không** đóng WebSocket. `net_task` vẫn giữ TLS,
poll server và reconnect nền nếu cần, nên GP1 mở micro gần như tức thì. Chỉ deep
sleep mới đóng hẳn phiên.

Các atomic và queue dùng chung:

- `gConv`, `gTurnComplete`, `gFlushPlayback`, `gPaused`, `gMicMuted`,
  `gStopRequested`
- `gLastVoiceMs`, `gLastConversationMs`
- `gPcmOut` - buffer luồng PSRAM cho PCM 24 kHz đã giải mã
- `gTxReady` / `gTxFree` - slot PSRAM cho JSON micro gửi đi
- `gWsRxBuf` - buffer ghép lại WebSocket trong PSRAM
- Bộ đếm: `gDroppedChunks`, `gOverflows`, `gReconnects`, `gRecycles`, `gUnderruns`

### 3.3 Luồng dữ liệu âm thanh

```text
INMP441 ──I2S0──> mic_task ──base64 JSON──> gTxReady ──> net_task ──WSS──> Gemini
                                                                          │
Gemini ──WSS──> net_task ──base64 decode──> gPcmOut ──> speaker_task ──I2S1──> MAX98357A
                                                                          │
                                            radio/podcast ──ESP32-audioI2S──┘
```

- `mic_task` chỉ gửi âm thanh ở trạng thái `CONV_LISTENING`.
- `speaker_task` nạp trước thích nghi 500-2000 ms trước khi phát: mục tiêu
  tăng 250 ms sau một lượt bị hụt frame và giảm 100 ms sau lượt sạch. Trong
  lượt, task giữ trạng thái primed; buffer cạn tạm thời chỉ gây một khoảng
  lặng ngắn ở DMA, không nạp lại toàn bộ prebuffer. Sau mỗi lượt task ghi
  thêm `SPEAK_TAIL_MS` khoảng lặng.
- `gPcmOut` là ring PSRAM 768 KB (tự lùi về 512 KB nếu thiếu bộ nhớ), khoảng
  16.4 s audio 24 kHz; prebuffer bị giới hạn dưới 1/4 dung lượng ring.
- Đường radio tạm dừng `speaker_task` trước khi cài driver I2S riêng và khôi
  phục sau khi gỡ (`speakerPathSuspend/Resume`).
- `gFlushPlayback` yêu cầu task loa xả PCM cũ còn tồn.

---

## 4. Khởi động và vòng đời

`src/main.cpp` thực hiện:

1. Khởi tạo CPU/GPIO/ADC/màn hình; tắt WS2812.
2. Nạp thông tin đăng nhập từ NVS.
3. Mở portal cấu hình nếu thiếu thông tin hoặc được yêu cầu.
4. Khởi tạo âm lượng, sleep manager, âm thanh, buffer dùng chung.
5. Áp dụng múi giờ/SNTP, nạp báo thức và sự kiện, bắt mục đã đánh thức board.
6. Kết nối Wi-Fi có timeout; mở portal nếu thất bại.
7. Chờ NTP, đồng bộ lại báo thức tuần, bắt báo thức/sự kiện đến hạn.
8. Khởi tạo Gemini, thời tiết, radio, loa, micro, event audio, countdown và các
   task mạng.
9. Chạy vòng lặp chính: nút, pin, thời tiết, sự kiện radio, báo thức, sự kiện,
   đếm ngược, timeout rảnh, hẹn giờ ngủ, deep sleep và cập nhật UI.

### 4.1 Tạm dừng, rảnh và ngủ

- `UI_IDLE_TIMEOUT_MS` (120 s) không hội thoại sẽ **tắt micro**: `gPaused=true`,
  `CONV_PAUSED`; phiên Gemini/Wi-Fi vẫn mở và màn hình hiện RoboEyes. GP1 mở micro
  lại ngay.
- `SLEEP_AFTER_PAUSE_MS` (5 phút) ở trạng thái tắt micro → deep sleep. Deep sleep
  đóng phiên; lần wake là khởi động lạnh nên Gemini phải kết nối lại.
- GP1 là nguồn đánh thức EXT1; báo thức hoặc sự kiện đang chờ thêm một timer
  đánh thức.
- Khi đếm ngược đang chạy hoặc tạm dừng, quy tắc deep sleep do không hoạt động
  bị bỏ qua để không làm mất bộ đếm.
- Tối ưu kết nối: `WIFI_TX_POWER` dùng 19.5 dBm (mức cao nhất của ESP32-S3),
  tắt modem sleep, bật TCP no-delay và retry ghi TLS từng phần thay vì cắt
  phiên khi mạng chậm; backoff Wi-Fi tối đa 10 s. NTP boot chỉ chờ 1 s
  (`alarmResync()` chạy lại khi đồng hồ đồng bộ); SPIFFS được mount sau khi
  task mạng bắt đầu để lần format đầu không làm chậm Gemini; phiên Gemini luôn
  được giữ ấm khi pause/radio và chỉ reconnect nền, nên GP1 không phải chờ bắt
  tay; TLS handshake bị giới hạn 10 s để mạng xấu thất bại nhanh và thử lại thay
  vì treo lâu.
- Hẹn giờ của sleep manager thay thế quy tắc ngủ do không hoạt động và vẫn chạy
  khi radio đang phát.
- Lệnh thoại `sleep_now` (“đi ngủ”, “tắt máy”) đặt cờ trong sleep manager; main
  loop chờ lượt xác nhận của Gemini kết thúc (hoặc tối đa 10 s) rồi mới gọi
  `enterDeepSleep()`, để câu xác nhận kịp phát. Khi radio đang phát, thiết bị ngủ
  sau khoảng 1 s.
- Phân biệt với hẹn giờ: câu có mốc thời gian như “đặt chế độ ngủ sau 5 phút”
  luôn dùng `set_sleep_timer`; `sleep_now` chỉ dành cho yêu cầu ngủ ngay, không
  có mốc thời gian. Cả hai cuối cùng đều đi qua `enterDeepSleep()`.
- Thức dậy từ deep sleep là khởi động lạnh.

Điều khiển và trạng thái dành cho người dùng: xem mục “Cách hoạt động” trong
README.

---

## 5. Giao thức Gemini Live

`src/net/gemini_live.cpp` quản lý phiên WebSocket.

### 5.1 Thông điệp setup

JSON setup chứa:

- model (`geminiModelName()`: `GEMINI_MODEL_31` mặc định hoặc `GEMINI_MODEL_38`) và giọng (`GEMINI_VOICE`)
- `responseModalities: ["AUDIO"]`
- bản ghi lời nói đầu vào (input audio transcription)
- system instruction từ `src/system_prompt.h`
- độ nhạy/thời gian VAD từ `config.h`
- nén context window
- khai báo tool từ `gemini_tools.cpp`
- handle khôi phục phiên tùy chọn

JSON được dựng dần vào buffer nháp PSRAM 24 KB. Các khai báo tool được nối từ
registry, nên mã setup không nhúng schema. Gemini yêu cầu dạng bọc
`"tools":[{"functionDeclarations":[...]}]`; `geminiToolsAppendDeclarations()`
chỉ trả về danh sách bên trong, còn `sendSetup()` thêm phần bọc.
`tools/validate_tool_declarations.py` kiểm tra cấu trúc này trước khi phát hành.

`set_gemini_version` lưu lựa chọn vào NVS rồi đặt cờ đổi model; main loop chờ
lượt xác nhận của model cũ kết thúc, sau đó `geminiRequestReconnect()` yêu cầu
net task đóng phiên. `geminiTakeReconnectRequest()` xóa handle resumption trước
khi kết nối lại, vì handle cũ thuộc model/setup trước.

### 5.2 Tái tạo phiên

`SESSION_RECYCLE_MS` (8 phút) và `goAway` từ server kích hoạt kết nối lại tại
ranh giới lượt. Backoff tăng theo cấp số nhân có jitter, tối đa 15 s.

### 5.3 Frame âm thanh

`geminiBuildAudioMessage()` mã hóa base64 frame micro 100 ms và bọc trong
`realtimeInput.audio`. Frame gửi đi dùng bốn slot PSRAM 5 KB (`TX_SLOT_*`).

### 5.4 Âm thanh đến

`extractAudio()` quét payload WebSocket tìm
`serverContent.modelTurn.parts[].inlineData.data`, giải mã base64 từng chunk và
ghi PCM vào `gPcmOut`. Quét token thô tránh phải cấp phát payload JSON âm thanh
lớn.

### 5.5 Dừng bằng giọng nói

Văn bản `inputAudioTranscription` được nối vào buffer trượt 200 ký tự.
`src/util/text_match.cpp` kiểm tra bảng cụm từ (`dừng`, `kết thúc`, `tạm biệt`,
`stop`, …). Khi khớp:

- `gStopRequested` được bật.
- Phát lại được xả nếu Gemini đang nói.
- Sau khi câu trả lời kết thúc, hoặc sau `VOICE_STOP_TIMEOUT_MS` (8 s), trợ lý
  tạm dừng.

So khớp theo cả từ/cụm từ và không phân biệt hoa thường với ASCII. Dấu tiếng
Việt được so sánh từng byte.

---

## 6. Registry tool Gemini

`src/net/gemini_tools.h/.cpp` là nguồn tham chiếu duy nhất cho các lệnh.

### 6.1 Cấu trúc

```cpp
using GeminiToolHandler =
    bool (*)(JsonVariantConst args, char* result, size_t resultLen);

struct ToolDef {
    const char* name;
    const char* declaration;   // JSON function declaration
    GeminiToolHandler handler;
};
```

`geminiToolsAppendDeclarations()` dựng mảng `tools` cho thông điệp setup.
`geminiToolsDispatch()` tra cứu lời gọi theo tên và chạy handler tương ứng.
Tên không tồn tại trả về `"Unknown function."`.

### 6.2 Các tool đã đăng ký

| Tool | Tham số | Mục đích |
|---|---|---|
| `get_current_time` | - | Ngày/giờ/múi giờ địa phương |
| `set_clock_format` | `format` (`12h`/`24h`) | Đổi kiểu hiển thị đồng hồ, lưu NVS |
| `get_clock_format` | - | Đọc kiểu giờ hiện tại |
| `set_gemini_version` | `version` (`3.1`/`3.8`) | Đổi model Gemini, lưu NVS, kết nối lại |
| `get_gemini_version` | - | Đọc phiên bản Gemini hiện tại |
| `set_alarm` | `delay_seconds` hoặc `hour`/`minute`/`day_offset`, `days`, `except_days`, `label` | Thêm báo thức |
| `cancel_alarm` | `label`, `all` | Hủy một/toàn bộ báo thức theo tên (không dùng ID) |
| `list_alarms` | `count_only` | Đếm hoặc liệt kê báo thức, mở màn hình (không đọc ID) |
| `set_event_reminder` | `title`, `year`/`month`/`day`, `hour`/`minute`, `day_offset`, `delay_seconds`, `remind_before_minutes` | Thêm sự kiện một lần, nhắc trước 60 phút và đúng giờ |
| `list_events` | `count_only` | Đếm hoặc đọc danh sách sự kiện, mở màn hình |
| `cancel_event` | `title`, `all` | Hủy một/toàn bộ sự kiện theo tên (không dùng ID) |
| `play_radio` | `channel` | Mở đài VOV/VOH |
| `search_podcast` | `query` | Tìm, lưu tối đa 100 kết quả và hiện 5 kết quả đầu (không tự phát) |
| `more_podcasts` | - | Hiện 5 kết quả kế tiếp từ file cache |
| `resume_podcast` | - | Mở lại podcast gần nhất, tiếp tục vị trí đã lưu nếu hỗ trợ |
| `select_podcast` | `name` hoặc `index` | Phát một kết quả theo tên hoặc số thứ tự (1-based) |
| `next_podcast` | - | Tập kế tiếp trong cache |
| `previous_podcast` | - | Tập trước trong cache |
| `show_lunar_calendar` | `day`, `month`, `year`, `day_offset` | Hiển thị/đọc ngày dương theo lịch âm |
| `show_month_calendar` | `month`, `year` | Hiển thị lịch tháng dương |
| `dismiss_screen` | - | Đóng màn hình lịch/âm lịch/sự kiện |
| `set_volume` | `percent` hoặc `change_percent` | Đặt/đổi âm lượng |
| `get_volume` | - | Đọc âm lượng |
| `get_status` | - | Đọc RSSI, số lần reconnect, frame mic bị mất, underrun, RAM/PSRAM và uptime |
| `get_battery` | - | Đọc phần trăm pin, điện áp và trạng thái cắm nguồn USB |
| `set_led` | `on`, `color` | Bật/tắt và đổi màu đèn LED WS2812 tích hợp |
| `start_countdown` | `hours`, `minutes`, `seconds` | Bắt đầu đếm ngược, tối đa 60 phút |
| `cancel_countdown` | - | Hủy bộ đếm đang chạy/tạm dừng |
| `set_sleep_timer` | `minutes` | Đặt/hủy đếm ngược nghỉ (có mốc thời gian) |
| `cancel_sleep_timer` | - | Hủy đếm ngược nghỉ |
| `get_sleep_timer` | - | Đọc thời gian nghỉ còn lại |
| `sleep_now` | - | Vào deep sleep ngay sau câu xác nhận; không dùng khi có mốc thời gian |

### 6.3 Thêm một lệnh

1. Thêm khai báo JSON `kDeclXxx` trong `gemini_tools.cpp`.
2. Thêm handler theo chữ ký `GeminiToolHandler`.
3. Thêm một dòng vào `kTools`.
4. Nếu handler thuộc module app mới, export một hàm nhỏ `*FromTool()` từ module
   đó.
5. Cập nhật system instruction trong `src/system_prompt.h` để Gemini biết khi
   nào gọi tool.

Không cần sửa mã WebSocket hay giao thức.

### 6.4 Quy ước tham số

- Tham số số nguyên thiếu được đọc bằng `args["key"] | default`.
- Handler ghi một câu tiếng Việt ngắn vào `result`; Gemini sẽ đọc câu đó.
- Handler trả `true` khi thành công, `false` khi lỗi đã được xử lý. Transport
  luôn trả văn bản kết quả cho Gemini.

---

## 7. Các module

### 7.1 `src/app/`

| Module | Trách nhiệm |
|---|---|
| `app_state.*` | Atomic dùng chung, luồng PCM, queue TX, cấp phát PSRAM |
| `button.*` | Chống dội 30 ms, sự kiện nhấn ngắn/dài GP1 |
| `battery.*` | ADC GP2, chia áp, ước lượng phần trăm/đang sạc, tool đọc pin |
| `status_led.*` | Bật/tắt và đổi màu WS2812 tích hợp (GP48) bằng giọng nói; tự tắt khi vào màn hình RoboEyes nghỉ |
| `portal_ui.*` | Vòng lặp portal blocking; hiện màn hình QR + hướng dẫn kết nối |
| `power.*` | Deep sleep và nguồn đánh thức |
| `alarm_types.h` | Bản ghi `Alarm` và hằng số |
| `alarm_store.*` | Lưu/nạp NVS và migrate dữ liệu cũ |
| `alarm_schedule.*` | Mặt nạ thứ, lần reo kế tiếp, văn bản lịch |
| `alarm.*` | Runtime báo thức, xử lý đến hạn, hành vi tool |
| `event_reminder.*` | Sự kiện một lần, lập lịch T-1h/T0, tool và xử lý đến hạn |
| `event_audio.*` | Capture PCM 24 kHz, lưu clip 12 kHz trong SPIFFS, phát lại |
| `countdown.*` | Bộ đếm một lần tối đa 60 phút, tạm dừng/tiếp tục, tool hủy |
| `clock_settings.*` | Kiểu giờ 12/24, lưu NVS, tool đổi/đọc |
| `gemini_settings.*` | Phiên bản Gemini 3.1/3.8, lưu NVS, tool đổi/đọc |
| `radio.*` | Trình phát HLS VOV/VOH, sở hữu I2S1, task radio |
| `podcast.*` | Tìm kiếm iTunes/Podcast Index, hiện danh sách và chọn tập theo tên/số |
| `volume.*` | Âm lượng 0-100 dùng chung, NVS, ánh xạ gain |
| `sleep_manager.*` | Hẹn giờ deep sleep một lần và lệnh ngủ ngay |
| `lunar_calendar.*` | Chuyển dương/âm, Can Chi, tiết khí |
| `screen_app.*` | Keo nối tool lịch/âm lịch và phân giải ngày |

#### Lưu trữ báo thức

`alarm_store.cpp` lưu danh sách dưới dạng JSON trong namespace NVS `alarm`, key
`list`. Khi nạp lần đầu, module migrate các key báo thức đơn cũ (`epoch`,
`repeat`, `hour`, `minute`, `label`). ID từ 1-10 và giữ nguyên cho đến khi bị
xóa. ID chỉ dùng nội bộ: tool hủy/liệt kê làm việc bằng `label`, không đọc ID
cho người dùng.

#### Lập lịch báo thức

`alarm_schedule.cpp`:

- phân tích `days`/`except_days` (tên, `T2`…`CN`, hoặc số tiếng Việt
  2-7 = thứ 2-thứ 7, 8/1 = Chủ Nhật)
- tính lần reo tuần kế tiếp bằng `mktime()` (an toàn với DST)
- tính báo thức một lần `hour:minute` với `day_offset`
- định dạng văn bản lịch cho kết quả tool

`alarm.cpp` quản lý mảng trong RAM và một mutex dùng chung giữa task mạng và
task chính. Báo thức tuần tự lên lịch lại sau khi reo; báo thức một lần bị xóa.
Báo thức trễ quá 15 phút sẽ bị bỏ qua.

#### Sự kiện và nhắc nhở có giọng nói

`event_reminder.cpp` giữ tối đa **5 sự kiện một lần**, lưu JSON trong namespace
NVS `event`, key `list` (`id`, `epoch`, `remind`, `fired`, `title`). Mỗi sự kiện
có hai mốc reo: `eventEpoch - remindBeforeMin*60` và `eventEpoch`. Hai bit
`fired` đánh dấu mốc đã reo để không lặp lại sau khi khởi động lại. Nếu T0 đã
reo nhưng chưa hoàn tất mà thiết bị reset, bit T0 được xóa để sự kiện reo lại
một lần nếu vẫn còn trong cửa sổ 15 phút. Sự kiện trễ quá 15 phút bị bỏ qua. `eventReminderNextEpoch()` được gộp với
`alarmNextEpoch()` để tính timer đánh thức deep sleep. ID sự kiện chỉ dùng nội
bộ (đặt tên file clip); tool liệt kê/hủy dùng `title`.

`event_audio.cpp` mount SPIFFS và giữ buffer 144 KB trong PSRAM. Khi
`set_event_reminder` chạy, nó bật capture; `extractAudio()` trong
`gemini_live.cpp` tee PCM 24 kHz vào buffer. Kết thúc lượt, mẫu được hạ xuống
12 kHz (trung bình từng cặp) và ghi thành `/evt<id>.pcm` (header + PCM) bởi task
`evtaudio` ưu tiên thấp. Khi nhắc, file được đọc và nhân đôi mẫu để phát ở
24 kHz. Nếu chưa có clip (model không nói, capture lỗi hoặc đang lưu), thiết bị
vẫn reo chuông và hiện chữ.

Khi nhắc, task chính **không đổi `gConv`**; chỉ bật `gMicMuted` để mic ngừng
gửi, tạm treo đường loa Gemini bằng `speakerPathSuspend()`, phát chuông và clip
qua `audio_out`, rồi trả I2S1 lại bằng `speakerPathResume()` và tắt `gMicMuted`.
Nhờ vậy phiên Gemini và trạng thái UI **không bị lệch**: icon kết nối vẫn đúng và
mic hoạt động lại ngay sau clip. Báo thức dùng cùng cơ chế (không gọi
`pauseAssistant()` nếu thiết bị đang hoạt động), nên sau chuông báo thức vẫn nói
chuyện được; nếu thiết bị đang tạm dừng thì vẫn giữ nguyên trạng thái tạm dừng.

System instruction yêu cầu Gemini, sau khi tạo sự kiện, chỉ nói một câu ngắn
bắt đầu bằng “Nhắc bạn:” gồm tên và thời gian; câu đó chính là clip được lưu.

Mỗi lượt có tool call được đánh dấu là “đang ra lệnh”: `gemini_live.cpp` làm mới
`gLastConversationMs`, xóa `gStopRequested` và bỏ qua bộ dò lệnh dừng cho đến
`turnComplete`. Nhờ vậy các câu như “thôi, hủy sự kiện…” hoặc “tắt đài…” không
làm trợ lý tạm dừng/ngắt Gemini sau khi tool chạy xong.

#### Đếm ngược

`countdown.cpp` giữ một bộ đếm trong RAM (không lưu qua reboot), tối đa 3600
giây. `start_countdown` nhận `hours`/`minutes`/`seconds`; tổng lớn hơn 3600 bị
từ chối. Khi bắt đầu, main chờ `gTurnCount` tăng và `gConv` trở về
`CONV_LISTENING` (câu xác nhận của Gemini phát xong) rồi gọi
`pauseAssistant()` - chỉ tắt micro, **không đóng phiên Gemini**. `countdownPoll()`
cập nhật thời gian còn lại, bật cờ hoàn thành khi về 0; main phát
`audioOutPlayCountdownEnd()`; sau khi chuông phát xong, `resumeAssistant()` mở
micro lại ngay và trả màn hình về đồng hồ.

GP1 khi đang chạy: `countdownPause()` + `resumeAssistant()` mở micro tức thì
(phiên vẫn ấm); màn hình vẫn là đồng hồ đếm ngược, không hiện dòng hướng dẫn hay
chữ “HỦY”, chỉ có icon nhỏ ở góc phải dưới (đang kết nối hoặc micro khi đã sẵn
sàng). Người dùng nói “hủy đếm ngược”, “kết thúc”, “hủy”; model gọi
`cancel_countdown` (hoặc bộ dò stop hủy trực tiếp khi đang tạm dừng). GP1 lần
nữa: `countdownResume()` + `pauseAssistant()` tắt micro và tiếp tục đếm.

Màn hình `Mode::Countdown` vẽ `MM:SS` bằng font đồng hồ khối, kèm nhãn trạng
thái. Bộ đếm không sống qua deep sleep/reboot.

#### Lịch âm

`lunar_calendar.cpp` được chuyển thể từ
[copthuy/amlich](https://github.com/copthuy/amlich) (thuật toán của Hồ Ngọc
Đức). Module dùng UTC+7, tính sóc, tháng nhuận, độ dài tháng (29/30), Can Chi
năm/tháng/ngày, tên thứ và 24 tiết khí. Có thể test trên máy host vì không phụ
thuộc Arduino.

`screen_app.cpp` phân giải ngày dương đích từ `day/month/year` hoặc
`day_offset`, kiểm tra hợp lệ, mở màn hình hiển thị và trả về câu tóm tắt để
đọc. Chỉ hỗ trợ chuyển dương → âm; chưa có âm → dương.

### 7.2 `src/audio/`

| Module | Trách nhiệm |
|---|---|
| `audio_in.*` | I2S0 RX, gain, RMS, xả buffer |
| `audio_out.*` | I2S1 TX, helper mono/stereo, chuông/báo thức |
| `mic_task.*` | Frame 100 ms → JSON base64 → queue TX |
| `speaker_task.*` | Luồng PCM → I2S, nạp trước, xả, kết thúc lượt |

### 7.3 `src/net/`

| Module | Trách nhiệm |
|---|---|
| `net_task.*` | Giữ phiên Gemini ấm, reconnect nền, backoff, drop audio khi pause/radio |
| `wifi_mgr.*` | Kết nối Wi-Fi, SNTP, `timeNowLocal()`, `wifiSignalLevel()` |
| `gemini_live.*` | Giao thức WebSocket Gemini Live và thiết lập phiên |
| `gemini_tools.*` | Registry và dispatcher tool |
| `ws_client.*` | Client RFC 6455 tối giản có ghép lại frame |
| `weather.*` | Task định vị IP + thăm dò Open-Meteo |
| `b64.*` | Mã hóa/giải mã Base64 |

### 7.4 `src/ui/`

| Module | Trách nhiệm |
|---|---|
| `display_canvas.*` | Khởi tạo SSD1306 SPI + framebuffer/hàm vẽ cơ bản |
| `display_text.*` | UTF-8, font dự phòng tiếng Việt/CJK, font lưới 5×7 |
| `roboeyes_display.*` | API hiển thị công khai, vòng đời, màn hình đồng hồ/trạng thái/danh sách |
| `roboeyes_status.cc` | Pin, Wi-Fi, icon kết nối, trạng thái radio/podcast |
| `roboeyes_display_impl.h` | `RoboEyesImpl` riêng dùng trong một TU |
| `roboeyes_display_calendar.cc` | Màn hình lịch tháng dương + âm lịch |
| `icons.h` | Bitmap pin, báo thức, kết nối, mức tín hiệu Wi-Fi |
| `portal_qr.h` | Ảnh QR 64×64 dựng sẵn cho màn hình portal |
| `weather_icons.h` | Icon thời tiết 24×24 được tạo tự động |
| `fonts/` | Font LVGL được tạo tự động |

Các chế độ hiển thị: `Clock`, `Eyes`, `Text`, `Calendar`, `Lunar`, `Events`,
`PodcastList`, `Countdown`, `Portal`.
Panel được khởi tạo với `0xD5 = 0xF0` (oscillator cao nhất) để giảm nháy khi
hiển thị nhiều điểm trắng, và màn hình `Portal` chỉ vẽ một lần cho mỗi lần mở.
Màn hình lịch/danh sách nhắc nhở mở bằng giọng nói tự đóng sau
`APP_SCREEN_HOLD_MS` (60 s). Danh sách podcast giữ lâu hơn
(`PODCAST_LIST_HOLD_MS`, 300 s), xuống dòng tên tập đầy đủ và tự cuộn lên mượt
(`PODCAST_LIST_SCROLL_PX_PER_SEC`, 10 px/s) rồi lặp lại. Trong lúc danh sách
đang hiện, bộ đếm tự tạm dừng sau 2 phút được làm mới để người dùng có thời gian
đọc và chọn.

Bố cục icon trên màn hình đồng hồ:

- **Góc trên bên phải:** icon mức tín hiệu Wi-Fi (`wifi-0`, `wifi-33`,
  `wifi-67`, `wifi-full`) nằm ngay bên trái icon pin. Mức lấy trực tiếp từ
  RSSI qua `wifiSignalLevel()`: ≥ `WIFI_SIGNAL_FULL_DBM` (−65 dBm) hiện đầy,
  ≥ `WIFI_SIGNAL_67_DBM` (−75 dBm) hiện 67 %, còn lại hiện 33 %. Khi Wi-Fi
  tắt/tạm dừng hoặc mất kết nối, hiện `wifi-0`.
- **Icon nhắc nhở:** icon chuông nằm ngay bên phải chữ số giờ, căn đáy với
  chữ số giờ, khi có báo thức. Khi có sự kiện/lịch hẹn, icon cờ nằm trên dòng
  ngày, căn đáy với chữ ngày. Hai icon có thể hiện cùng lúc.
- **Góc dưới bên phải:** icon trạng thái (micro, stop, connecting, speaker)
  hoặc icon radio/podcast khi đang phát.

### 7.5 `src/util/`

| Module | Trách nhiệm |
|---|---|
| `credentials.*` | Wi-Fi/API key/múi giờ trong NVS, cờ portal |
| `config_portal.*` | Soft-AP mở, DNS captive, form web + dropdown Wi-Fi |
| `timezone.*` | Bảng nhỏ IANA → POSIX TZ |
| `text_match.*` | So khớp cụm lệnh nguyên cụm |
| `sort_order.h` | Sắp xếp index báo thức/sự kiện theo epoch |

### 7.6 Các tệp khác

| Tệp | Mục đích |
|---|---|
| `src/config.h` | Sơ đồ chân, buffer, thời gian, preamp radio, tham số |
| `src/system_prompt.h` | System instruction cho Gemini |
| `platformio.ini` | Board, `lib_deps` và `extra_scripts` của PlatformIO |
| `include/secrets.example.h` | Mẫu thông tin đăng nhập cục bộ |
| `include/secrets.h` | Thông tin đăng nhập cục bộ, đã gitignore |

---

## 8. Lưu trữ (NVS)

| Namespace | Key | Nội dung |
|---|---|---|
| `gemini` | `ssid`, `pass`, `api_key`, `tz`, `portal`, `v38` | Thông tin đăng nhập + múi giờ + yêu cầu portal + phiên bản Gemini 3.8 |
| `alarm` | `list`, key cũ `epoch/repeat/hour/minute/label` | Danh sách báo thức |
| `event` | `list` | Danh sách sự kiện một lần (`id/epoch/remind/fired/title`) |
| `clock` | `h24` | Kiểu giờ 12/24 (mặc định 12 giờ) |
| `volume` | `percent` | Âm lượng dùng chung |

Clip nhắc sự kiện nằm trong SPIFFS (`/evt<id>.pcm`), không phải NVS.

Hẹn giờ của sleep manager chỉ nằm trong RAM và không sống qua khởi động lại.

Thông tin trong `include/secrets.h` chỉ là giá trị mặc định cho lần khởi động
đầu. Giá trị lưu qua portal được ưu tiên.

---

## 9. Portal cấu hình

`src/util/config_portal.cpp` mở soft-AP **`Gemini-Setup`** dạng mở (không mật
khẩu) ở chế độ `WIFI_AP_STA` để vừa phát AP vừa quét được Wi-Fi 2.4 GHz. DNS
captive trả mọi tên miền về `192.168.4.1`; các đường dẫn không khớp bị chuyển
hướng 302 về trang cấu hình.

Trang `/` gồm:

- Dropdown Wi-Fi lấy từ `/scan` (JSON `ssid` + `rssi`), gộp SSID trùng và sắp
  theo tín hiệu. Không có ô nhập SSID thủ công; mạng đang lưu vẫn được thêm vào
  cuối danh sách để có thể giữ lại khi mạng bị ẩn.
- Mật khẩu Wi-Fi và Gemini API key; để trống mật khẩu sẽ giữ mật khẩu cũ nếu
  SSID không đổi.
- Không còn lựa chọn múi giờ. Múi giờ trong NVS (mặc định
  `Asia/Ho_Chi_Minh`) được giữ nguyên khi lưu.
- `/erase` xoá Wi-Fi/API key rồi khởi động lại vào portal.

`src/app/portal_ui.cpp` hiển thị màn hình `Mode::Portal`: ảnh QR 64×64 (bitmap
dựng sẵn trong `src/ui/portal_qr.h`, payload `HTTP://192.168.4.1/`, không dùng
thư viện QR lúc chạy) ở bên trái và hướng dẫn `Gemini-Setup` / `Wi-Fi mở` /
`Quét QR` ở bên phải. Giữ GP1 khoảng 3 giây trong portal sẽ khởi động lại sớm
nếu thông tin đã đầy đủ. Nếu không truy cập được mạng đã lưu, portal tự mở khi
khởi động.

Các bước dành cho người dùng: xem mục “Cấu hình lần đầu” trong README.

---

## 10. Radio Internet và podcast

### 10.1 Radio

`radio.cpp` chạy task riêng và sở hữu I2S1 khi hoạt động. Micro tắt và mọi âm
thanh Gemini bị bỏ, nhưng **phiên Gemini/WebSocket vẫn mở** để GP1 mở micro lại
ngay sau khi dừng phát. Điều khiển bằng GP1 được ghi trong mục “Radio Internet”
của README.

Kênh và preamp được định nghĩa trong `radio.cpp` / `config.h`:

| Kênh | Luồng |
|---|---|
| VOV Giao Thông TP.HCM | `play.vovgiaothong.vn/live/gthcm/playlist.m3u8` |
| VOV Giao Thông Hà Nội | `play.vovgiaothong.vn/live/gthn/playlist.m3u8` |
| VOV1 | `audio-lss.vov.vn/live/vov1.m3u8` |
| VOV2 | `audio-lss.vov.vn/live/vov2.m3u8` |
| VOV3 | `audio-lss.vov.vn/live/vov3.m3u8` |
| VOH FM 99.9 | `1011337676.vnns.net/.../VOH-FM99.9.../playlist.m3u8` |

Năm kênh VOV có URL dự phòng `str.vov.gov.vn`. VOH FM 99.9 không có dự phòng vì
URL CDN có chữ ký. ESP32-audioI2S 2.0.6 được ghim và patch bởi
`tools/patch_audio_i2s.py` để giữ codec đã phát hiện qua các segment HLS, hỗ trợ
MP3-in-MPEG-TS và nâng bảng âm lượng nội bộ. Radio dùng buffer đầu vào PSRAM
512 KB; podcast dùng buffer riêng lớn hơn (`PODCAST_INPUT_BUFFER_PSRAM`, mục
tiêu 1 MB) và tự hạ xuống theo khối PSRAM liền mạch còn trống để tránh rơi về
buffer RAM 32 KB.

### 10.2 Podcast

`podcast.cpp` tìm kiếm:

1. iTunes Search API (`country=VN`, không cần key)
2. Podcast Index dự phòng nếu đặt `PODCAST_INDEX_KEY/SECRET`
3. Đọc lỗi bằng giọng nói nếu không tìm thấy

Quy tắc tìm và chọn:

- tìm bằng đúng chủ đề người dùng nói, không thêm “tiếng Việt” vào truy vấn
  (country=VN đã giới hạn kho Việt Nam; thêm cụm này từng khớp nhầm tên
  chương trình)
- tìm một lần tối đa 100 kết quả (iTunes không hỗ trợ offset); nếu request lớn
  lỗi thì tự lùi về 30 rồi 10 kết quả để tìm kiếm vẫn hoạt động
- không giới hạn thời lượng tập
- giữ nguyên thứ tự liên quan của iTunes; kết quả đầu tiên là kết quả liên
  quan nhất
- ghi danh sách đã lọc vào `/podcast.cache`; file bị xóa khi bắt đầu tìm chủ
  đề mới
- hiện 5 kết quả mỗi trang trên `PodcastList`; tên tập xuống dòng đầy đủ,
  không cắt, và cả trang tự cuộn lên mượt rồi lặp lại
- người dùng nói “tìm tiếp”/“xem thêm” để gọi `more_podcasts`, đọc 5 kết quả
  kế tiếp từ file cache, không tải mạng lại
- người dùng nói tên hoặc số thứ tự; `select_podcast` so khớp tên không phân
  biệt hoa thường/dấu tiếng Việt với tên chương trình và tên tập
- sau khi khởi động lại, `/podcast.cache` vẫn còn cho tới lần tìm chủ đề mới;
  danh sách được nạp lại khi cần
- vị trí tập đang nghe được lưu vào NVS namespace `podcast` mỗi 30 giây và khi
  dừng; `resume_podcast` mở lại tập gần nhất, tua đến vị trí cũ với MP3/WAV

Phát lại dùng đường radio. Khi file podcast kết thúc (EOF), task radio phát sự
kiện `FINISHED` thay vì `FAILED`: thiết bị dừng sạch, xóa icon podcast, hiện
“Đã hết podcast” trong 2 giây rồi trở về đồng hồ. Radio trực tiếp dừng ngoài ý
muốn vẫn báo `FAILED`.

Vì micro tắt khi podcast đang phát, phải nhấn GP1 để
dừng phát trước khi nói lệnh `next_podcast`/`previous_podcast`; phiên Gemini vẫn
ấm nên micro mở lại ngay (xem mục “Podcast” trong README). Cache vẫn được giữ.

---

## 11. Âm lượng, thời tiết và nguồn

### 11.1 Âm lượng

Một mức 0-100 dùng chung cho câu trả lời Gemini, chuông/báo thức và radio.
`OUTPUT_MASTER_GAIN` (mặc định 1.585×, khoảng +4 dB) được nhân thêm vào cả
đường Gemini và preamp radio/podcast. Nếu loa bị méo ở mức 100 %, giảm hệ số
này hoặc `PODCAST_PREAMP`.

- Gemini/chuông/báo thức: gain phần mềm; 80 % là mức gốc, 100 % thêm gain.
- Radio: ánh xạ sang thang 0-21 của ESP32-audioI2S; từ 80 % trở lên là tối đa.
- Preamp radio bù độ to khác nhau giữa các CDN; xem `RADIO_PREAMP_*`.
- Podcast dùng `PODCAST_PREAMP` (mặc định 2.5×, khoảng +8 dB) vì nguồn
  podcast thường nhỏ hơn các luồng radio đã hiệu chỉnh.

Lưu trong namespace NVS `volume`, key `percent`. Mặc định 80 %.

### 11.2 Thời tiết

`weather.cpp` chạy một task:

- định vị qua `http://ip-api.com/json/` mỗi 6 giờ
- gọi `http://api.open-meteo.com/v1/forecast` mỗi 15 phút
- dự phòng TP.HCM nếu định vị thất bại
- dùng `weather_code` WMO + `is_day` để chọn icon có sẵn

Dùng HTTP thường để tránh thêm phiên TLS.

**Phản hồi chunked:** Open-Meteo trả về `Transfer-Encoding: chunked`.
`HTTPClient::getStream()` trả về luồng TCP thô, gồm cả dòng kích thước chunk như
`157\r\n`, nên ArduinoJson không parse trực tiếp được. Vì vậy `fetchWeather()`
đệm phản hồi nhỏ (<1 KB) bằng `getString()` rồi parse body đã giải mã. Phản hồi
định vị cũng nhỏ và được đệm vì lý do tương tự. iTunes vẫn parse theo luồng vì
phản hồi HTTP/1.1 của nó dùng `Content-Length` trong thử nghiệm. Nếu một
endpoint chuyển sang chunked, hãy đệm body nhỏ hoặc thêm adapter luồng chunked.

### 11.3 Nguồn

Nguồn đánh thức là GP1 EXT1 và timer tùy chọn cho báo thức kế tiếp. Task radio
giữ thiết bị thức; hẹn giờ nghỉ rõ ràng vẫn hoạt động. Xem `power.cpp` và
`sleep_manager.cpp`; trạng thái dành cho người dùng nằm trong mục “Cách hoạt
động” của README.

---

## 12. Hệ thống build

### 12.1 Môi trường PlatformIO

`platformio.ini`:

- board: `lolin_s3_mini`
- framework: Arduino
- C++17, `-Wall -Wextra`
- flash 4 MB, `partitions.csv` tùy chỉnh
- phân vùng app: 3 MB tại `0x10000`
- yêu cầu PSRAM

Phụ thuộc:

- ArduinoJson 7.x
- LVGL 9.x (định dạng font)
- ESP32-audioI2S 2.0.6 (GPL-3.0), được patch khi build
- FluxGarage RoboEyes v1.1.2 (GPL-3.0), lấy từ GitHub và được patch thứ tự
  khai báo `spaceBetween` khi build (`tools/patch_roboeyes.py`)

### 12.2 Build và nạp

```bash
cp include/secrets.example.h include/secrets.h   # chỉ lần đầu
pio run
pio run -t upload
pio device monitor
```

Cổng nạp thường là `/dev/ttyACM0` trên Linux và `COMx` trên Windows.
`pio device list` liệt kê các cổng có sẵn.

Sau mỗi lần liên kết firmware, post-build script
`tools/update_firmware_info.py` tự cập nhật bảng “Bản build tham chiếu” trong
`README.md` và trong tài liệu này. Các con số nằm giữa cặp marker HTML
`FIRMWARE_INFO:START` / `FIRMWARE_INFO:END` và sẽ bị ghi đè; không sửa tay.

### 12.3 Bố cục bộ nhớ

| Vùng | Mục đích |
|---|---|
| `0x10000`, 3 MB | Ứng dụng |
| `0x310000`, 960 KB | SPIFFS: clip nhắc sự kiện `/evt<id>.pcm` |
| NVS | Thông tin đăng nhập, báo thức, sự kiện, âm lượng |
| PSRAM | Luồng PCM (768 KB, dự phòng 512 KB), WS RX (96 KB), TX slot, buffer radio (512 KB), buffer podcast và cache tối đa 100 kết quả |

### 12.4 Công cụ

| Script | Mục đích |
|---|---|
| `tools/gen_block_clock_font.py` | Tạo lại font đồng hồ khối |
| `tools/gen_weather_icons.py` | Chuyển `docs/weather-icons.png` thành icon 24×24 |
| `tools/patch_audio_i2s.py` | Patch ESP32-audioI2S khi build |
| `tools/update_firmware_info.py` | Tự cập nhật dung lượng Flash/RAM trong README và DOCUMENT sau mỗi build |
| `tools/validate_tool_declarations.py` | Kiểm tra JSON tool Gemini và tên trong registry |

---

## 13. Quy ước và điểm mở rộng

- Giữ module nhỏ và đơn nhiệm. Cách tách hiện tại:
  - kiểu / lưu trữ / lập lịch / điều phối báo thức
  - canvas / văn bản / màn hình lịch / trạng thái hiển thị
  - transport Gemini / registry tool / so khớp văn bản
- Nhúng JSON trong C++ chấp nhận được với schema Gemini, nhưng giữ mỗi khai
  báo cạnh handler của nó trong `gemini_tools.cpp`.
- Dùng buffer kích thước cố định trong task; tránh cấp phát stack lớn.
- Cấp phát PSRAM một lần trong `appStateBegin()` hoặc `begin()` của module.
- Cờ giữa các task là `std::atomic`; buffer dùng chung dùng primitive FreeRTOS.
- Kết quả tool cho người dùng nên là câu tiếng Việt ngắn.
- Hằng số phần cứng mới thuộc `config.h`; văn bản prompt mới thuộc
  `system_prompt.h`.
- Helper lịch âm và lập lịch là hàm thuần, có thể test trên máy host.

### Thêm một màn hình ứng dụng mới

1. Thêm giá trị `Mode` trong `roboeyes_display.h` nếu cần.
2. Thêm phương thức công khai `ShowXxx()` và cài đặt trong tệp `.cc`.
3. Thêm phương thức vẽ; đặt màn hình lớn trong `.cc` riêng.
4. Thêm khai báo/handler/dòng bảng tool trong `gemini_tools.cpp`.
5. Cập nhật system prompt.

---

## 14. Xử lý sự cố

### 14.1 Build và nạp firmware

- Thiếu `include/secrets.h` gây lỗi biên dịch; sao chép tệp mẫu:

  ```bash
  cp include/secrets.example.h include/secrets.h
  ```

- Nếu esptool báo `Serial data stream stopped`, `Guru Meditation` hoặc
  `Input/output error`, đưa board vào bootloader bằng USB reset rồi nạp lại.
  Có thể ghi riêng app image bằng ROM loader:

  ```bash
  ~/.platformio/penv/bin/python \
    ~/.platformio/packages/tool-esptoolpy/esptool.py \
    --chip esp32s3 --port /dev/ttyACM0 --baud 115200 \
    --before usb_reset --after hard_reset --no-stub \
    write_flash --no-compress 0x10000 \
    .pio/build/esp32-s3-supermini/firmware.bin
  ```

  Sau khi board đã ở bootloader, `pio run -t upload --upload-port /dev/ttyACM0`
  cũng nạp được bình thường.

- Nếu bootloader bị hỏng, ghi thêm các file trong
  `.pio/build/esp32-s3-supermini/`:

  - `bootloader.bin` tại `0x0`
  - `partitions.bin` tại `0x8000`
  - `boot_app0.bin` tại `0xe000`

- Xoá toàn bộ flash/NVS khi cấu hình bị kẹt:

  ```bash
  ~/.platformio/penv/bin/python \
    ~/.platformio/packages/tool-esptoolpy/esptool.py \
    --chip esp32s3 --port /dev/ttyACM0 --baud 115200 \
    --before usb_reset erase_flash
  ```

  Sau đó nạp lại firmware và cấu hình portal từ đầu.

### 14.2 Portal và Wi-Fi

- Soft-AP là **`Gemini-Setup`** dạng mở, không mật khẩu. Màn hình hiển thị QR
  của `http://192.168.4.1/` và hướng dẫn kết nối.
- Không vào được portal: kiểm tra đang kết nối đúng AP, mở trực tiếp
  `http://192.168.4.1/`, hoặc giữ GP1 khoảng 3 giây để mở lại portal.
- Dropdown Wi-Fi trống: bấm **Quét lại**. Thiết bị quét ở `WIFI_AP_STA` nên AP
  vẫn hoạt động trong lúc quét.
- Mạng đang lưu bị ẩn hoặc ngoài tầm vẫn xuất hiện ở cuối dropdown với nhãn
  `(đã lưu)`.
- Nếu vẫn lỗi, xoá flash theo mục 14.1 rồi nạp lại và cấu hình từ đầu.
- Portal không có ô nhập SSID thủ công và không chọn múi giờ; múi giờ lấy từ
  NVS (mặc định `Asia/Ho_Chi_Minh`).

### 14.3 Âm thanh và micro

- **Không có âm thanh:** kiểm tra MAX98357A `SD` nối 3V3, loa đúng cực,
  INMP441 `L/R` nối GND; kiểm tra âm lượng. Radio/podcast dùng chung I2S1 nên
  nhấn GP1 để dừng radio trước khi dùng Gemini.
- **Âm thanh trả lời bị ngắt quãng:** firmware dùng ring PCM PSRAM 768 KB và
  prebuffer thích nghi 500–2000 ms. Wi-Fi yếu là nguyên nhân phổ biến; kiểm tra
  icon tín hiệu hoặc bật `NET_DEBUG` để xem RSSI. Có thể tăng
  `PLAYBACK_PREBUFFER_MAX_MS` (ví dụ 3000) hoặc giảm
  `PLAYBACK_PREBUFFER_MIN_MS` trong `src/config.h` để đổi độ trễ.
- **Gemini không nghe rõ:** tăng `MIC_GAIN_FACTOR` (ví dụ 5.0) nếu thiếu nhạy,
  giảm nếu bị rè; kiểm tra `L/R` nối GND và micro không bị che.

### 14.4 Radio, podcast, thời tiết và lịch âm

- **Radio không phát:** cần Wi-Fi; một số nhà mạng/VPN chặn HLS; thử mạng
  khác. CDN VOV có thể tạm lỗi, firmware tự thử URL dự phòng. VOH FM 99.9 dùng
  JWT hết hạn 2030-12-31.
- **Podcast bị giật/khựng:** podcast dùng buffer đầu vào PSRAM riêng, mục tiêu
  1 MB và tự hạ theo khối liền mạch còn trống. Nếu vẫn khựng, kiểm tra Wi-Fi,
  giảm `PODCAST_INPUT_BUFFER_PSRAM` hoặc bật `NET_DEBUG` để xem log buffer.
- **Không thấy thời tiết:** weather task chờ khoảng 10 giây sau khởi động.
  Kiểm tra Wi-Fi và thử gọi trực tiếp:

  ```bash
  curl 'http://api.open-meteo.com/v1/forecast?latitude=10.8231&longitude=106.6297&current=temperature_2m,relative_humidity_2m,weather_code,is_day&timezone=auto'
  ```

  Bật `NET_DEBUG` để xem log `[weather]`.
- **Lịch âm sai ngày:** múi giờ mặc định `Asia/Ho_Chi_Minh` (UTC+7); lịch âm
  tính theo quy ước Việt Nam nên có thể khác lịch Trung Quốc.

### 14.5 Gemini và mạng

- Key phải có quyền dùng model Live đang chọn (`GEMINI_MODEL_31` hoặc
  `GEMINI_MODEL_38`). Nếu phiên đóng ngay sau setup, kiểm tra hạn mức và quyền
  của key trong AI Studio.
- `tools/validate_tool_declarations.py` kiểm tra phần bọc bắt buộc
  `{"functionDeclarations":[...]}`; thiếu phần bọc sẽ bị Gemini từ chối với
  `Unknown name "name" at 'setup.tools[0]'`.
- Khi cần chẩn đoán kết nối, bật `NET_DEBUG` theo mục 14.6.

### 14.6 Log serial và chẩn đoán nâng cao

- Log serial mặc định bị tắt (`CORE_DEBUG_LEVEL=0`). Bật `NET_DEBUG` trong
  `src/config.h`, build/nạp lại và đọc USB serial ở 115200 baud:

  ```bash
  pio device monitor
  # hoặc mở terminal thủ công:
  python3 -m serial.tools.miniterm /dev/ttyACM0 115200
  ```

  Log gồm heap/PSRAM còn trống, bắt tay TLS, kích thước setup, mã/lý do server
  đóng kết nối, backoff kết nối lại và chẩn đoán HTTP/parse/giá trị thời tiết.
  Đặt lại `0` khi dùng bình thường.
- Các bộ đếm runtime `gDroppedChunks`, `gOverflows`, `gReconnects`, `gRecycles`
  và `gUnderruns` hữu ích khi gặp sự cố âm thanh/mạng.
- Gọi giọng nói “kiểm tra thiết bị” để đọc `get_status` (RSSI, reconnect, frame
  mic mất, underrun, RAM/PSRAM, uptime) khi không có cáp USB.

---

## 15. Hạn chế đã biết

- Chưa có AEC/full-duplex barge-in; micro tắt trong khi phát.
- Kiểm tra chứng chỉ TLS mặc định bị tắt.
- API key lưu dạng plaintext trong NVS.
- Chưa có OTA updater.
- Thức dậy từ deep sleep là khởi động lạnh, nên kết nối lại mất vài giây.
- Chuyển đổi lịch âm chỉ hỗ trợ dương → âm.
- Tìm kiếm podcast phụ thuộc API công khai.
- Radio Internet dùng thư viện ESP32-audioI2S (GPL-3.0).
- URL CDN có chữ ký của VOH FM 99.9 chứa JWT hết hạn ngày 2030-12-31.
- Định vị IP/thời tiết chỉ mang tính gần đúng, không phải số đo tại chỗ.

---

## 16. Nhà phát triển

- **copthuy** - tác giả, thiết kế phần cứng và firmware.
- **[DeepSeek](https://www.deepseek.com/)** - hỗ trợ phát triển firmware và
  tài liệu.
- **[Claude](https://claude.ai/)** - hỗ trợ kiểm tra và phân tích.
