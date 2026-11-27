# Trợ lý giọng nói Gemini Live trên ESP32-S3 — Tài liệu phát triển

Tài liệu này mô tả chi tiết bên trong firmware: phần cứng, tác vụ, luồng dữ
liệu, ranh giới module, gọi tool Gemini, lưu trữ, hệ thống build và quy ước.
Phần cài đặt và lệnh thoại dành cho người dùng: xem [README.md](README.md).

---

## 1. Tổng quan

Firmware là ứng dụng Arduino/PlatformIO độc lập cho **ESP32-S3 Super Mini**.
Thiết bị kết nối trực tiếp với **Google Gemini Live** qua WebSocket, truyền PCM
từ micro INMP441, phát âm thanh trả lời 24 kHz qua MAX98357A và điều khiển màn
hình OLED SSD1306 128×64 với đồng hồ, thời tiết, RoboEyes và lịch.

Các lựa chọn thiết kế chính:

- Không có backend cloud; thiết bị nói chuyện trực tiếp với Gemini.
- Giọng nói bán song công: micro tắt trong khi phát câu trả lời.
- Buffer luồng âm thanh lớn và buffer nhận WebSocket nằm trong PSRAM.
- Báo thức lặp theo tuần, âm lượng và thông tin Wi-Fi/Gemini vẫn còn sau khi
  khởi động lại nhờ NVS.
- Trình phát radio/podcast sở hữu I2S1 khi hoạt động; đường loa Gemini tạm dừng
  rồi được khôi phục sau.
- Các tool Gemini được đăng ký trong một bảng trung tâm
  (`src/net/gemini_tools.cpp`) để tầng transport không cần sửa theo từng lệnh.

Bản build tham chiếu hiện tại:

<!-- FIRMWARE_INFO:START -->
| Tài nguyên | Sử dụng |
|---|---:|
| Flash | ~1.18 MB trên phân vùng app 3 MB (39.3 %) |
| RAM nội bộ | ~74 KB trên 320 KB (23.0 %) |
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

Board ESP32-S3 Super Mini có mạch sạc Li-ion 1S tích hợp (thường là TP4054 —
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
| `CONV_TAIL` | Dự phòng cho trạng thái đuôi phát lại |
| `CONV_PAUSED` | Trợ lý đã dừng; Wi-Fi tắt |
| `CONV_RADIO` | Radio hoặc podcast đang sở hữu đường âm thanh |

Các atomic và queue dùng chung:

- `gConv`, `gTurnComplete`, `gFlushPlayback`, `gPaused`, `gStopRequested`
- `gLastVoiceMs`, `gLastConversationMs`
- `gPcmOut` — buffer luồng PSRAM cho PCM 24 kHz đã giải mã
- `gTxReady` / `gTxFree` — slot PSRAM cho JSON micro gửi đi
- `gWsRxBuf` — buffer ghép lại WebSocket trong PSRAM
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
- `speaker_task` nạp trước một buffer nhỏ trước khi phát
  (`PLAYBACK_PREBUFFER_MS`) và ghi khoảng lặng sau mỗi lượt.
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
5. Cấu hình múi giờ/SNTP, nạp báo thức, bắt báo thức đã đánh thức board.
6. Kết nối Wi-Fi có timeout; mở portal nếu thất bại.
7. Chờ NTP, đồng bộ lại báo thức tuần, bắt báo thức đến hạn.
8. Khởi tạo Gemini, thời tiết, radio, loa, micro và các task mạng.
9. Chạy vòng lặp chính: nút, pin, thời tiết, sự kiện radio, báo thức, timeout
   rảnh, hẹn giờ ngủ, deep sleep và cập nhật UI.

### 4.1 Tạm dừng, rảnh và ngủ

- `UI_IDLE_TIMEOUT_MS` (120 s) không hội thoại sẽ tạm dừng trợ lý: Gemini
  ngắt kết nối, Wi-Fi tắt và màn hình hiện RoboEyes.
- `SLEEP_AFTER_PAUSE_MS` (10 phút) ở trạng thái tạm dừng → deep sleep.
- GP1 là nguồn đánh thức EXT1; báo thức đang chờ thêm một timer đánh thức.
- Hẹn giờ của sleep manager thay thế quy tắc ngủ do không hoạt động và vẫn chạy
  khi radio đang phát.
- Thức dậy từ deep sleep là khởi động lạnh.

Điều khiển và trạng thái dành cho người dùng: xem mục “Cách hoạt động” trong
README.

---

## 5. Giao thức Gemini Live

`src/net/gemini_live.cpp` quản lý phiên WebSocket.

### 5.1 Thông điệp setup

JSON setup chứa:

- model (`GEMINI_MODEL`) và giọng (`GEMINI_VOICE`)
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

### 5.2 Tái tạo phiên

`SESSION_RECYCLE_MS` (8 phút) và `goAway` từ server kích hoạt kết nối lại tại
ranh giới lượt. Backoff tăng theo cấp số nhân có jitter, tối đa 30 s.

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
| `get_current_time` | — | Ngày/giờ/múi giờ địa phương |
| `set_alarm` | `delay_seconds` hoặc `hour`/`minute`/`day_offset`, `days`, `except_days`, `label` | Thêm báo thức |
| `cancel_alarm` | `id`, `all` | Hủy một/toàn bộ báo thức |
| `list_alarms` | `count_only` | Đếm hoặc liệt kê báo thức |
| `play_radio` | `channel` | Mở đài VOV/VOH |
| `play_podcast` | `query` | Tìm và phát một tập podcast tiếng Việt |
| `next_podcast` | — | Tập kế tiếp trong cache |
| `previous_podcast` | — | Tập trước trong cache |
| `show_lunar_calendar` | `day`, `month`, `year`, `day_offset` | Hiển thị/đọc ngày dương theo lịch âm |
| `show_month_calendar` | `month`, `year` | Hiển thị lịch tháng dương |
| `dismiss_screen` | — | Đóng màn hình lịch/âm lịch |
| `set_volume` | `percent` hoặc `change_percent` | Đặt/đổi âm lượng |
| `get_volume` | — | Đọc âm lượng |
| `set_sleep_timer` | `minutes` | Đặt/hủy đếm ngược nghỉ |
| `cancel_sleep_timer` | — | Hủy đếm ngược nghỉ |
| `get_sleep_timer` | — | Đọc thời gian nghỉ còn lại |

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
| `battery.*` | ADC GP2, chia áp, ước lượng phần trăm/đang sạc |
| `portal_ui.*` | Vòng lặp portal cấu hình dạng blocking |
| `power.*` | Deep sleep và nguồn đánh thức |
| `alarm_types.h` | Bản ghi `Alarm` và hằng số |
| `alarm_store.*` | Lưu/nạp NVS và migrate dữ liệu cũ |
| `alarm_schedule.*` | Mặt nạ thứ, lần reo kế tiếp, văn bản lịch |
| `alarm.*` | Runtime báo thức, xử lý đến hạn, hành vi tool |
| `radio.*` | Trình phát HLS VOV/VOH, sở hữu I2S1, task radio |
| `podcast.*` | Tìm kiếm iTunes/Podcast Index và cache tập |
| `volume.*` | Âm lượng 0–100 dùng chung, NVS, ánh xạ gain |
| `sleep_manager.*` | Đếm ngược deep sleep một lần |
| `lunar_calendar.*` | Chuyển dương/âm, Can Chi, tiết khí |
| `screen_app.*` | Keo nối tool lịch/âm lịch và phân giải ngày |

#### Lưu trữ báo thức

`alarm_store.cpp` lưu danh sách dưới dạng JSON trong namespace NVS `alarm`, key
`list`. Khi nạp lần đầu, module migrate các key báo thức đơn cũ (`epoch`,
`repeat`, `hour`, `minute`, `label`). ID từ 1–10 và giữ nguyên cho đến khi bị
xóa.

#### Lập lịch báo thức

`alarm_schedule.cpp`:

- phân tích `days`/`except_days` (tên, `T2`…`CN`, hoặc số tiếng Việt
  2–7 = thứ 2–thứ 7, 8/1 = Chủ Nhật)
- tính lần reo tuần kế tiếp bằng `mktime()` (an toàn với DST)
- tính báo thức một lần `hour:minute` với `day_offset`
- định dạng văn bản lịch cho kết quả tool

`alarm.cpp` quản lý mảng trong RAM và một mutex dùng chung giữa task mạng và
task chính. Báo thức tuần tự lên lịch lại sau khi reo; báo thức một lần bị xóa.
Báo thức trễ quá 15 phút sẽ bị bỏ qua.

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
| `net_task.*` | Vòng đời Wi-Fi/Gemini, backoff kết nối lại, tạm dừng radio |
| `wifi_mgr.*` | Kết nối, điều khiển nguồn, SNTP, `timeNowLocal()`, `wifiSignalLevel()` |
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
| `roboeyes_display.*` | API hiển thị công khai, vòng đời, màn hình đồng hồ/trạng thái |
| `roboeyes_display_impl.h` | `RoboEyesImpl` riêng dùng trong một TU |
| `roboeyes_display_calendar.cc` | Màn hình lịch tháng dương + âm lịch |
| `icons.h` | Bitmap pin, báo thức, kết nối, mức tín hiệu Wi-Fi |
| `weather_icons.h` | Icon thời tiết 24×24 được tạo tự động |
| `fonts/` | Font LVGL được tạo tự động |

Các chế độ hiển thị: `Clock`, `Eyes`, `Text`, `Calendar`, `Lunar`. Màn hình
lịch mở bằng giọng nói tự đóng sau `APP_SCREEN_HOLD_MS` (60 s).

Bố cục icon trên màn hình đồng hồ:

- **Góc trên bên phải:** icon mức tín hiệu Wi-Fi (`wifi-0`, `wifi-33`,
  `wifi-67`, `wifi-full`) nằm ngay bên trái icon pin. Mức lấy trực tiếp từ
  RSSI qua `wifiSignalLevel()`: ≥ `WIFI_SIGNAL_FULL_DBM` (−65 dBm) hiện đầy,
  ≥ `WIFI_SIGNAL_67_DBM` (−75 dBm) hiện 67 %, còn lại hiện 33 %. Khi Wi-Fi
  tắt/tạm dừng hoặc mất kết nối, hiện `wifi-0`.
- **Icon báo thức:** nằm ngay bên phải chữ số giờ, căn đáy với chữ số giờ.
- **Góc dưới bên phải:** icon trạng thái (micro, stop, connecting, speaker)
  hoặc icon radio/podcast khi đang phát.

### 7.5 `src/util/`

| Module | Trách nhiệm |
|---|---|
| `credentials.*` | Wi-Fi/API key/múi giờ trong NVS, cờ portal |
| `config_portal.*` | Soft-AP, DNS captive, form web |
| `timezone.*` | Bảng nhỏ IANA → POSIX TZ |
| `text_match.*` | So khớp cụm lệnh nguyên cụm |

### 7.6 Các tệp khác

| Tệp | Mục đích |
|---|---|
| `src/config.h` | Sơ đồ chân, buffer, thời gian, preamp radio, tham số |
| `src/system_prompt.h` | System instruction cho Gemini |
| `src/third_party/FluxGarage_RoboEyes.h` | Engine hoạt ảnh [RoboEyes](https://github.com/FluxGarage/RoboEyes), GPL-3.0 |
| `include/secrets.example.h` | Mẫu thông tin đăng nhập cục bộ |
| `include/secrets.h` | Thông tin đăng nhập cục bộ, đã gitignore |

---

## 8. Lưu trữ (NVS)

| Namespace | Key | Nội dung |
|---|---|---|
| `gemini` | `ssid`, `pass`, `api_key`, `tz`, `portal` | Thông tin đăng nhập + múi giờ + yêu cầu portal |
| `alarm` | `list`, key cũ `epoch/repeat/hour/minute/label` | Danh sách báo thức |
| `volume` | `percent` | Âm lượng dùng chung |

Hẹn giờ của sleep manager chỉ nằm trong RAM và không sống qua khởi động lại.

Thông tin trong `include/secrets.h` chỉ là giá trị mặc định cho lần khởi động
đầu. Giá trị lưu qua portal được ưu tiên.

---

## 9. Portal cấu hình

`src/util/config_portal.cpp` mở một soft AP, quét các mạng 2.4 GHz xung quanh,
lưu SSID/mật khẩu/API key/múi giờ vào NVS rồi khởi động lại thiết bị. Giữ GP1
khoảng 3 giây trong portal sẽ khởi động lại sớm nếu thông tin đã đầy đủ. Nếu
không truy cập được mạng đã lưu, portal tự mở khi khởi động.

Các bước, tên AP và mật khẩu dành cho người dùng: xem mục “Cấu hình lần đầu”
trong README.

---

## 10. Radio Internet và podcast

### 10.1 Radio

`radio.cpp` chạy task riêng và sở hữu I2S1 khi hoạt động. Gemini bị ngắt kết
nối nhưng Wi-Fi vẫn bật. Dừng phát sẽ khôi phục đường âm thanh Gemini; điều
khiển bằng GP1 được ghi trong mục “Radio Internet” của README.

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
512 KB.

### 10.2 Podcast

`podcast.cpp` tìm kiếm:

1. iTunes Search API (`country=VN`, không cần key)
2. Podcast Index dự phòng nếu đặt `PODCAST_INDEX_KEY/SECRET`
3. Đọc lỗi bằng giọng nói nếu không tìm thấy

Quy tắc chọn:

- thêm “tiếng Việt” vào truy vấn
- loại tập dài hơn 90 phút
- giữ thứ tự liên quan của iTunes
- bắt đầu từ tập mới nhất trong năm kết quả liên quan đầu
- cache tối đa 10 kết quả cho `next_podcast`/`previous_podcast`

Phát lại dùng đường radio. Vì Gemini bị ngắt khi phát âm thanh, phải nhấn GP1
trước khi nói lệnh `next_podcast`/`previous_podcast` (xem mục “Podcast” trong
README); cache vẫn được giữ.

---

## 11. Âm lượng, thời tiết và nguồn

### 11.1 Âm lượng

Một mức 0–100 dùng chung cho câu trả lời Gemini, chuông/báo thức và radio.

- Gemini/chuông/báo thức: gain phần mềm; 80 % là mức gốc, 100 % thêm gain.
- Radio: ánh xạ sang thang 0–21 của ESP32-audioI2S; từ 80 % trở lên là tối đa.
- Preamp radio bù độ to khác nhau giữa các CDN; xem `RADIO_PREAMP_*`.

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
- FluxGarage RoboEyes (GPL-3.0), header trong `src/third_party/`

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
| `0x310000`, 960 KB | SPIFFS (hiện chưa dùng) |
| NVS | Thông tin đăng nhập, báo thức, âm lượng |
| PSRAM | Luồng PCM (512 KB), WS RX (96 KB), TX slot, buffer radio (512 KB) |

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

## 14. Gỡ lỗi

- Log serial mặc định bị tắt (`CORE_DEBUG_LEVEL=0`).
- Chẩn đoán kết nối Gemini/WebSocket nằm sau `NET_DEBUG` trong `src/config.h`.
  Đặt bằng `1`, build/nạp lại và đọc serial USB ở 115200 baud:

  ```bash
  pio device monitor
  # hoặc, nếu phải mở terminal thủ công:
  python3 -m serial.tools.miniterm /dev/ttyACM0 115200
  ```

  Log gồm heap/PSRAM còn trống, trạng thái bắt tay TLS, kích thước setup, mã/lý
  do server đóng kết nối, backoff kết nối lại và chẩn đoán HTTP/parse/giá trị
  thời tiết. Đặt lại `0` khi dùng bình thường.
- `tools/validate_tool_declarations.py` cũng kiểm tra phần bọc bắt buộc
  `{"functionDeclarations":[...]}`; thiếu phần bọc sẽ bị Gemini từ chối với
  `Unknown name "name" at 'setup.tools[0]'`.
- Các bộ đếm runtime `gDroppedChunks`, `gOverflows`, `gReconnects`, `gRecycles`
  và `gUnderruns` hữu ích khi gặp sự cố âm thanh/mạng.
- Nếu nạp firmware làm rớt kết nối USB-Serial/JTAG, dùng lệnh ROM loader trong
  mục xử lý sự cố của README.
- Thiếu `include/secrets.h` gây lỗi biên dịch; hãy sao chép tệp mẫu.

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

- **copthuy** — tác giả, thiết kế phần cứng và firmware.
- **[DeepSeek](https://www.deepseek.com/)** — hỗ trợ phát triển firmware và
  tài liệu.
- **[Claude](https://claude.ai/)** — hỗ trợ kiểm tra và phân tích.
